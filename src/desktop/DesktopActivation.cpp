#include "DesktopActivation.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QTimer>
#include <sys/stat.h>

namespace {
bool identity(const QByteArray &path, bool directory, quint64 &device, quint64 &inode)
{
    struct stat value {};
    if (::lstat(path.constData(), &value) || (directory ? !S_ISDIR(value.st_mode) : !S_ISREG(value.st_mode)))
        return false;
    device = quint64(value.st_dev);
    inode = quint64(value.st_ino);
    return true;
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

DesktopActivation::StartResult DesktopActivation::startForSetup(
    bool graphical, bool canForward, const QStringList &arguments,
    const QStringList &actions, const QByteArray &token)
{
    if (m_lock.isLocked())
        return StartResult::Failed;
    const auto result = start(graphical, canForward, arguments, actions, token);
    m_identityCaptured = result == StartResult::Owner
        && identity(QFile::encodeName(m_configDir), true, m_rootDevice, m_rootInode)
        && identity(QFile::encodeName(m_lock.fileName()), false, m_lockDevice, m_lockInode);
    if (m_identityCaptured)
        ++m_generation;
    return result;
}

bool DesktopActivation::ownsSetupDirectory(const QString &root) const
{
    quint64 rootDevice, rootInode, lockDevice, lockInode;
    return root == m_configDir && m_identityCaptured && m_lock.isLocked()
        && identity(QFile::encodeName(m_configDir), true, rootDevice, rootInode)
        && identity(QFile::encodeName(m_lock.fileName()), false, lockDevice, lockInode)
        && rootDevice == m_rootDevice && rootInode == m_rootInode
        && lockDevice == m_lockDevice && lockInode == m_lockInode;
}

SetupInventory DesktopActivation::inspectOwnedSetup(SetupFiles expected) const
{
    if (!ownsSetupDirectory(m_configDir))
        return SetupInventory::Unavailable;
    const auto result = inspectLockedSetupInventory(QFile::encodeName(m_configDir), m_lock, expected);
    return ownsSetupDirectory(m_configDir) ? result : SetupInventory::Unavailable;
}

void DesktopActivation::setReady(QObject *context, Handler handler)
{
    QObject::connect(&m_server, &QLocalServer::newConnection, context,
                     [this, context, handler] { accept(context, handler); });
    accept(context, handler);
}

void DesktopActivation::accept(QObject *context, const Handler &handler)
{
    while (auto *client = m_server.nextPendingConnection()) {
        client->setParent(context);
        QTimer::singleShot(5000, client, &QLocalSocket::disconnectFromServer);
        QObject::connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
        QObject::connect(client, &QLocalSocket::readyRead, client, [client, handler] {
            if (client->bytesAvailable() > 1024 * 1024) {
                client->disconnectFromServer();
                return;
            }
            if (!client->canReadLine())
                return;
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
            if (valid && handler(args, actions, payload.at(2).toString().toUtf8()))
                client->write("ok\n");
            else
                client->write("error\n");
            client->disconnectFromServer();
        });
    }
}

void DesktopActivation::release()
{
    m_server.close();
    m_identityCaptured = false;
    m_lock.unlock();
}
