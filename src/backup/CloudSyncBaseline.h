#pragma once

#include <QByteArray>
#include <QString>

class QSettings;

// Owns the durable item baseline and uncertain-upload journal for cloud sync.
class CloudSyncBaseline
{
public:
    static QByteArray contentHash(const QString &type, const QByteArray &data, const QByteArray &info);
    static QString itemKey(const QString &accountKey, const QString &type, const QString &name);
    static bool remoteChanged(const QSettings &settings, const QString &key, qint64 remoteVersion,
                              qint64 infoVersion, bool ambiguousFavorite, const QString &localKey);
    static bool uploadPending(const QSettings &settings, const QString &key);
    static bool shouldSkipUpload(const QSettings &settings, const QString &key, const QByteArray &hash,
                                 bool pending, bool resolving);

    static bool beginUpload(QSettings &settings, const QString &key);
    static bool saveConfirmed(QSettings &settings, const QString &key, const QByteArray &hash,
                              qint64 remoteVersion, qint64 infoVersion, bool favorite,
                              const QString &localKey);
};
