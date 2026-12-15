#pragma once

#include <QBuffer>
#include <QImage>
#include <QScopeGuard>
#include <QSqlDatabase>
#include <QSqlQuery>

namespace RasterTestSupport {

inline QByteArray pngTile(QRgb color, QImage::Format format = QImage::Format_RGB32)
{
    QImage tile(256, 256, format);
    tile.fill(color);
    QByteArray png;
    QBuffer buffer(&png);
    if (!buffer.open(QIODevice::WriteOnly) || !tile.save(&buffer, "PNG"))
        return {};
    return png;
}

inline bool writeDatabase(const QString &path, const QByteArray &image, int x, int y, int zoom, bool bigPlanet,
                          int minZoom = -1, int maxZoom = -1)
{
    const auto connection = QStringLiteral("raster-fixture");
    const auto remove = qScopeGuard([&] { QSqlDatabase::removeDatabase(connection); });
    auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
    db.setDatabaseName(path);
    if (!db.open())
        return false;
    QSqlQuery query(db);
    if (!query.exec(QStringLiteral("CREATE TABLE info(title, tilenumbering, minzoom, maxzoom, inverted_y, tilesize)"))
        || !query.exec(QStringLiteral("CREATE TABLE tiles(x, y, z, s, image, time, PRIMARY KEY(x,y,z,s))")))
        return false;
    const int storedZoom = bigPlanet ? 17 - zoom : zoom;
    query.prepare(QStringLiteral("INSERT INTO info VALUES('Offline tiles', ?, ?, ?, 1, 256)"));
    query.addBindValue(bigPlanet ? QStringLiteral("BigPlanet") : QStringLiteral("simple"));
    query.addBindValue(minZoom < 0 ? (bigPlanet ? storedZoom - 1 : storedZoom) : minZoom);
    query.addBindValue(maxZoom < 0 ? (bigPlanet ? storedZoom : storedZoom + 1) : maxZoom);
    if (!query.exec())
        return false;
    query.prepare(QStringLiteral("INSERT INTO tiles VALUES(?, ?, ?, 0, ?, 0)"));
    query.addBindValue(x);
    query.addBindValue(y);
    query.addBindValue(storedZoom);
    query.addBindValue(image);
    return query.exec();
}

}
