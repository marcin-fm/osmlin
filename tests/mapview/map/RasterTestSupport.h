#pragma once

#include <QBuffer>
#include <QImage>
#include <QList>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTcpServer>
#include <QTcpSocket>

namespace RasterTestSupport {

inline bool chooserContained(QQuickWindow *window, QObject *dialog)
{
    auto *background = dialog->property("background").value<QQuickItem *>();
    if (!background || !background->parentItem() || !dialog->property("opened").toBool())
        return false;
    for (auto *item : {background, background->parentItem()}) {
        const auto bounds = item->mapRectToScene(item->boundingRect());
        if (!bounds.isValid() || bounds.left() <= 0 || bounds.top() <= 0
            || bounds.right() >= window->width() || bounds.bottom() >= window->height())
            return false;
    }
    auto *content = dialog->property("contentItem").value<QQuickItem *>();
    auto *footer = dialog->property("footer").value<QQuickItem *>();
    return content && footer && footer->isVisible()
        && content->mapRectToScene(content->boundingRect()).bottom()
            <= footer->mapRectToScene(footer->boundingRect()).top();
}

inline bool actionReachable(QObject *dialog, QQuickItem *action)
{
    auto *content = dialog->property("contentItem").value<QQuickItem *>();
    if (!content || !action || !action->isVisible() || !action->isEnabled())
        return false;
    const auto bounds = action->mapRectToScene(action->boundingRect());
    if (!bounds.isValid() || !content->mapRectToScene(content->boundingRect()).contains(bounds))
        return false;
    for (auto *parent = action->parentItem(); parent; parent = parent->parentItem()) {
        if (parent->clip() && !parent->mapRectToScene(parent->boundingRect()).contains(bounds))
            return false;
    }
    return true;
}

struct ScopedSqliteConnection
{
    Q_DISABLE_COPY_MOVE(ScopedSqliteConnection)

    ScopedSqliteConnection(const QString &connectionName, const QString &path)
        : name(connectionName), database(QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name))
    {
        database.setDatabaseName(path);
    }

    ~ScopedSqliteConnection()
    {
        database = {};
        QSqlDatabase::removeDatabase(name);
    }

    const QString name;
    QSqlDatabase database;
};

inline void servePngTiles(QTcpServer &server, const QByteArray &png, QList<QByteArray> &requests)
{
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&server, png, &requests] {
        while (server.hasPendingConnections()) {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [&requests, png, socket, header = QByteArray()]() mutable {
                header += socket->readAll();
                if (!header.contains("\r\n\r\n"))
                    return;
                requests.append(header);
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nConnection: close\r\nContent-Length: "
                              + QByteArray::number(png.size()) + "\r\n\r\n" + png);
                socket->disconnectFromHost();
            });
        }
    });
}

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
