#include <OsmAndCore/QtExtensions.h>

#include "WeatherForecast.h"
#include "WeatherForecastStorage.h"
#include <OsmAndCore/Map/GeoTileObjectsProvider.h>
#include "settings/ApplicationProfiles.h"
#include "NetworkConnection.h"

#include <QDateTime>
#include <QFileInfo>
#include <QPointF>
#include <QPointer>
#include <QScopeGuard>
#include <QSettings>
#include <QtConcurrentRun>

#include <algorithm>
#include <cmath>
#include <optional>

WeatherForecast::WeatherForecast(QSettings &settings, QObject *parent)
    : WeatherForecast(settings, QString(), {}, parent, nullptr)
{}

WeatherForecast::WeatherForecast(QSettings &settings, const QString &downloadDirectory,
                                 std::shared_ptr<const OsmAnd::IWebClient> webClient, QObject *parent,
                                 ApplicationProfiles *profiles)
    : WeatherForecast(settings, downloadDirectory, std::move(webClient), parent, profiles, {})
{}

WeatherForecast::WeatherForecast(QSettings &settings, const QString &downloadDirectory,
                                  std::shared_ptr<const OsmAnd::IWebClient> webClient, QObject *parent,
                                  ApplicationProfiles *profiles, std::function<bool()> wifiConnected,
                                  std::function<qint64()> clock)
    : QObject(parent), m_settings(settings), m_profiles(profiles),
      m_downloadDirectory(downloadDirectory), m_webClient(std::move(webClient)),
      m_wifiConnected(std::make_shared<std::function<bool()>>(
          wifiConnected ? std::move(wifiConnected) : NetworkConnection::connectedByWifi)),
      m_clock(std::make_shared<std::function<qint64()>>(
          clock ? std::move(clock) : QDateTime::currentMSecsSinceEpoch))
{
    m_playback.setInterval(1000);
    m_refreshTimer.start(60 * 1000);
    connect(&m_refreshTimer, &QTimer::timeout, this, &WeatherForecast::refreshRegionIfDue);
    connect(&m_refreshTimer, &QTimer::timeout, this, &WeatherForecast::staleChanged);
    connect(this, &WeatherForecast::forecastChanged, this, &WeatherForecast::staleChanged);
    connect(&m_playback, &QTimer::timeout, this, [this] {
        if ((busy() && !m_backgroundRefresh) || m_forecast.resources->isProcessingTiles())
            return;
        selectFrame(m_selectedTime < m_playbackEnd ? m_selectedTime + 1 : m_playbackStart);
    });
    if (m_profiles) {
        connect(m_profiles, &ApplicationProfiles::activeChanged, this, [this] {
            const int band = m_settings.value(bandKey(), Off).toInt();
            m_band = band >= Off && band <= Precipitation ? static_cast<Band>(band) : Off;
            applyOpacity();
            emit selectionChanged();
            emit modelChanged();
        });
    }
    if (!settings.contains(QStringLiteral("profiles/default/weather/band"))
        && settings.contains(QStringLiteral("weather/band")))
        settings.setValue(QStringLiteral("profiles/default/weather/band"), settings.value(QStringLiteral("weather/band")));
    const int band = settings.value(bandKey(), Off).toInt();
    if (band >= Off && band <= Precipitation)
        m_band = static_cast<Band>(band);
    m_installedRegions = settings.value(QStringLiteral("weatherRegions/installed")).toMap();
    auto path = settings.value(QStringLiteral("weather/file")).toString();
    const auto legacyRegion = settings.value(QStringLiteral("weather/currentRegion")).toString();
    if (!legacyRegion.isEmpty() && !m_installedRegions.contains(legacyRegion) && QFileInfo(path).isFile()) {
        auto entry = m_installedRegions.value(legacyRegion).toMap();
        entry.insert(QStringLiteral("path"), path);
        entry.insert(QStringLiteral("bounds"), settings.value(QStringLiteral("weather/currentBounds")));
        entry.insert(QStringLiteral("ecmwf"), settings.value(QStringLiteral("weather/ecmwf")));
        entry.insert(QStringLiteral("requestedTimes"), settings.value(QStringLiteral("weather/requestedTimes")));
        entry.insert(QStringLiteral("lastRefresh"), settings.value(QStringLiteral("weather/lastRefresh")));
        m_installedRegions.insert(legacyRegion, entry);
    }
    const auto currentEntry = m_installedRegions.value(legacyRegion).toMap();
    if (!legacyRegion.isEmpty() && !currentEntry.isEmpty())
        path = currentEntry.value(QStringLiteral("path")).toString();
    connect(&m_import, &QFutureWatcher<Forecast>::finished, this, [this] {
        QPointer<WeatherForecast> guard(this);
        auto forecast = m_import.result();
        const auto oldPath = m_settings.value(QStringLiteral("weather/file")).toString();
        const auto oldRegion = m_regionId;
        const auto clock = m_clock;
        const auto time = m_download ? (*clock)()
                                     : m_settings.value(QStringLiteral("weather/time")).toLongLong();
        if (!guard)
            return;
        auto entry = m_installedRegions.value(m_requestedRegion).toMap();
        const auto replacedPath = entry.value(QStringLiteral("path")).toString();
        // Different models and geographic coverage must never be mixed.
        if (m_download && forecast.resources && !replacedPath.isEmpty()) {
            const auto candidatePath = forecast.path;
            const bool compatible = entry.value(QStringLiteral("ecmwf")).toBool() == forecast.ecmwf
                && entry.value(QStringLiteral("bounds")).toList() == m_requestedBounds;
            const bool incomplete = forecast.times.size() < forecast.requestedTimes;
            if ((!compatible && incomplete)
                || (compatible && !WeatherForecastStorage::retainFutureFrames(
                    candidatePath, replacedPath, forecast.ecmwf, time))) {
                removeManagedFile(candidatePath);
                forecast = {};
            } else if (compatible) {
                const int requested = forecast.requestedTimes;
                forecast = WeatherForecastStorage::load(candidatePath, forecast.ecmwf);
                forecast.requestedTimes = requested;
                if (!forecast.resources)
                    removeManagedFile(candidatePath);
            }
        }
        if (m_download && m_download->load()) {
            removeManagedFile(forecast.path);
        } else if (!forecast.resources && m_download) {
            setError(tr("No forecast was saved for this area. Check your connection or try the other forecast model."));
        } else if (!forecast.resources) {
            setError(tr("This file has no readable weather tiles for the selected forecast model."));
        } else {
            if (m_download && !m_requestedRegion.isEmpty()) {
                entry.insert(QStringLiteral("path"), forecast.path);
                if (!m_requestedTitle.isEmpty())
                    entry.insert(QStringLiteral("title"), m_requestedTitle);
                entry.insert(QStringLiteral("bounds"), m_requestedBounds);
                entry.insert(QStringLiteral("ecmwf"), forecast.ecmwf);
                entry.insert(QStringLiteral("requestedTimes"), forecast.requestedTimes);
                entry.insert(QStringLiteral("lastRefresh"), time);
                m_installedRegions.insert(m_requestedRegion, entry);
                m_retryRefreshAfter.remove(m_requestedRegion);
            }
            const auto newPath = forecast.path;
            if (!m_backgroundRefresh) {
                stopPlayback();
                m_forecast = std::move(forecast);
                applyUnits();
                m_selectedTime = qMax(0, m_forecast.times.indexOf(time));
                if (m_download) {
                    const auto next = std::lower_bound(m_forecast.times.cbegin(), m_forecast.times.cend(), time);
                    m_selectedTime = qMin(next - m_forecast.times.cbegin(), m_forecast.times.size() - 1);
                    m_settings.setValue(QStringLiteral("weather/time"), m_forecast.times.at(m_selectedTime));
                }
                m_regionId = m_requestedRegion;
                m_settings.setValue(QStringLiteral("weather/currentRegion"), m_regionId);
                m_settings.setValue(QStringLiteral("weather/currentBounds"), entry.value(QStringLiteral("bounds")));
                m_settings.setValue(QStringLiteral("weather/lastRefresh"), entry.value(QStringLiteral("lastRefresh")));
                if (!m_settings.contains(bandKey()))
                    setBand(Temperature);
                m_settings.setValue(QStringLiteral("weather/file"), m_forecast.path);
                m_settings.setValue(QStringLiteral("weather/ecmwf"), m_forecast.ecmwf);
                m_settings.setValue(QStringLiteral("weather/requestedTimes"), m_forecast.requestedTimes);
            }
            m_settings.setValue(QStringLiteral("weatherRegions/installed"), m_installedRegions);
            m_settings.sync();
            if (m_settings.status() != QSettings::NoError)
                setError(tr("The forecast is available now, but the settings could not be saved."));
            else {
                if (!m_backgroundRefresh && oldRegion.isEmpty() && oldPath != newPath)
                    removeManagedFile(oldPath);
                if (m_download && replacedPath != newPath)
                    removeManagedFile(replacedPath);
            }
            if (!m_backgroundRefresh) {
                emit forecastChanged();
                emit selectionChanged();
                emit updatesChanged();
            } else {
                emit forecastChanged();
            }
        }
        m_download.reset();
        m_requestedRegion.clear();
        m_requestedTitle.clear();
        m_requestedBounds.clear();
        m_backgroundRefresh = false;
        m_busy = false;
        emit busyChanged();
        QTimer::singleShot(0, this, &WeatherForecast::refreshRegionIfDue);
    });
    if (path.isEmpty()
        || !startImport(QUrl::fromLocalFile(path),
                        currentEntry.value(QStringLiteral("ecmwf"), settings.value(QStringLiteral("weather/ecmwf"))).toBool(),
                        currentEntry.value(QStringLiteral("requestedTimes"), settings.value(QStringLiteral("weather/requestedTimes"))).toInt(),
                        legacyRegion)) {
        QTimer::singleShot(0, this, &WeatherForecast::refreshRegionIfDue);
    }
}

WeatherForecast::~WeatherForecast()
{
    cancelDownload();
    m_import.waitForFinished();
    if (m_download && !m_downloadPending)
        removeManagedFile(m_import.result().path);
}

QString WeatherForecast::title() const
{
    if (m_forecast.requestedTimes > 0) {
        const auto model = m_forecast.ecmwf ? QStringLiteral("ECMWF") : QStringLiteral("GFS");
        return tr("%1 forecast").arg(model);
    }
    return QFileInfo(m_forecast.path).fileName();
}

QString WeatherForecast::downloadSummary() const
{
    if (m_forecast.requestedTimes <= m_forecast.times.size())
        return {};
    return tr("Downloaded %1 of %2 forecast times.").arg(m_forecast.times.size()).arg(m_forecast.requestedTimes);
}

bool WeatherForecast::stale() const
{
    if (m_forecast.times.isEmpty())
        return false;
    const auto last = m_forecast.times.constLast();
    const auto clock = m_clock;
    return last < (*clock)();
}

bool WeatherForecast::ecmwfSelected() const
{
    const auto profile = m_profiles ? m_profiles->active() : QStringLiteral("default");
    return m_settings.value(QStringLiteral("profiles/%1/weather/source").arg(profile),
                            QStringLiteral("gfs")).toString() == QLatin1String("ecmwf");
}

void WeatherForecast::setEcmwfSelected(bool selected)
{
    if (ecmwfSelected() == selected)
        return;
    const auto profile = m_profiles ? m_profiles->active() : QStringLiteral("default");
    m_settings.setValue(QStringLiteral("profiles/%1/weather/source").arg(profile),
                        selected ? QStringLiteral("ecmwf") : QStringLiteral("gfs"));
    emit modelChanged();
}

QVariantList WeatherForecast::times() const
{
    QVariantList result;
    for (const auto time : m_forecast.times)
        result.append(QDateTime::fromMSecsSinceEpoch(time, QTimeZone::LocalTime));
    return result;
}

void WeatherForecast::setSelectedTime(int selection)
{
    if (selection < 0 || selection >= m_forecast.times.size())
        return;
    stopPlayback();
    selectFrame(selection);
}

void WeatherForecast::selectFrame(int selection)
{
    if (selection == m_selectedTime)
        return;
    m_selectedTime = selection;
    m_settings.setValue(QStringLiteral("weather/time"), m_forecast.times.at(selection));
    emit selectionChanged();
}

int WeatherForecast::lastPlaybackFrame() const
{
    if (m_forecast.times.isEmpty())
        return m_selectedTime;
    const auto start = QDateTime::fromMSecsSinceEpoch(m_forecast.times.at(m_selectedTime), QTimeZone::LocalTime);
    const auto nextDay = start.date().addDays(1).startOfDay(start.timeZone());
    const auto end = qMin(start.addSecs(6 * 60 * 60), nextDay).toMSecsSinceEpoch();
    const auto afterLast = std::lower_bound(m_forecast.times.cbegin(), m_forecast.times.cend(), end);
    return qMax(m_selectedTime, int(afterLast - m_forecast.times.cbegin()) - 1);
}

bool WeatherForecast::canPlay() const
{
    return lastPlaybackFrame() > m_selectedTime;
}

void WeatherForecast::togglePlayback()
{
    if (playing()) {
        stopPlayback();
        return;
    }
    const int end = lastPlaybackFrame();
    if (busy() || end <= m_selectedTime)
        return;
    m_playbackStart = m_selectedTime;
    m_playbackEnd = end;
    m_playback.start();
    emit playingChanged();
}

void WeatherForecast::stopPlayback()
{
    if (!playing())
        return;
    m_playback.stop();
    emit playingChanged();
}

void WeatherForecast::setBand(Band band)
{
    if (band < Off || band > Precipitation || band == m_band)
        return;
    m_band = band;
    m_settings.setValue(bandKey(), band);
    applyOpacity();
    emit selectionChanged();
}

QString WeatherForecast::bandKey() const
{
    const auto profile = m_profiles ? m_profiles->active() : QStringLiteral("default");
    return QStringLiteral("profiles/%1/weather/band").arg(profile);
}

QString WeatherForecast::opacityKey(Band band) const
{
    const auto profile = m_profiles ? m_profiles->active() : QStringLiteral("default");
    return QStringLiteral("profiles/%1/weather/opacity/%2").arg(profile).arg(static_cast<int>(band));
}

float WeatherForecast::opacity() const
{
    static constexpr float defaults[] = {0.0f, .5f, .5f, .6f, .6f, .7f};
    if (m_band < Clouds || m_band > Precipitation)
        return 0.0f;
    return qBound(0.0f, m_settings.value(opacityKey(m_band), defaults[m_band]).toFloat(), 1.0f);
}

QString WeatherForecast::contourKey(const QString &name) const
{
    const auto profile = m_profiles ? m_profiles->active() : QStringLiteral("default");
    return QStringLiteral("profiles/%1/weather/contours/%2").arg(profile, name);
}

bool WeatherForecast::supportsContourBand(int band) const
{
    if (band < Off || band > Precipitation)
        return false;
    const bool ecmwf = m_forecast.resources ? m_forecast.ecmwf : ecmwfSelected();
    return !ecmwf || (band != Clouds && band != Wind);
}

WeatherForecast::Band WeatherForecast::contourBand() const
{
    const int band = m_settings.value(contourKey(QStringLiteral("band")), Off).toInt();
    return supportsContourBand(band) ? static_cast<Band>(band) : Off;
}

void WeatherForecast::setContourBand(Band band)
{
    const auto key = contourKey(QStringLiteral("band"));
    if (!supportsContourBand(band) || m_settings.value(key, Off).toInt() == band)
        return;
    m_settings.setValue(key, band);
    emit selectionChanged();
}

float WeatherForecast::contourOpacity() const
{
    return qBound(0.0f, m_settings.value(contourKey(QStringLiteral("opacity")), .5f).toFloat(), 1.0f);
}

void WeatherForecast::setContourOpacity(float opacity)
{
    opacity = qBound(0.0f, opacity, 1.0f);
    if (qFuzzyCompare(contourOpacity(), opacity))
        return;
    m_settings.setValue(contourKey(QStringLiteral("opacity")), opacity);
    emit selectionChanged();
}

void WeatherForecast::setOpacity(float value)
{
    if (m_band < Clouds || m_band > Precipitation)
        return;
    value = qBound(0.0f, value, 1.0f);
    if (qFuzzyCompare(opacity(), value))
        return;
    m_settings.setValue(opacityKey(m_band), value);
    applyOpacity();
    emit selectionChanged();
}

void WeatherForecast::applyOpacity()
{
    if (!m_forecast.resources || m_band < Clouds || m_band > Precipitation)
        return;
    auto settings = m_forecast.resources->getBandSettings();
    const auto it = settings.find(m_band);
    if (it == settings.end())
        return;
    const auto old = it.value();
    it.value() = std::make_shared<const OsmAnd::GeoBandSettings>(
        old->unit, old->unitFormatGeneral, old->unitFormatPrecise, old->internalUnit, opacity(),
        old->colorProfilePath, old->contourStyleName, old->contourLevels);
    m_forecast.resources->setBandSettings(settings);
}

QStringList WeatherForecast::availableUnits(int band) const
{
    switch (band) {
    case Clouds: return {QStringLiteral("%")};
    case Temperature: return {QStringLiteral("°C"), QStringLiteral("°F")};
    case Pressure: return {QStringLiteral("hPa"), QStringLiteral("mmHg"), QStringLiteral("inHg")};
    case Wind: return {QStringLiteral("m/s"), QStringLiteral("km/h"), QStringLiteral("mph"), QStringLiteral("kn")};
    case Precipitation: return {QStringLiteral("mm"), QStringLiteral("in")};
    default: return {};
    }
}

QString WeatherForecast::unitChoice(int band) const
{
    if (availableUnits(band).isEmpty())
        return {};
    const auto value = m_settings.value(QStringLiteral("weatherUnits/%1").arg(band), QStringLiteral("auto")).toString();
    return value == QLatin1String("auto") || availableUnits(band).contains(value) ? value : QStringLiteral("auto");
}

QString WeatherForecast::effectiveUnit(int band) const
{
    const auto choice = unitChoice(band);
    if (choice != QLatin1String("auto"))
        return choice;
    const bool imperial = QLocale().measurementSystem() == QLocale::ImperialUSSystem;
    switch (band) {
    case Clouds: return QStringLiteral("%");
    case Temperature: return imperial ? QStringLiteral("°F") : QStringLiteral("°C");
    case Pressure: return imperial ? QStringLiteral("inHg") : QStringLiteral("hPa");
    case Wind: return imperial ? QStringLiteral("mph") : QStringLiteral("m/s");
    case Precipitation: return imperial ? QStringLiteral("in") : QStringLiteral("mm");
    default: return {};
    }
}

bool WeatherForecast::setUnitChoice(int band, const QString &unit)
{
    if (availableUnits(band).isEmpty() || (unit != QLatin1String("auto") && !availableUnits(band).contains(unit)))
        return false;
    if (unitChoice(band) == unit)
        return true;
    m_settings.setValue(QStringLiteral("weatherUnits/%1").arg(band), unit);
    applyUnits();
    emit selectionChanged();
    return true;
}

void WeatherForecast::applyUnits()
{
    if (!m_forecast.resources)
        return;
    auto settings = m_forecast.resources->getBandSettings();
    for (auto it = settings.begin(); it != settings.end(); ++it) {
        const auto old = it.value();
        const auto unit = effectiveUnit(it.key());
        if (unit.isEmpty())
            continue;
        const auto general = it.key() == Precipitation ? QStringLiteral("%.1f") : QStringLiteral("%d");
        const auto precise = it.key() == Precipitation || unit == QLatin1String("°C") || unit == QLatin1String("inHg")
            ? QStringLiteral("%.1f") : QStringLiteral("%d");
        it.value() = std::make_shared<const OsmAnd::GeoBandSettings>(
            unit, general, precise, old->internalUnit, old->opacity, old->colorProfilePath,
            old->contourStyleName, old->contourLevels);
    }
    m_forecast.resources->setBandSettings(settings);
    applyOpacity();
}

QString WeatherForecast::localRemovalError(const QUrl &file) const
{
    if (busy() && file.isLocalFile()
        && file.fileName().endsWith(QLatin1String(".tifsqlite"), Qt::CaseInsensitive))
        return tr("Wait for the weather forecast to finish loading before moving or deleting it.");
    for (auto region = m_installedRegions.cbegin(); region != m_installedRegions.cend(); ++region) {
        const auto path = region.value().toMap().value(QStringLiteral("path")).toString();
        if (!path.isEmpty() && QFileInfo(path).absoluteFilePath() == QFileInfo(file.toLocalFile()).absoluteFilePath())
            return tr("Remove this forecast from the weather region manager first.");
    }
    return {};
}

std::function<QString(const QString &)> WeatherForecast::beginCatalogReplacement(const QUrl &file)
{
    if (!file.isLocalFile() || m_forecast.path.isEmpty()
        || QFileInfo(file.toLocalFile()).absoluteFilePath() != QFileInfo(m_forecast.path).absoluteFilePath())
        return {};
    if (busy() || m_starting)
        return [](const QString &) { return tr("Wait for the weather forecast to finish loading before updating it."); };
    m_busy = true;
    QPointer<WeatherForecast> guard(this);
    emit busyChanged();
    if (!guard)
        return [](const QString &) { return tr("The weather forecast is no longer available."); };
    const bool ecmwf = m_forecast.ecmwf;
    const int requested = m_forecast.requestedTimes;
    m_catalogReplacement = std::make_shared<Forecast>();
    const auto replacement = m_catalogReplacement;
    return [replacement, ecmwf, requested](const QString &staged) {
        *replacement = WeatherForecastStorage::load(staged, ecmwf);
        replacement->requestedTimes = requested;
        return replacement->resources ? QString()
            : tr("The update does not contain a readable forecast for the selected weather model.");
    };
}

void WeatherForecast::finishCatalogReplacement(bool installed)
{
    if (!m_catalogReplacement)
        return;
    if (installed && m_catalogReplacement->resources) {
        const auto path = m_forecast.path;
        const auto time = m_forecast.times.value(m_selectedTime);
        stopPlayback();
        m_forecast = std::move(*m_catalogReplacement);
        m_forecast.path = path;
        applyUnits();
        m_selectedTime = qMax(0, m_forecast.times.indexOf(time));
        setError({});
        emit forecastChanged();
        emit selectionChanged();
        emit updatesChanged();
    }
    m_catalogReplacement.reset();
    m_busy = false;
    emit busyChanged();
}

void WeatherForecast::localFileRemoved(const QUrl &file)
{
    if (!file.isLocalFile() || m_forecast.path.isEmpty()
        || QFileInfo(file.toLocalFile()).absoluteFilePath() != QFileInfo(m_forecast.path).absoluteFilePath())
        return;
    stopPlayback();
    m_forecast = {};
    m_regionId.clear();
    m_selectedTime = 0;
    m_settings.remove(QStringLiteral("weather/file"));
    m_settings.remove(QStringLiteral("weather/currentRegion"));
    m_settings.sync();
    setError(m_settings.status() == QSettings::NoError ? QString()
             : tr("The forecast was removed, but the settings could not be saved."));
    emit forecastChanged();
    emit selectionChanged();
    emit updatesChanged();
}

bool WeatherForecast::openForecast(const QUrl &file, bool ecmwf)
{
    const auto path = QFileInfo(file.toLocalFile()).canonicalFilePath();
    for (auto region = m_installedRegions.cbegin(); region != m_installedRegions.cend(); ++region) {
        if (region.value().toMap().value(QStringLiteral("path")).toString() == path)
            return openRegion(region.key());
    }
    const int requested = path == m_forecast.path ? m_forecast.requestedTimes : 0;
    return startImport(file, ecmwf, requested);
}

QVariantList WeatherForecast::installedRegions() const
{
    QVariantList regions;
    for (auto region = m_installedRegions.cbegin(); region != m_installedRegions.cend(); ++region) {
        const auto entry = region.value().toMap();
        const QFileInfo file(entry.value(QStringLiteral("path")).toString());
        if (!file.isFile())
            continue;
        const auto title = entry.value(QStringLiteral("title")).toString();
        const auto lastRefresh = entry.value(QStringLiteral("lastRefresh")).toLongLong();
        regions.append(QVariantMap{{QStringLiteral("id"), region.key()},
                                   {QStringLiteral("title"), title.isEmpty() ? region.key() : title},
                                   {QStringLiteral("lastRefresh"), lastRefresh > 0
                                        ? QDateTime::fromMSecsSinceEpoch(lastRefresh) : QDateTime()},
                                   {QStringLiteral("size"), file.size()}});
    }
    return regions;
}

bool WeatherForecast::openRegion(const QString &id)
{
    const auto entry = m_installedRegions.value(id).toMap();
    if (entry.isEmpty() || busy())
        return false;
    if (id == m_regionId)
        return true;
    return startImport(QUrl::fromLocalFile(entry.value(QStringLiteral("path")).toString()),
                       entry.value(QStringLiteral("ecmwf")).toBool(), entry.value(QStringLiteral("requestedTimes")).toInt(), id);
}

bool WeatherForecast::startImport(const QUrl &file, bool ecmwf, int requestedTimes, const QString &region)
{
    if (busy() || m_starting)
        return false;
    m_starting = true;
    QPointer<WeatherForecast> guard(this);
    const auto release = qScopeGuard([guard] { if (guard) guard->m_starting = false; });
    const QFileInfo info(file.toLocalFile());
    if (!info.isFile() || !info.isReadable()
        || info.suffix().compare(QStringLiteral("tifsqlite"), Qt::CaseInsensitive) != 0) {
        setError(tr("Choose a readable .tifsqlite weather forecast."));
        return false;
    }
    setError({});
    if (!guard)
        return false;
    m_requestedRegion = region;
    m_busy = true;
    const auto path = info.canonicalFilePath();
    const auto importWebClient = m_webClient;
    m_import.setFuture(QtConcurrent::run([path, ecmwf, requestedTimes, importWebClient] {
        auto forecast = WeatherForecastStorage::load(path, ecmwf, importWebClient);
        forecast.requestedTimes = requestedTimes;
        return forecast;
    }));
    emit busyChanged();
    return true;
}

bool WeatherForecast::downloadAt(const QPointF &center, bool ecmwf)
{
    return startDownload({}, {QRectF(center, center)}, ecmwf);
}

bool WeatherForecast::downloadRegion(const QString &id, const QVariantList &bounds, bool ecmwf,
                                     const QString &title)
{
    if (id.isEmpty())
        return false;
    return startDownload(id, bounds, ecmwf, title);
}

WeatherForecast::UpdateInterval WeatherForecast::updateInterval() const
{
    return regionUpdateInterval(m_installedRegions.value(m_regionId).toMap());
}

WeatherForecast::UpdateInterval WeatherForecast::regionUpdateInterval(const QVariantMap &entry) const
{
    const int value = entry.value(QStringLiteral("interval"),
                                  m_settings.value(QStringLiteral("weatherUpdates/interval"), Manual)).toInt();
    return value >= Manual && value <= Weekly ? static_cast<UpdateInterval>(value) : Manual;
}

void WeatherForecast::setUpdateInterval(UpdateInterval interval)
{
    if (interval < Manual || interval > Weekly || interval == updateInterval())
        return;
    setRegionUpdateOption(QStringLiteral("interval"), interval);
}

bool WeatherForecast::wifiOnly() const
{
    return regionWifiOnly(m_installedRegions.value(m_regionId).toMap());
}

bool WeatherForecast::regionWifiOnly(const QVariantMap &entry) const
{
    return entry.value(QStringLiteral("wifiOnly"),
                       m_settings.value(QStringLiteral("weatherUpdates/wifiOnly"), false)).toBool();
}

void WeatherForecast::setWifiOnly(bool enabled)
{
    if (enabled == wifiOnly())
        return;
    setRegionUpdateOption(QStringLiteral("wifiOnly"), enabled);
}

void WeatherForecast::setRegionUpdateOption(const QString &key, const QVariant &value)
{
    if (m_regionId.isEmpty()) {
        m_settings.setValue(QStringLiteral("weatherUpdates/") + key, value);
    } else {
        auto entry = m_installedRegions.value(m_regionId).toMap();
        entry.insert(key, value);
        m_installedRegions.insert(m_regionId, entry);
        m_settings.setValue(QStringLiteral("weatherRegions/installed"), m_installedRegions);
    }
    m_settings.sync();
    QPointer<WeatherForecast> guard(this);
    emit updatesChanged();
    if (!guard)
        return;
    refreshRegionIfDue();
}

void WeatherForecast::refreshRegionIfDue()
{
    if (busy() || m_starting || m_scanning)
        return;
    m_scanning = true;
    QPointer<WeatherForecast> guard(this);
    const auto releaseScan = qScopeGuard([guard] { if (guard) guard->m_scanning = false; });
    constexpr qint64 intervals[] = {0, 12, 24, 168};
    const auto clock = m_clock;
    const qint64 now = (*clock)();
    if (!guard || busy() || m_starting)
        return;
    const auto ids = m_installedRegions.keys();
    for (const auto &id : ids) {
        const auto currentEntry = [this, &id]() -> std::optional<QVariantMap> {
            const auto it = m_installedRegions.constFind(id);
            if (it == m_installedRegions.cend())
                return std::nullopt;
            return it.value().toMap();
        };
        auto candidate = currentEntry();
        if (!candidate)
            continue;
        auto entry = *candidate;
        const auto interval = regionUpdateInterval(entry);
        const auto last = entry.value(QStringLiteral("lastRefresh")).toLongLong();
        if (interval == Manual || now < m_retryRefreshAfter.value(id)
            || (last > 0 && last <= now && now - last < intervals[interval] * 3600000))
            continue;

        const bool requiredWifi = regionWifiOnly(entry);
        const auto wifiConnected = m_wifiConnected;
        const bool connected = !requiredWifi || (*wifiConnected)();
        if (!guard)
            return;
        if (busy() || m_starting)
            return;
        candidate = currentEntry();
        if (!candidate)
            continue;
        entry = *candidate;
        const auto currentInterval = regionUpdateInterval(entry);
        const auto currentLast = entry.value(QStringLiteral("lastRefresh")).toLongLong();
        if (currentInterval == Manual || now < m_retryRefreshAfter.value(id)
            || (currentLast > 0 && currentLast <= now
                && now - currentLast < intervals[currentInterval] * 3600000)
            || regionWifiOnly(entry) != requiredWifi
            || (requiredWifi && !connected))
            continue;

        // A selected attempt reserves its retry even if a callback supersedes it.
        m_retryRefreshAfter.insert(id, now + 15 * 60 * 1000);
        const bool started = startDownload(id, entry.value(QStringLiteral("bounds")).toList(),
                          entry.value(QStringLiteral("ecmwf")).toBool(),
                          entry.value(QStringLiteral("title")).toString(), true, now);
        if (!guard || started || busy() || m_starting)
            return;
    }
}

bool WeatherForecast::startDownload(const QString &region, const QVariantList &bounds, bool ecmwf,
                                    const QString &title, bool automatic, qint64 refreshTime)
{
    if (busy() || m_starting)
        return false;
    m_starting = true;
    QPointer<WeatherForecast> guard(this);
    const auto release = qScopeGuard([guard] { if (guard) guard->m_starting = false; });
    const auto originalEntry = m_installedRegions.value(region).toMap();
    const bool requiredWifi = !region.isEmpty() && regionWifiOnly(originalEntry);
    const auto stillEligible = [&] {
        if (!automatic)
            return true;
        // Defer rather than starting with metadata captured before reentry.
        const auto it = m_installedRegions.constFind(region);
        if (it == m_installedRegions.cend() || it.value().toMap() != originalEntry)
            return false;
        const auto interval = regionUpdateInterval(originalEntry);
        constexpr qint64 intervals[] = {0, 12, 24, 168};
        const auto last = originalEntry.value(QStringLiteral("lastRefresh")).toLongLong();
        return interval != Manual && regionWifiOnly(originalEntry) == requiredWifi
            && !(last > 0 && last <= refreshTime && refreshTime - last < intervals[interval] * 3600000);
    };
    if (!stillEligible())
        return false;
    const auto wifiConnected = m_wifiConnected;
    const bool connected = !requiredWifi || (*wifiConnected)();
    if (!guard || !stillEligible())
        return false;
    if (!connected) {
        setError(tr("Connect to Wi-Fi to download a regional forecast."));
        return false;
    }
    QList<QRectF> rectangles;
    for (const auto &bound : bounds) {
        const auto rect = bound.toRectF().normalized();
        if (bound.metaType() != QMetaType::fromType<QRectF>()
            || !std::isfinite(rect.left()) || !std::isfinite(rect.right())
            || !std::isfinite(rect.top()) || !std::isfinite(rect.bottom())
            || rect.left() < -180 || rect.right() > 180
            || rect.top() < -85.05112878 || rect.bottom() > 85.05112878) {
            setError(tr("The selected area is outside the weather forecast coverage."));
            return false;
        }
        rectangles.append(rect);
    }
    if (rectangles.isEmpty()) {
        setError(tr("No weather coverage is defined for this region."));
        return false;
    }
    if (m_downloadDirectory.isEmpty() || !QDir().mkpath(m_downloadDirectory)) {
        setError(tr("The weather download directory is unavailable."));
        return false;
    }
    setError({});
    if (!guard || !stillEligible())
        return false;
    m_requestedRegion = region;
    m_requestedTitle = title;
    m_requestedBounds = region.isEmpty() ? QVariantList{} : bounds;
    m_backgroundRefresh = automatic && region != m_regionId;
    m_download = std::make_shared<std::atomic_bool>(false);
    m_busy = true;
    m_downloadPending = true;
    const auto client = m_webClient ? m_webClient : WeatherForecastStorage::createWebClient();
    const auto clock = m_clock;
    const auto now = (*clock)();
    if (!guard)
        return false;
    if (!stillEligible()) {
        m_download.reset();
        m_requestedRegion.clear();
        m_requestedTitle.clear();
        m_requestedBounds.clear();
        m_backgroundRefresh = false;
        m_busy = false;
        m_downloadPending = false;
        return false;
    }
    m_import.setFuture(QtConcurrent::run(&WeatherForecastStorage::fetch, rectangles, ecmwf, m_downloadDirectory,
                                        client, m_download, now));
    m_downloadPending = false;
    emit busyChanged();
    return true;
}

void WeatherForecast::cancelDownload()
{
    if (m_download)
        m_download->store(true);
}

void WeatherForecast::clear()
{
    if (busy())
        return;
    stopPlayback();
    const auto oldPath = m_forecast.path;
    m_forecast = {};
    m_retryRefreshAfter.remove(m_regionId);
    m_installedRegions.remove(m_regionId);
    m_regionId.clear();
    m_selectedTime = 0;
    m_settings.remove(QStringLiteral("weather"));
    m_settings.setValue(QStringLiteral("weatherRegions/installed"), m_installedRegions);
    m_settings.sync();
    if (m_settings.status() == QSettings::NoError)
        removeManagedFile(oldPath);
    m_band = Off;
    setError({});
    emit forecastChanged();
    emit selectionChanged();
    emit updatesChanged();
}

WeatherForecast::Layer WeatherForecast::layer() const
{
    const auto contours = contourBand();
    if (!m_forecast.resources || (m_band == Off && contours == Off))
        return {};
    return {m_forecast.resources, m_band, m_forecast.times.at(m_selectedTime),
            contours, contourOpacity(), effectiveUnit(contours)};
}

std::shared_ptr<OsmAnd::GeoTileObjectsProvider> WeatherForecast::Layer::createContourProvider() const
{
    return std::make_shared<OsmAnd::GeoTileObjectsProvider>(
        resources, time, static_cast<OsmAnd::BandIndex>(contourBand), true);
}


void WeatherForecast::removeManagedFile(const QString &path) const
{
    if (m_downloadDirectory.isEmpty() || path.isEmpty())
        return;
    const QFileInfo file(path);
    if (file.absolutePath() == QDir(m_downloadDirectory).absolutePath()
        && (file.fileName().startsWith(QStringLiteral("osmlin-GFS-"))
            || file.fileName().startsWith(QStringLiteral("osmlin-ECMWF-")))
        && file.suffix() == QStringLiteral("tifsqlite"))
        QFile::remove(path);
}

void WeatherForecast::setError(const QString &error)
{
    if (error == m_error)
        return;
    m_error = error;
    emit errorChanged();
}
