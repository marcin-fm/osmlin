#include "DesktopActivation.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QPointer>
#include <QTimer>
#include <memory>
#include <poll.h>

namespace {
// On Linux, check only implicit hangup/error events. A write-half-closed
// peer can still receive the reply, so do not request POLLRDHUP.
bool livePeer(QLocalSocket *client)
{
    if (client->state() != QLocalSocket::ConnectedState || client->socketDescriptor() < 0)
        return false;
    pollfd peer{int(client->socketDescriptor()), 0, 0};
    return ::poll(&peer, 1, 0) == 0;
}
}

DesktopActivation::DesktopActivation(const QString &configDir)
    : m_configDir(configDir),
      m_lock(QDir(configDir).filePath(QStringLiteral("storage.lock")))
{
}

DesktopActivation::StartResult DesktopActivation::start(
    bool graphical, bool canForward, const QStringList &arguments,
    const QStringList &actions, const QByteArray &token)
{
    if (!QDir().mkpath(m_configDir)) {
        qCritical("Cannot create the application configuration directory.");
        return StartResult::Failed;
    }
    m_socketName = QStringLiteral("osmlin-") + QString::fromLatin1(
        QCryptographicHash::hash(QFileInfo(m_configDir).canonicalFilePath().toUtf8(),
                                 QCryptographicHash::Sha256).toHex());
    if (!m_lock.tryLock()) {
        if (canForward) {
            QLocalSocket socket;
            socket.connectToServer(m_socketName);
            if (socket.waitForConnected(5000)) {
                QJsonArray payload;
                payload.append(QJsonArray::fromStringList(arguments));
                payload.append(QJsonArray::fromStringList(actions));
                payload.append(QString::fromUtf8(token));
                socket.write(QJsonDocument(payload).toJson(QJsonDocument::Compact) + '\n');
                if (socket.waitForBytesWritten(5000) && socket.waitForReadyRead(30000)
                    && socket.readAll() == "ok\n")
                    return StartResult::Forwarded;
            }
        }
        qCritical("Another osmlin instance is using the data directory.");
        return StartResult::Failed;
    }
    if (graphical) {
        m_server.setSocketOptions(QLocalServer::UserAccessOption);
        QLocalServer::removeServer(m_socketName);
        if (!m_server.listen(m_socketName)) {
            qCritical("Cannot create the private activation endpoint.");
            return StartResult::Failed;
        }
    }
    return StartResult::Owner;
}

void DesktopActivation::setReady(QObject *context, Handler handler)
{
    QObject::connect(&m_server, &QLocalServer::newConnection, context,
                     [this, context, handler] { accept(context, handler); });
    accept(context, handler);
}

void DesktopActivation::accept(QObject *context, const Handler &handler)
{
    QPointer<QObject> alive(context);
    QPointer<QLocalServer> server(&m_server);
    while (auto *client = m_server.nextPendingConnection()) {
        client->setParent(context);
        QTimer::singleShot(5000, client, &QLocalSocket::disconnectFromServer);
        QObject::connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
        const auto dispatch = [client, server, handler, done = std::make_shared<bool>(false)] {
            if (*done || !server || !livePeer(client))
                return;
            if (client->bytesAvailable() > 1024 * 1024) {
                *done = true;
                client->disconnectFromServer();
                return;
            }
            if (!client->canReadLine())
                return;
            *done = true;
            const auto document = QJsonDocument::fromJson(client->readLine());
            const auto payload = document.array();
            bool valid = document.isArray() && payload.size() == 3
                && payload.at(0).isArray() && payload.at(1).isArray()
                && payload.at(2).isString();
            QStringList args, actions;
            if (valid) {
                for (const auto &v : payload.at(0).toArray()) {
                    valid = valid && v.isString();
                    args.append(v.toString());
                }
                for (const auto &v : payload.at(1).toArray()) {
                    valid = valid && v.isString();
                    actions.append(v.toString());
                }
            }
            if (!livePeer(client))
                return;
            QPointer<QLocalSocket> guard(client);
            const auto invoke = handler;
            const bool accepted = valid && invoke(args, actions, payload.at(2).toString().toUtf8());
            if (!guard)
                return;
            if (server && livePeer(client))
                client->write(accepted ? "ok\n" : "error\n");
            client->disconnectFromServer();
        };
        QObject::connect(client, &QLocalSocket::readyRead, client, dispatch);
        // A pending connection can already have emitted readyRead before setReady.
        dispatch();
        if (!alive || !server)
            return;
    }
}

void DesktopActivation::release()
{
    m_server.close();
    m_lock.unlock();
}
