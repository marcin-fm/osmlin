#include "LocalRasterSource.h"

#include <OsmAndCore/IQueryController.h>
#include <OsmAndCore/Map/MapDataProviderHelpers.h>
#include <OsmAndCore/SkiaUtilities.h>
#include <OsmAndCore/Utilities.h>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QTextStream>

#include <sqlite3.h>

#include <algorithm>

namespace {
using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

Statement prepare(sqlite3 *db, const char *sql)
{
    sqlite3_stmt *statement = nullptr;
    sqlite3_prepare_v2(db, sql, -1, &statement, nullptr);
    return Statement(statement, sqlite3_finalize);
}

int integer(const QHash<QString, QString> &metadata, const QString &key, int fallback)
{
    bool ok = false;
    const int value = metadata.value(key).toInt(&ok);
    return ok ? value : fallback;
}

bool validTileSize(int size)
{
    return size > 0 && size <= 4096;
}
}

struct LocalRasterSource::Database
{
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> connection{nullptr, sqlite3_close};
    Statement tile{nullptr, sqlite3_finalize};
};

LocalRasterSource::LocalRasterSource(const QString &path)
    : m_path(path), m_title(QFileInfo(path).fileName())
{
}

LocalRasterSource::~LocalRasterSource() = default;

std::shared_ptr<LocalRasterSource> LocalRasterSource::open(const QString &path)
{
    const QFileInfo file(path);
    if (path.isEmpty() || !file.isReadable())
        return {};
    auto source = std::shared_ptr<LocalRasterSource>(new LocalRasterSource(file.canonicalFilePath()));
    if (file.isDir())
        return source->readDirectory() ? source : nullptr;
    if (file.isFile() && file.suffix().compare(QStringLiteral("sqlitedb"), Qt::CaseInsensitive) == 0)
        return source->readDatabase() ? source : nullptr;
    return {};
}

bool LocalRasterSource::readDatabase()
{
    auto database = std::make_unique<Database>();
    sqlite3 *connection = nullptr;
    const int status = sqlite3_open_v2(QFile::encodeName(m_path).constData(), &connection,
                                      SQLITE_OPEN_READONLY, nullptr);
    database->connection.reset(connection);
    if (status != SQLITE_OK)
        return false;
    database->tile = prepare(connection, "SELECT image FROM tiles WHERE x=? AND y=? AND z=? LIMIT 1");
    const auto sample = prepare(connection, "SELECT x,y,z,image FROM tiles WHERE length(image)>0 LIMIT 64");
    if (!database->tile || !sample)
        return false;

    QHash<QString, QString> metadata;
    if (const auto info = prepare(connection, "SELECT * FROM info LIMIT 1");
        info && sqlite3_step(info.get()) == SQLITE_ROW) {
        for (int i = 0; i < sqlite3_column_count(info.get()); ++i) {
            metadata.insert(QString::fromUtf8(sqlite3_column_name(info.get(), i)).toLower(),
                            QString::fromUtf8(reinterpret_cast<const char *>(sqlite3_column_text(info.get(), i))));
        }
    }

    const auto title = metadata.value(QStringLiteral("title")).trimmed();
    m_title = title.isEmpty() ? QFileInfo(m_path).completeBaseName() : title;
    m_bigPlanet = metadata.value(QStringLiteral("tilenumbering"), QStringLiteral("BigPlanet"))
        .compare(QStringLiteral("BigPlanet"), Qt::CaseInsensitive) == 0;
    const int min = integer(metadata, QStringLiteral("minzoom"), m_bigPlanet ? 0 : 1);
    const int max = integer(metadata, QStringLiteral("maxzoom"), 17);
    m_minZoom = std::clamp(m_bigPlanet ? 17 - qint64(max) : qint64(min), qint64(0), qint64(30));
    m_maxZoom = std::clamp(m_bigPlanet ? 17 - qint64(min) : qint64(max), qint64(m_minZoom), qint64(30));
    m_ellipsoid = integer(metadata, QStringLiteral("ellipsoid"), 0) == 1;

    while (sqlite3_step(sample.get()) == SQLITE_ROW) {
        const auto storedZoom = sqlite3_column_int64(sample.get(), 2);
        if (storedZoom < -13 || storedZoom > 30)
            continue;
        const int zoom = m_bigPlanet ? 17 - int(storedZoom) : int(storedZoom);
        const auto image = OsmAnd::SkiaUtilities::createImageFromData(QByteArray(
            static_cast<const char *>(sqlite3_column_blob(sample.get(), 3)), sqlite3_column_bytes(sample.get(), 3)));
        if (!image || image->width() != image->height() || !validTileSize(image->width()))
            continue;
        if (!setInitialTile(sqlite3_column_int(sample.get(), 0), sqlite3_column_int(sample.get(), 1), zoom))
            continue;
        const int size = integer(metadata, QStringLiteral("tilesize"), image->width());
        m_tileSize = validTileSize(size) ? size : image->width();
        m_database = std::move(database);
        return true;
    }
    // An Android-created database can have a valid schema but no tiles yet.
    // A nonempty database with undecodable tiles must not be accepted as empty.
    const auto anyTile = prepare(connection, "SELECT 1 FROM tiles LIMIT 1");
    if (anyTile && sqlite3_step(anyTile.get()) == SQLITE_DONE) {
        const int size = integer(metadata, QStringLiteral("tilesize"), 256);
        m_tileSize = validTileSize(size) ? size : 256;
        m_database = std::move(database);
        return true;
    }
    return false;
}

bool LocalRasterSource::readDirectory()
{
    QHash<QString, QString> metadata;
    const QDir root(m_path);
    QFile info(root.filePath(QStringLiteral(".metainfo")));
    if (info.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream stream(&info);
        QString key;
        while (!stream.atEnd()) {
            const auto line = stream.readLine().trimmed();
            if (line.startsWith(u'[') && line.endsWith(u']'))
                key = line.mid(1, line.size() - 2).toLower();
            else if (!line.isEmpty() && !key.isEmpty()) {
                metadata.insert(key, line);
                key.clear();
            }
        }
    }

    m_minZoom = std::clamp(integer(metadata, QStringLiteral("min_zoom"), 1), 0, 30);
    m_maxZoom = std::clamp(integer(metadata, QStringLiteral("max_zoom"), 18), m_minZoom, 30);
    m_ellipsoid = metadata.value(QStringLiteral("ellipsoid")).compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0;
    const auto preferredExtension = metadata.value(QStringLiteral("ext"));
    QDirIterator tiles(m_path, {QStringLiteral("*.tile")}, QDir::Files, QDirIterator::Subdirectories);
    while (tiles.hasNext()) {
        const auto tile = tiles.next();
        const auto components = root.relativeFilePath(tile).split(u'/');
        if (components.size() != 3)
            continue;
        bool zoomOk = false, xOk = false, yOk = false;
        const auto imageName = components[2].chopped(5);
        const auto dot = imageName.indexOf(u'.');
        if (dot < 1)
            continue;
        const auto extension = imageName.mid(dot);
        if (!preferredExtension.isEmpty() && extension != preferredExtension)
            continue;
        const int zoom = components[0].toInt(&zoomOk);
        const int x = components[1].toInt(&xOk);
        const int y = imageName.left(dot).toInt(&yOk);
        if (!zoomOk || !xOk || !yOk || !setInitialTile(x, y, zoom))
            continue;
        const auto image = OsmAnd::SkiaUtilities::createImageFromFile(QFileInfo(tile));
        if (!image || image->width() != image->height() || !validTileSize(image->width()))
            continue;
        m_extension = extension;
        const int size = integer(metadata, QStringLiteral("tile_size"), image->width());
        m_tileSize = validTileSize(size) ? size : image->width();
        return true;
    }
    return false;
}

bool LocalRasterSource::setInitialTile(int x, int y, int zoom)
{
    if (zoom < m_minZoom || zoom > m_maxZoom || x < 0 || y < 0 || x >= (1 << zoom) || y >= (1 << zoom))
        return false;
    m_initialZoom = std::max(1, zoom);
    m_center = QPointF(OsmAnd::Utilities::getLongitudeFromTile(zoom, x + 0.5),
                      OsmAnd::Utilities::getLatitudeFromTile(zoom, y + 0.5));
    return true;
}

OsmAnd::ZoomLevel LocalRasterSource::getMinZoom() const
{
    return OsmAnd::ZoomLevel(m_minZoom);
}

OsmAnd::ZoomLevel LocalRasterSource::getMaxZoom() const
{
    return OsmAnd::ZoomLevel(m_maxZoom);
}

sk_sp<const SkImage> LocalRasterSource::readTile(int x, int y, int zoom) const
{
    sk_sp<const SkImage> image;
    if (m_database) {
        QMutexLocker lock(&m_databaseLock);
        auto *query = m_database->tile.get();
        sqlite3_bind_int(query, 1, x);
        sqlite3_bind_int(query, 2, y);
        // Android's inverted_y flag applies to the download URL, not stored rows.
        sqlite3_bind_int(query, 3, m_bigPlanet ? 17 - zoom : zoom);
        if (sqlite3_step(query) == SQLITE_ROW) {
            image = OsmAnd::SkiaUtilities::createImageFromData(QByteArray(
                static_cast<const char *>(sqlite3_column_blob(query, 0)), sqlite3_column_bytes(query, 0)));
        }
        sqlite3_reset(query);
    } else {
        const auto name = QStringLiteral("%1/%2/%3%4.tile").arg(zoom).arg(x).arg(y).arg(m_extension);
        const QFileInfo file(QDir(m_path).filePath(name));
        if (file.isFile())
            image = OsmAnd::SkiaUtilities::createImageFromFile(file);
    }
    if (image && image->width() == image->height() && validTileSize(image->width()))
        return image;
    return {};
}

bool LocalRasterSource::obtainData(const OsmAnd::IMapDataProvider::Request &request,
                                  std::shared_ptr<OsmAnd::IMapDataProvider::Data> &outData,
                                  std::shared_ptr<OsmAnd::Metric> *metric)
{
    outData.reset();
    if (metric)
        metric->reset();
    const auto &tile = OsmAnd::MapDataProviderHelpers::castRequest<Request>(request);
    if (tile.zoom < m_minZoom || tile.zoom > m_maxZoom)
        return true;
    if (tile.queryController && tile.queryController->isAborted())
        return false;
    const int x = tile.tileId.x;
    int y = tile.tileId.y;
    double offset = 0;
    if (m_ellipsoid) {
        const auto latitude = OsmAnd::Utilities::getLatitudeFromTile(tile.zoom, y);
        const auto row = OsmAnd::Utilities::getTileEllipsoidNumberAndOffsetY(tile.zoom, latitude, m_tileSize);
        y = int(row.x);
        offset = row.y;
    }
    auto image = readTile(x, y, tile.zoom);
    if (offset > 0)
        image = OsmAnd::SkiaUtilities::createTileImage(image, readTile(x, y + 1, tile.zoom), offset);
    if (image) {
        outData = std::make_shared<Data>(tile.tileId, tile.zoom,
            OsmAnd::AlphaChannelPresence::Present, getTileDensityFactor(), std::move(image));
    }
    return true;
}

void LocalRasterSource::obtainDataAsync(const OsmAnd::IMapDataProvider::Request &request,
                                       ObtainDataAsyncCallback callback, bool collectMetric)
{
    OsmAnd::MapDataProviderHelpers::nonNaturalObtainDataAsync(shared_from_this(), request, callback, collectMetric);
}
