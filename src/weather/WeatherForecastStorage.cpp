#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/IQueryController.h>

#include "WeatherForecastStorage.h"
#include "WeatherForecast.h"

#include <OsmAndCore/Map/GeoBandSettings.h>
#include <OsmAndCore/Map/WeatherTileResourcesManager.h>
#include <OsmAndCore/Utilities.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkRequest>
#include <QRectF>
#include <QSaveFile>
#include <QSet>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <sqlite3.h>

namespace {
class ForecastDownloadController final : public OsmAnd::IQueryController
{
public:
    explicit ForecastDownloadController(std::shared_ptr<std::atomic_bool> canceled)
        : m_canceled(std::move(canceled)) {}
    bool isAborted() const override { return m_canceled->load(); }

private:
    std::shared_ptr<std::atomic_bool> m_canceled;
};

class ForecastWebClient final : public OsmAnd::WebClient
{
public:
    ForecastWebClient() : WebClient(QStringLiteral("osmlin"), 1, 1, false) {}

    long long downloadFile(const QString &url, const QString &filename, long long lastTime,
                           OsmAnd::IWebClient::DataRequest &data) const override
    {
        QNetworkRequest request{QUrl(url)};
        request.setTransferTimeout(10000);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        return WebClient::downloadFile(request, filename, lastTime, data);
    }
};

OsmAnd::WeatherSource weatherSource(bool ecmwf)
{
    return ecmwf ? OsmAnd::WeatherSource::ECMWF : OsmAnd::WeatherSource::GFS;
}

QList<qint64> forecastTimes(const QString &path, OsmAnd::WeatherSource source)
{
    sqlite3 *database = nullptr;
    const int opened = sqlite3_open_v2(QFile::encodeName(path).constData(), &database,
                                       SQLITE_OPEN_READONLY, nullptr);
    const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> connection(database, sqlite3_close);
    if (opened != SQLITE_OK)
        return {};
    static constexpr auto sql =
        "SELECT DISTINCT forecastdate FROM tiles WHERE z=4 AND x BETWEEN 0 AND 15 "
        "AND y BETWEEN 0 AND 15 AND typeof(time)='integer' AND typeof(image)='blob' "
        "AND length(image)>0 ORDER BY forecastdate";
    sqlite3_stmt *query = nullptr;
    if (sqlite3_prepare_v2(database, sql, -1, &query, nullptr) != SQLITE_OK)
        return {};
    const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(query, sqlite3_finalize);
    QList<qint64> times;
    int status;
    while ((status = sqlite3_step(query)) == SQLITE_ROW) {
        const auto time = sqlite3_column_int64(query, 0);
        if (sqlite3_column_type(query, 0) == SQLITE_INTEGER && time > 0
            && time == OsmAnd::AlignDateTime(time, source))
            times.append(time);
    }
    return status == SQLITE_DONE ? times : QList<qint64>{};
}

QHash<OsmAnd::BandIndex, std::shared_ptr<const OsmAnd::GeoBandSettings>> bandSettings(const QTemporaryDir &cache)
{
    struct BandStyle {
        WeatherForecast::Band band;
        const char *palette;
        const char *unit;
        const char *internalUnit;
        float opacity;
    };
    const BandStyle styles[] = {
        {WeatherForecast::Clouds, "cloud", "%", "%", .5f},
        {WeatherForecast::Temperature, "temperature", "°C", "°C", .5f},
        {WeatherForecast::Pressure, "pressure", "hPa", "Pa", .6f},
        {WeatherForecast::Wind, "wind", "m/s", "m/s", .6f},
        {WeatherForecast::Precipitation, "precip", "mm/h", "kg/(m^2 s)", .7f}
    };
    QHash<OsmAnd::BandIndex, std::shared_ptr<const OsmAnd::GeoBandSettings>> settings;
    for (const auto &style : styles) {
        const auto name = QStringLiteral("weather_%1.txt").arg(QString::fromLatin1(style.palette));
        const auto path = cache.filePath(name);
        if (!QFile::copy(QStringLiteral(":/weather/") + name, path))
            return {};
        settings.insert(style.band, std::make_shared<const OsmAnd::GeoBandSettings>(
            QString::fromUtf8(style.unit), QStringLiteral("%d"), QStringLiteral("%.1f"),
            QString::fromUtf8(style.internalUnit), style.opacity, path, QString(),
            QHash<OsmAnd::ZoomLevel, QList<double>>{}));
    }
    return settings;
}

std::shared_ptr<OsmAnd::WeatherTileResourcesManager> createManager(
    const std::shared_ptr<QTemporaryDir> &cache, const std::shared_ptr<const OsmAnd::IWebClient> &webClient,
    OsmAnd::WeatherSource source)
{
    if (!cache->isValid())
        return {};
    const auto settings = bandSettings(*cache);
    if (settings.isEmpty())
        return {};
    const auto projections = QCoreApplication::applicationDirPath() + QStringLiteral("/resources/proj");
    // Render providers can keep using the old manager after a forecast is replaced.
    return {new OsmAnd::WeatherTileResourcesManager(settings, cache->path(), projections, 256, 1.0f,
                                                   webClient, source),
            [cache](OsmAnd::WeatherTileResourcesManager *resources) { delete resources; }};
}

QList<qint64> downloadTimes(OsmAnd::WeatherSource source, qint64 startedAt)
{
    const auto today = QDateTime::fromMSecsSinceEpoch(startedAt, QTimeZone::LocalTime)
                           .date().startOfDay(QTimeZone::LocalTime);
    QList<qint64> times;
    // OfflineForecastHelper requests hourly frames on day one, then every three hours through day seven.
    for (int hour = 0; hour <= 168; hour += hour < 24 ? 1 : 3) {
        const auto time = OsmAnd::AlignDateTime(today.addSecs(hour * 3600).toMSecsSinceEpoch(), source);
        if (times.isEmpty() || times.constLast() != time)
            times.append(time);
    }
    return times;
}

bool copyDatabase(const QString &source, const QString &destination)
{
    QFile input(source);
    QSaveFile output(destination);
    if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly))
        return false;
    while (!input.atEnd()) {
        const auto block = input.read(256 * 1024);
        if (block.isEmpty() || output.write(block) != block.size())
            return false;
    }
    return output.commit();
}

bool useOfflineForecastSchema(const QString &path)
{
    sqlite3 *database = nullptr;
    const int opened = sqlite3_open_v2(QFile::encodeName(path).constData(), &database,
                                       SQLITE_OPEN_READWRITE, nullptr);
    const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> connection(database, sqlite3_close);
    // The core cache calls its specification column "s"; the offline format calls it "forecastdate".
    return opened == SQLITE_OK
        && sqlite3_exec(database, "ALTER TABLE tiles RENAME COLUMN s TO forecastdate",
                        nullptr, nullptr, nullptr) == SQLITE_OK;
}

// Old databases contain only complete frames. Copy missing future frames, not
// individual tiles, so a failed refresh cannot create mixed partial coverage.
bool retainFutureFrames(const QString &destination, const QString &previous, OsmAnd::WeatherSource source,
                        qint64 now)
{
    sqlite3 *raw = nullptr;
    const int opened = sqlite3_open_v2(QFile::encodeName(destination).constData(), &raw,
                                       SQLITE_OPEN_READWRITE, nullptr);
    const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
    if (opened != SQLITE_OK)
        return false;
    sqlite3_stmt *attach = nullptr;
    if (sqlite3_prepare_v2(raw, "ATTACH DATABASE ? AS previous", -1, &attach, nullptr) != SQLITE_OK)
        return false;
    const auto path = QFile::encodeName(previous);
    sqlite3_bind_text(attach, 1, path.constData(), path.size(), SQLITE_TRANSIENT);
    const bool attached = sqlite3_step(attach) == SQLITE_DONE;
    sqlite3_finalize(attach);
    if (!attached)
        return false;
    const auto oldTimes = forecastTimes(previous, source);
    const auto newTimes = forecastTimes(destination, source);
    sqlite3_stmt *insert = nullptr;
    if (sqlite3_exec(raw, "BEGIN", nullptr, nullptr, nullptr) != SQLITE_OK
        || sqlite3_prepare_v2(raw, "INSERT OR IGNORE INTO tiles (x,y,z,forecastdate,image,time) "
                                  "SELECT x,y,z,forecastdate,image,time FROM previous.tiles WHERE forecastdate=?",
                              -1, &insert, nullptr) != SQLITE_OK) {
        sqlite3_exec(raw, "ROLLBACK", nullptr, nullptr, nullptr);
        return false;
    }
    bool ok = true;
    for (const auto time : oldTimes) {
        if (time < now || newTimes.contains(time))
            continue;
        sqlite3_bind_int64(insert, 1, time);
        if (sqlite3_step(insert) != SQLITE_DONE || sqlite3_reset(insert) != SQLITE_OK) {
            ok = false;
            break;
        }
    }
    sqlite3_finalize(insert);
    if (!ok || sqlite3_exec(raw, "COMMIT", nullptr, nullptr, nullptr) != SQLITE_OK) {
        sqlite3_exec(raw, "ROLLBACK", nullptr, nullptr, nullptr);
        return false;
    }
    return true;
}
}


bool WeatherForecastStorage::retainFutureFrames(const QString &destination, const QString &previous,
                                               bool ecmwf, qint64 now)
{
    return ::retainFutureFrames(destination, previous, weatherSource(ecmwf), now);
}

std::shared_ptr<const OsmAnd::IWebClient> WeatherForecastStorage::createWebClient()
{
    return std::make_shared<ForecastWebClient>();
}

WeatherForecastStorage::Forecast WeatherForecastStorage::load(
    const QString &path, bool ecmwf, const std::shared_ptr<const OsmAnd::IWebClient> &importWebClient)
{
    const auto source = weatherSource(ecmwf);
    // Android's regional package may contain both forecast models. Native
    // import keys tiles by forecastdate and would otherwise mix the models.
    // Work on a private copy so neither import nor filtering touches the source.
    QTemporaryDir filtered;
    if (!filtered.isValid())
        return {};
    const auto filteredPath = filtered.filePath(QStringLiteral("forecast.sqlite"));
    sqlite3 *inputRaw = nullptr, *outputRaw = nullptr;
    const int openedInput = sqlite3_open_v2(QFile::encodeName(path).constData(), &inputRaw, SQLITE_OPEN_READONLY, nullptr);
    const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> input(inputRaw, sqlite3_close);
    if (openedInput != SQLITE_OK)
        return {};
    const int openedOutput = sqlite3_open_v2(QFile::encodeName(filteredPath).constData(), &outputRaw,
                                             SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
    const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> output(outputRaw, sqlite3_close);
    if (openedOutput != SQLITE_OK)
        return {};
    auto *backup = sqlite3_backup_init(output.get(), "main", input.get(), "main");
    if (!backup)
        return {};
    const int copied = sqlite3_backup_step(backup, -1);
    const int finished = sqlite3_backup_finish(backup);
    if (copied != SQLITE_DONE || finished != SQLITE_OK)
        return {};
    sqlite3_stmt *raw = nullptr;
    if (sqlite3_prepare_v2(output.get(), "SELECT source FROM tiles LIMIT 0", -1, &raw, nullptr) == SQLITE_OK) {
        sqlite3_finalize(raw);
        raw = nullptr;
        if (sqlite3_prepare_v2(output.get(), "DELETE FROM tiles WHERE source IS NULL OR lower(source) != ?",
                               -1, &raw, nullptr) != SQLITE_OK)
            return {};
        const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(raw, sqlite3_finalize);
        sqlite3_bind_text(statement.get(), 1, ecmwf ? "ecmwf" : "gfs", -1, SQLITE_STATIC);
        if (sqlite3_step(statement.get()) != SQLITE_DONE)
            return {};
    } else {
        sqlite3_finalize(raw);
    }
    const auto times = forecastTimes(filteredPath, source);
    if (times.isEmpty())
        return {};
    auto manager = createManager(std::make_shared<QTemporaryDir>(),
                                 importWebClient ? importWebClient : std::make_shared<OsmAnd::WebClient>(), source);
    if (!manager)
        return {};
    manager->networkAccessAllowed = false;
    if (!manager->importDbCache(filteredPath))
        return {};
    return {std::move(manager), path, times, ecmwf};
}

WeatherForecastStorage::Forecast WeatherForecastStorage::fetch(
    const QList<QRectF> &bounds, bool ecmwf, const QString &directory,
    const std::shared_ptr<const OsmAnd::IWebClient> &webClient,
    const std::shared_ptr<std::atomic_bool> &canceled,
    qint64 startedAt)
{
    const auto source = weatherSource(ecmwf);
    const auto download = std::make_shared<ForecastDownloadController>(canceled);
    const auto cache = std::make_shared<QTemporaryDir>();
    auto manager = createManager(cache, webClient, source);
    if (!manager)
        return {};
    manager->networkAccessAllowed = true;

    const auto zoom = manager->getGeoTileZoom();
    QList<OsmAnd::LatLon> centers;
    QSet<quint64> seen;
    for (const auto &rect : bounds) {
        const auto tiles = OsmAnd::WeatherTileResourcesManager::generateGeoTileIds(
            {rect.bottom(), rect.left()}, {rect.top(), rect.right()}, zoom);
        for (const auto tile : tiles) {
            if (seen.contains(tile.id))
                continue;
            seen.insert(tile.id);
            centers.append(OsmAnd::LatLon(OsmAnd::Utilities::getLatitudeFromTile(zoom, tile.y + .5),
                                          OsmAnd::Utilities::getLongitudeFromTile(zoom, tile.x + .5)));
        }
    }
    OsmAnd::WeatherTileResourcesManager::DownloadGeoTileRequest request;
    request.forceDownload = true;
    request.localData = true;
    request.queryController = download;
    const auto times = downloadTimes(source, startedAt);
    QList<qint64> completeTimes;
    for (const auto time : times) {
        request.dateTime = time;
        bool complete = !centers.isEmpty();
        for (qsizetype i = 0; i < centers.size(); ++i) {
            if (canceled->load())
                return {};
            request.topLeft = request.bottomRight = centers.at(i);
            bool received = false;
            manager->downloadGeoTiles(request, [&received](bool success, uint64_t, uint64_t, const auto &) {
                received = success;
            });
            complete = complete && received;
        }
        if (complete)
            completeTimes.append(time);
    }
    if (completeTimes.isEmpty())
        return {};
    manager.reset();
    const auto database = cache->filePath(ecmwf ? QStringLiteral("ecmwf_weather_tiffs.db")
                                               : QStringLiteral("gfs_weather_tiffs.db"));
    if (canceled->load() || !useOfflineForecastSchema(database))
        return {};
    // Never advertise a frame that covers only part of the requested region.
    sqlite3 *db = nullptr;
    const int opened = sqlite3_open_v2(QFile::encodeName(database).constData(), &db,
                                       SQLITE_OPEN_READWRITE, nullptr);
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> connection(db, sqlite3_close);
    if (opened != SQLITE_OK)
        return {};
    sqlite3_stmt *raw = nullptr;
    if (sqlite3_prepare_v2(db, "DELETE FROM tiles WHERE forecastdate=?", -1, &raw, nullptr) != SQLITE_OK)
        return {};
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(raw, sqlite3_finalize);
    for (const auto time : times) {
        if (completeTimes.contains(time))
            continue;
        sqlite3_bind_int64(raw, 1, time);
        if (sqlite3_step(raw) != SQLITE_DONE || sqlite3_reset(raw) != SQLITE_OK)
            return {};
    }
    statement.reset();
    connection.reset();
    auto forecast = WeatherForecastStorage::load(database, ecmwf);
    if (!forecast.resources || canceled->load())
        return {};

    const auto model = ecmwf ? QStringLiteral("ECMWF") : QStringLiteral("GFS");
    const auto name = QStringLiteral("osmlin-%1-%2.tifsqlite").arg(model, QUuid::createUuid().toString(QUuid::WithoutBraces));
    const auto path = QDir(directory).absoluteFilePath(name);
    if (!copyDatabase(database, path))
        return {};
    forecast.path = path;
    forecast.requestedTimes = times.size();
    return forecast;
}
