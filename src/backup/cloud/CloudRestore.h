#pragma once

#include <QByteArray>
#include <QPointer>
#include <QVariantMap>

#include <functional>

class PlaceBackup;
class QSettings;

// Owns the pending manual restore and applies a downloaded version as a local copy.
class CloudRestore
{
public:
    CloudRestore(QObject *owner, QSettings &settings, QPointer<PlaceBackup> &backup, QString &error, QString &result,
                 std::function<QString()> syncKey);

    void begin(const QVariantMap &row);
    const QVariantMap &row() const { return m_row; }
    void clearRow();
    void clear();
    void saveDownload(QByteArray body);
    QByteArray takeDownload();
    bool complete(const QByteArray &body, const QByteArray &info = {}, bool expectedInfo = false);

private:
    void recordManualRestore();

    QPointer<QObject> m_owner;
    QSettings &m_settings;
    QPointer<PlaceBackup> &m_backup;
    QString &m_error;
    QString &m_result;
    std::function<QString()> m_syncKey;
    QVariantMap m_row;
    QByteArray m_download;
};
