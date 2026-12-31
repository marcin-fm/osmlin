#pragma once

#include <QLocalServer>
#include <QLockFile>
#include <QStringList>

#include <functional>

#include "settings/SetupInventory.h"

class QObject;

// Owns the storage lock and the private, per-configuration activation endpoint.
class DesktopActivation
{
public:
    enum class StartResult { Owner, Forwarded, Failed };
    using Handler = std::function<bool(const QStringList &, const QStringList &, const QByteArray &)>;

    explicit DesktopActivation(const QString &configDir);
    StartResult start(bool graphical, bool canForward, const QStringList &arguments,
                      const QStringList &actions, const QByteArray &token);
    StartResult startForSetup(bool graphical, bool canForward, const QStringList &arguments,
                              const QStringList &actions, const QByteArray &token);
    void setReady(QObject *context, Handler handler);
    void release();
    // Advisory only; this does not authorize setup or storage access.
    SetupInventory inspectOwnedSetup(SetupFiles expected = SetupFiles::None) const;
    bool ownsSetupDirectory(const QString &root) const;
    quint64 setupGeneration() const { return m_identityCaptured ? m_generation : 0; }

private:
    friend class ActivationLifetimeTest;
    void accept(QObject *context, const Handler &handler);

    QString m_configDir;
    QString m_socketName;
    QLockFile m_lock;
    QLocalServer m_server;
    quint64 m_rootDevice = 0, m_rootInode = 0, m_lockDevice = 0, m_lockInode = 0;
    bool m_identityCaptured = false;
    quint64 m_generation = 0;
};
