#pragma once

#include <QByteArray>
#include <QList>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>

#include <functional>

namespace CloudBackupTestSupport {
class CloudServer : public QTcpServer
{
public:
    struct Request {
        QByteArray method;
        QString path;
        QUrlQuery fields;
        QByteArray contentType;
        QByteArray body;
    };

    struct Response {
        QByteArray status;
        QByteArray body;
        bool truncated = false;
        std::function<void()> beforeSend = {};
    };

    CloudServer()
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (hasPendingConnections()) {
                auto *socket = nextPendingConnection();
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, this, [this, socket, bytes = QByteArray()]() mutable {
                    bytes += socket->readAll();
                    const auto end = bytes.indexOf("\r\n\r\n");
                    if (end < 0)
                        return;
                    const auto headers = bytes.left(end).split('\n');
                    qsizetype size = 0;
                    QByteArray contentType;
                    for (const auto &header : headers) {
                        if (header.toLower().startsWith("content-length:"))
                            size = header.mid(15).trimmed().toLongLong();
                        if (header.toLower().startsWith("content-type:"))
                            contentType = header.mid(13).trimmed();
                    }
                    if (bytes.size() < end + 4 + size)
                        return;
                    const auto firstLine = headers.first().split(' ');
                    const auto url = QUrl::fromEncoded(firstLine.value(1));
                    const auto method = firstLine.value(0);
                    const auto payload = bytes.mid(end + 4, size);
                    const auto fields = contentType.startsWith("application/x-www-form-urlencoded")
                        ? QUrlQuery(QString::fromLatin1(payload)) : QUrlQuery(url);
                    requests.append({method, url.path(), fields, contentType, payload});
                    const auto [status, body, truncated, beforeSend] =
                        results.value(requests.size() - 1, {"500 Unexpected", "{}"});
                    if (beforeSend)
                        beforeSend();
                    socket->write("HTTP/1.1 " + status + "\r\nContent-Type: application/json\r\n"
                                  "Connection: close\r\nContent-Length: " + QByteArray::number(body.size() + (truncated || requests.size() == truncatedResponse ? 10 : 0))
                                  + "\r\n\r\n" + body);
                    socket->disconnectFromHost();
                });
            }
        });
    }

    QUrl endpoint() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/userdata/").arg(serverPort()));
    }

    QList<Request> requests;
    QList<Response> results;
    qsizetype truncatedResponse = 0;
};
} // namespace CloudBackupTestSupport
