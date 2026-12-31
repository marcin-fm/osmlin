#pragma once

#include <QHash>
#include <QString>
#include <QUuid>
#include <QtGlobal>

class QSettings;
class CloudSyncSchedule;

// Account-scoped consent and its in-flight invalidation belong together.
// The account service still owns requests, conflict review and notifications.
class CloudSyncPreferences
{
public:
    struct Preparation {
        quint64 generation;
        quint64 consent;
        quint64 categoryConsent;
        QString previousCategory;
    };

    CloudSyncPreferences(QSettings &settings, const QString &email, CloudSyncSchedule &schedule);
    QString key() const;
    bool autoSync() const;
    bool categoryEnabled(const QString &type) const;
    QString pendingToken(const QString &type) const;
    bool retryOff(const QString &type, const QString &token);
    void accountChanged();
    QString actionToken() const { return m_actionToken; }
    QString error() const { return m_error; }
    bool setCategory(const QString &type, bool enabled, bool uploading, const QString &uploadType,
                     const QString &errorMessage);
    void setAutoSync(bool enabled, bool uploading, bool conflictUploadStarted, const QString &errorMessage);
    bool pauseForCloudRestore();
    void clearError() { m_error.clear(); }

    quint64 generation() const { return m_generation; }
    quint64 consent() const { return m_consent; }
    void startSync() { ++m_generation; }
    void signOut() { ++m_generation; accountChanged(); }
    void replaceBackup() { ++m_consent; }
    Preparation beginPreparation(const QString &type);
    void endPreparation(const Preparation &preparation);
    bool current(const Preparation &preparation) const;
    void beginUpload();
    bool autoSyncRevoked() const { return m_uploadAutoSyncRevoked; }
    bool categoryRevoked() const { return m_uploadCategoryRevoked; }

private:
    void save(const QString &key, bool enabled, const QString &errorMessage);
    QString settingFor(const QString &type) const;
    static bool supportedCategory(const QString &type);

    QSettings &m_settings;
    const QString &m_email;
    CloudSyncSchedule &m_schedule;
    QString m_error;
    // Keep unsaved revocations across sign-out, but never across processes.
    QHash<QString, QString> m_pending;
    QString m_actionToken = QUuid::createUuid().toString();
    quint64 m_generation = 0;
    quint64 m_consent = 0;
    quint64 m_categoryConsent = 0;
    QString m_preparingCategory;
    bool m_uploadCategoryRevoked = false;
    bool m_uploadAutoSyncRevoked = false;
};
