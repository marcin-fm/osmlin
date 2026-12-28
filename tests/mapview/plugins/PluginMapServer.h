#pragma once

#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>

class PluginMapServer
{
public:
    explicit PluginMapServer(const QByteArray &archive)
        : mapArchive(archive)
    {
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            auto *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                if (!socket->canReadLine())
                    return;
                const auto request = socket->readLine().trimmed();
                requests.append(request);
                socket->readAll();
                if (request.startsWith("GET /second.json ") && holdSecond) {
                    heldSecond = socket;
                    return;
                }
                if (request.startsWith("GET /index.json ") && offlineFeed) {
                    socket->disconnectFromHost();
                    return;
                }
                if (request.startsWith("GET /index.json ") && holdFeed) {
                    heldFeed = socket;
                    return;
                }
                if (request.startsWith("GET /harbor.zip ") && holdMap) {
                    heldMap = socket;
                    return;
                }
                const auto feed = QByteArrayLiteral(R"({"maps":[{"file":"Outer_harbor_2.obf.zip","title":"Outer harbor survey","description":"Pier A &amp; B","bytes":123.75,"expanded":"234.5","updated":1700000000.75,"action":"dOwNlOaD","actionLabel":"Get outer","url":")")
                    + QByteArray("http://127.0.0.1:") + QByteArray::number(server.serverPort())
                    + "/outer.zip\"}]}";
                const auto wrongSuffix = QByteArrayLiteral(R"({"maps":[{"file":"invalid.gpx","url":"http://127.0.0.1/invalid.gpx"}]})");
                const auto body = request.startsWith("GET /second.json ") ? QByteArrayLiteral(R"({"maps":[]})")
                    : request.startsWith("GET /index.json ")
                    ? (malformedFeed ? QByteArrayLiteral("invalid JSON") : wrongSuffixFeed ? wrongSuffix : feed) : mapArchive;
                socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                              + QByteArray::number(body.size()) + "\r\n\r\n");
                socket->write(body);
                socket->disconnectFromHost();
            });
        });
    }

    bool listen() { return server.listen(QHostAddress::LocalHost); }
    quint16 port() const { return server.serverPort(); }

    QList<QByteArray> requests;
    bool malformedFeed = true;
    bool wrongSuffixFeed = false;
    bool offlineFeed = false;
    bool holdFeed = false;
    bool holdSecond = false;
    bool holdMap = false;
    QPointer<QTcpSocket> heldFeed;
    QPointer<QTcpSocket> heldSecond;
    QPointer<QTcpSocket> heldMap;

private:
    const QByteArray mapArchive;
    QTcpServer server;
};
