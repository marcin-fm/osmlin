#pragma once

#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QHash>
#include <QPointer>

#include <utility>

class StreetImageryTileServer : public QTcpServer
{
public:
    explicit StreetImageryTileServer(QByteArray tile, const QString &path = QStringLiteral("/api/map/2/"))
        : m_path(path), m_tile(std::move(tile))
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (hasPendingConnections()) {
                auto *socket = nextPendingConnection();
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket, header = QByteArray()]() mutable {
                    header += socket->readAll();
                    if (!header.contains("\r\n\r\n"))
                        return;
                    const QByteArray target = header.split(' ').value(1);
                    requests.append(target);
                    const bool photo = target.startsWith(m_path.toUtf8() + "photo?");
                    const bool sequence = target.startsWith("/api/collections/") || target.startsWith("/api/images?");
                    const bool users = target.startsWith("/api/users/search?");
                    if (sequence && holdSequence) {
                        heldSequence = socket;
                        return;
                    }
                    QByteArray body;
                    if (users)
                        body = usersBody;
                    else if (sequence)
                        body = sequenceBodies.value(target, sequenceBody);
                    else if (photo)
                        body = photoBody;
                    else if (malformed)
                        body = QByteArray("\x0a", 1);
                    else if (selectedPath.isEmpty() || target == selectedPath)
                        body = m_tile;
                    // Other tiles intentionally return HTTP 200 with an empty body.
                    socket->write(QByteArray("HTTP/1.1 ") + (users ? usersStatus : QByteArray("200 OK")) + "\r\nContent-Type: "
                                   + QByteArray(sequence || users ? "application/json" : photo ? "image/png" : "application/vnd.mapbox-vector-tile") + "\r\n"
                                  "Connection: close\r\nContent-Length: " + QByteArray::number(body.size())
                                  + "\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
            }
        });
    }

    QUrl photoEndpoint() const { return endpoint().resolved(QUrl(QStringLiteral("photo"))); }

    QUrl endpoint() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(serverPort()) + m_path);
    }

    QList<QByteArray> requests;
    void setTile(QByteArray tile) { m_tile = std::move(tile); }
    QByteArray selectedPath;
    QByteArray photoBody;
    QByteArray sequenceBody;
    QByteArray usersBody;
    QByteArray usersStatus = "200 OK";
    QHash<QByteArray, QByteArray> sequenceBodies;
    bool malformed = false;
    bool holdSequence = false;
    QPointer<QTcpSocket> heldSequence;

private:
    const QString m_path;
    QByteArray m_tile;
};
