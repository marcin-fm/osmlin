#pragma once

#include <QByteArray>
#include <QStringList>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>

namespace OsmNotesTestSupport {

inline const QByteArray noteResponse =
    "<osm version=\"0.6\">"
    "<note lat=\"56.92607\" lon=\"24.159547\"><id>41</id><status>open</status><comments>"
    "<comment><user>Surveyor</user><text>Missing entrance &amp; ramp</text></comment></comments></note>"
    "<note lat=\"56.927\" lon=\"24.160\"><id>42</id><status>closed</status><comments>"
    "<comment><text>Already fixed</text></comment></comments></note></osm>";

inline const QByteArray publishedNoteResponse =
    "<osm version=\"0.6\">"
    "<note lat=\"56.92607\" lon=\"24.159547\"><id>51</id><status>open</status><comments>"
    "<comment><text>New entrance</text></comment></comments></note></osm>";

class NotesServer : public QTcpServer
{
public:
    NotesServer()
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (hasPendingConnections()) {
                auto *socket = nextPendingConnection();
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket, header = QByteArray()]() mutable {
                    header += socket->readAll();
                    const auto end = header.indexOf("\r\n\r\n");
                    if (end < 0)
                        return;
                    const auto lines = header.left(end).split('\n');
                    qsizetype length = 0;
                    QByteArray authorization;
                    for (const auto &line : lines) {
                        if (line.toLower().startsWith("content-length:"))
                            length = line.mid(15).trimmed().toLongLong();
                        if (line.toLower().startsWith("authorization:"))
                            authorization = line.mid(14).trimmed();
                    }
                    if (header.size() < end + 4 + length)
                        return;
                    const auto request = lines.first().split(' ');
                    const auto url = QUrl::fromEncoded(request.value(1));
                    if (url.path() == QStringLiteral("/oauth2/token")) {
                        tokenRequests.append(QUrlQuery(QString::fromLatin1(header.mid(end + 4, length))));
                        socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
                                      "Connection: close\r\nContent-Length: "
                                      + QByteArray::number(tokenBody.size()) + "\r\n\r\n" + tokenBody);
                        socket->disconnectFromHost();
                        return;
                    }
                    const bool publishing = request.value(0) == "POST";
                    if (publishing) {
                        posts.append(request.value(1));
                        postAuthorizations.append(authorization);
                    } else {
                        boxes.append(QUrlQuery(url).queryItemValue(QStringLiteral("bbox")));
                        if (holdGetResponses) {
                            connect(socket, &QTcpSocket::disconnected, this, [this] {
                                heldGetDisconnected = true;
                            });
                            return;
                        }
                    }
                    const auto responseBody = publishing ? postBody : body;
                    const auto status = publishing ? postStatus : QByteArray("200 OK");
                    socket->write("HTTP/1.1 " + status + "\r\nContent-Type: text/xml\r\n"
                                  + (publishing ? postHeaders : QByteArray())
                                  + "Connection: close\r\nContent-Length: "
                                  + QByteArray::number(responseBody.size()) + "\r\n\r\n" + responseBody);
                    socket->disconnectFromHost();
                });
            }
        });
    }

    QUrl endpoint() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1/api/0.6/notes").arg(serverPort()));
    }

    QByteArray body = noteResponse;
    QByteArray postBody = publishedNoteResponse;
    QByteArray postStatus = "200 OK";
    QByteArray postHeaders;
    QByteArray tokenBody = R"({"access_token":"test-access","token_type":"Bearer","scope":"write_notes write_api write_gpx"})";
    QList<QUrlQuery> tokenRequests;
    QStringList boxes;
    QList<QByteArray> posts;
    QList<QByteArray> postAuthorizations;
    bool holdGetResponses = false;
    bool heldGetDisconnected = false;
};

} // namespace OsmNotesTestSupport
