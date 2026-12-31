#pragma once

#include "cloud/CloudInventory.h"
#include "cloud/CloudRestore.h"
#include "cloud/CloudHttpRequest.h"
#include "cloud/CloudSyncSchedule.h"
#include "cloud/CloudSyncPreferences.h"

#include <QList>
#include <QObject>
#include <QPair>
#include <QPointer>
#include <QUrl>
#include <QVariant>
#include <QtQmlIntegration>

class QJsonObject;
class QSettings;
class PlaceBackup;

// Account and inventory operations from Android's BackupHelper and AuthorizeFragment.
class CloudBackup : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by the application")
    Q_PROPERTY(State state READ state NOTIFY changed FINAL)
    Q_PROPERTY(QString email READ email NOTIFY changed FINAL)
    Q_PROPERTY(QString error READ error NOTIFY changed FINAL)
    Q_PROPERTY(QString preferenceError READ preferenceError NOTIFY changed FINAL)
    Q_PROPERTY(QString preferenceAction READ preferenceAction NOTIFY changed FINAL)
    Q_PROPERTY(QVariantMap pendingOptOuts READ pendingOptOuts NOTIFY changed FINAL)
    Q_PROPERTY(QString result READ result NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList files READ files NOTIFY changed FINAL)
    Q_PROPERTY(qint64 lastBackupTime READ lastBackupTime NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList localItems READ localItems NOTIFY localItemsChanged FINAL)
    Q_PROPERTY(bool autoSync READ autoSync WRITE setAutoSync NOTIFY changed FINAL)
    Q_PROPERTY(qint64 lastSyncTime READ lastSyncTime NOTIFY changed FINAL)
    Q_PROPERTY(qint64 lastManualRestoreTime READ lastManualRestoreTime NOTIFY changed FINAL)
    Q_PROPERTY(qint64 lastManualUploadTime READ lastManualUploadTime NOTIFY changed FINAL)
    Q_PROPERTY(QVariantMap conflict READ conflict NOTIFY changed FINAL)

public:
    enum State { SignedOut, CodeRequired, SignedIn };
    Q_ENUM(State)

    explicit CloudBackup(QSettings &settings, QUrl endpoint = QUrl(QStringLiteral("https://osmand.net/userdata/")));

    State state() const { return m_state; }
    QString email() const { return m_email; }
    QString error() const { return m_error; }
    QString preferenceError() const { return m_syncPreferences.error(); }
    QString preferenceAction() const { return m_state == SignedIn ? m_syncPreferences.actionToken() : QString(); }
    QVariantMap pendingOptOuts() const;
    Q_INVOKABLE void retryOptOut(const QString &type, const QString &token);
    QString result() const { return m_result; }
    bool busy() const { return m_request.busy(); }
    QVariantList files() const { return m_inventory.files(); }
    qint64 lastBackupTime() const { return m_inventory.lastBackupTime(); }

    Q_INVOKABLE bool canSubmitEmail(const QString &email) const;
    Q_INVOKABLE void begin(const QString &email, bool signIn);
    Q_INVOKABLE void verify(const QString &code);
    Q_INVOKABLE void resend();
    Q_INVOKABLE bool codeResendDue() const;
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void signOut();
    void setLocalBackup(PlaceBackup &backup);
    QVariantList localItems() const;
    bool autoSync() const;
    void setAutoSync(bool enabled);
    qint64 lastSyncTime() const;
    qint64 lastManualRestoreTime() const;
    qint64 lastManualUploadTime() const;
    QVariantMap conflict() const { return m_conflict; }
    Q_INVOKABLE bool syncCategoryEnabled(const QString &type) const;
    Q_INVOKABLE void setSyncCategoryEnabled(const QString &type, bool enabled);
    Q_INVOKABLE void syncNow();
    Q_INVOKABLE void retryPendingUpload();
    Q_INVOKABLE void resolveConflictWithLocal();
    Q_INVOKABLE void resolveConflictWithCloud();
    Q_INVOKABLE void upload(const QString &type, const QString &key);
    Q_INVOKABLE bool canRestore(const QVariantMap &version) const;
    Q_INVOKABLE void restore(const QVariantMap &version);
    Q_INVOKABLE void deleteVersion(const QVariantMap &version);
    Q_INVOKABLE bool canRestoreFromTrash(const QVariantMap &version) const;
    Q_INVOKABLE void restoreFromTrash(const QVariantMap &version);
    Q_INVOKABLE bool canMoveToTrash(const QVariantMap &version) const;
    Q_INVOKABLE void moveToTrash(const QVariantMap &version);
    static QString trashDeletionAge(qint64 deletedAt, qint64 now);
    Q_INVOKABLE QString trashDeletionDescription(qint64 deletedAt, qint64 now) const;

signals:
    void changed();
    void localItemsChanged();

private:
    using Form = QList<QPair<QString, QString>>;
    enum Operation {
        Probe, RequestCode, VerifyCode, ListFiles, DownloadFile, DownloadInfo, UploadFile, UploadInfo,
        DeleteVersion, RestoreTrash, TrashFile, TrashInfo, ListAfterDeletion, ListAfterChange, SyncList, SyncAfterUpload,
        ConflictCloudList, ConflictCloudDownload
    };

    struct PendingUpload {
        QString type;
        QString name;
        qint64 modified = 0;
        QByteArray info;
    };

    struct UploadReview {
        QString key;
        QByteArray hash;
    };

    void registerDevice(const QString &code, Operation operation);
    void requestCode(bool login);
    void listFiles(Operation operation);
    void send(Operation operation, const QString &path, const Form &fields, const QByteArray &gzip = {});
    void sendDownload(Operation operation, const QString &name, const QString &type, qint64 updated);
    void sendUpload(Operation operation, const QString &name, const QByteArray &gzip);
    void completeUpload(Operation operation, int code, int status, const QJsonObject &body);
    void completeConflictDownload(bool downloaded, const QByteArray &response);
    void completeConflictList(int status, bool hasError, const QJsonObject &body);
    void completeSyncList(Operation operation, int status, bool hasError, const QJsonObject &body);
    void completeRefresh(Operation operation, int status, bool hasError, const QJsonObject &body);
    void completeTrashInfo(int status, bool hasError, int code, const QJsonObject &body);
    void completeDeletion(Operation operation);
    void complete(Operation operation, int status, const QJsonObject &body);
    bool setDevice(const QJsonObject &body);
    bool readFiles(const QJsonObject &body);
    void setServiceError(int code, int status, const QString &detail);
    void scheduleSync(int delay = 60000);
    void nextSyncItem();
    void stopSync(const QString &message);
    QString syncKey() const;
    QString codeSentKey() const;

    friend class MapViewTest;

    QSettings &m_settings;
    QString m_email;
    CloudSyncSchedule m_schedule;
    CloudSyncPreferences m_syncPreferences;
    QVariantList m_syncItems;
    QByteArray m_syncHash;
    QString m_syncName;
    QString m_syncType;
    QString m_syncLocalKey;
    qint64 m_syncUploadedVersion = 0;
    qint64 m_syncUploadedInfoVersion = 0;
    bool m_syncing = false;
    bool m_manualUploadPreparing = false;
    bool m_retryReviewedUpload = false;
    UploadReview m_uploadReview;
    bool m_resolvingConflict = false;
    bool m_conflictUploadStarted = false;
    bool m_resolvingCloud = false;
    QVariantMap m_conflict;
    QUrl m_endpoint;
    CloudHttpRequest m_request;
    QString m_nativeDevice;
    QString m_device;
    QString m_token;
    QString m_error;
    QString m_result;
    CloudInventory m_inventory;
    PendingUpload m_uploading;
    QString m_trashInfoName;
    QPointer<PlaceBackup> m_backup;
    CloudRestore m_restore;
    State m_state = SignedOut;
    bool m_signIn = true;
};
