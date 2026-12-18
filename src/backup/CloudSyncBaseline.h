#pragma once

#include <QByteArray>
#include <QString>

class QSettings;

class CloudSyncBaseline
{
public:
    static bool saveConfirmed(QSettings &settings, const QString &key, const QByteArray &hash,
                              qint64 remoteVersion, qint64 infoVersion, bool favorite,
                              const QString &localKey);
};
