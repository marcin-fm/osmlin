#include "CloudSyncBaseline.h"

#include <QSettings>
#include <QVariant>

#include <utility>

bool CloudSyncBaseline::saveConfirmed(QSettings &settings, const QString &key, const QByteArray &hash,
                                      qint64 remoteVersion, qint64 infoVersion, bool favorite,
                                      const QString &localKey)
{
    const auto priorHash = settings.value(key + "/hash");
    const auto priorRemote = settings.value(key + "/remote");
    const auto priorInfo = settings.value(key + "/info");
    const auto priorLocalKey = settings.value(key + "/localKey");
    settings.remove(key + "/pending");
    settings.setValue(key + "/hash", hash);
    settings.setValue(key + "/remote", remoteVersion);
    settings.setValue(key + "/info", infoVersion);
    if (favorite)
        settings.setValue(key + "/localKey", localKey);
    settings.sync();
    if (settings.status() == QSettings::NoError)
        return true;

    // QSettings retains failed writes in its process-wide cache.
    // Preserve the uncertain upload and the old baseline there as
    // well as in the previously persisted journal.
    settings.setValue(key + "/pending", true);
    for (const auto &entry : {qMakePair(QStringLiteral("/hash"), priorHash),
                              qMakePair(QStringLiteral("/remote"), priorRemote),
                              qMakePair(QStringLiteral("/info"), priorInfo),
                              qMakePair(QStringLiteral("/localKey"), priorLocalKey)}) {
        if (entry.second.isValid())
            settings.setValue(key + entry.first, entry.second);
        else
            settings.remove(key + entry.first);
    }
    return false;
}
