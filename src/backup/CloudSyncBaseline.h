#pragma once

#include <QByteArray>
#include <QString>

class QSettings;

// Owns durable item identity and comparison rules for cloud sync.
class CloudSyncBaseline
{
public:
    static QByteArray contentHash(const QString &type, const QByteArray &data, const QByteArray &info);
    static QString itemKey(const QString &accountKey, const QString &type, const QString &name);
    static bool remoteChanged(const QSettings &settings, const QString &key, qint64 remoteVersion,
                              qint64 infoVersion, bool ambiguousFavorite, const QString &localKey);
    static bool uploadPending(const QSettings &settings, const QString &key);

    static bool saveConfirmed(QSettings &settings, const QString &key, const QByteArray &hash,
                              qint64 remoteVersion, qint64 infoVersion, bool favorite,
                              const QString &localKey);
};
