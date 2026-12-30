#pragma once

#include <QTcpServer>
#include <QTcpSocket>
#include <QPointer>
#include <QUrl>

#include <utility>

class ArticleImageServer : public QTcpServer
{
public:
    explicit ArticleImageServer(QByteArray png, bool failFirstRequest = false, bool hold = false)
        : m_png(std::move(png)), m_failFirstRequest(failFirstRequest), m_hold(hold)
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (auto *socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket, header = QByteArray()]() mutable {
                    header += socket->readAll();
                    if (!header.contains("\r\n\r\n"))
                        return;
                     ++m_requests;
                     const bool firstFailure = m_failFirstRequest && m_requests == 1;
                     if (m_hold) {
                         m_pending = socket;
                         return;
                     }
                     respond(socket, firstFailure);
                });
            }
        });
    }

    QUrl origin() const { return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(serverPort())); }
    QString imageUrl() const { return origin().resolved(QUrl(QStringLiteral("/image.png"))).toString(); }
    int requestCount() const { return m_requests; }
    void release(bool fail = false)
    {
        m_hold = false;
        if (m_pending)
            respond(m_pending, fail);
        m_pending = nullptr;
    }

private:
    void respond(QTcpSocket *socket, bool fail)
    {
        socket->write(fail ? "HTTP/1.1 503 Service Unavailable\r\n" : "HTTP/1.1 200 OK\r\n");
        socket->write("Content-Type: image/png\r\nContent-Length: "
                      + QByteArray::number(m_png.size()) + "\r\nConnection: close\r\n\r\n" + m_png);
        socket->disconnectFromHost();
    }
    QByteArray m_png;
    bool m_failFirstRequest = false;
    bool m_hold = false;
    QPointer<QTcpSocket> m_pending;
    int m_requests = 0;
};
