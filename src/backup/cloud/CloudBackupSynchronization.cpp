#include "backup/CloudBackup.h"
#include "backup/CloudGpx.h"
#include "backup/CloudSyncBaseline.h"
#include "backup/PlaceBackup.h"

#include <QPointer>
#include <QSettings>

QString CloudBackup::syncKey() const { return m_syncPreferences.key(); }
bool CloudBackup::autoSync() const { return m_syncPreferences.autoSync(); }
qint64 CloudBackup::lastSyncTime() const { return m_settings.value(syncKey() + "/lastSuccess", 0).toLongLong(); }
qint64 CloudBackup::lastManualRestoreTime() const { return m_settings.value(syncKey() + "/lastManualRestore", 0).toLongLong(); }
qint64 CloudBackup::lastManualUploadTime() const { return m_settings.value(syncKey() + "/lastManualUpload", 0).toLongLong(); }

bool CloudBackup::syncCategoryEnabled(const QString &type) const
{
    return m_syncPreferences.categoryEnabled(type);
}

QVariantMap CloudBackup::pendingOptOuts() const
{
    QVariantMap result;
    if (m_state == SignedIn) {
        for (const auto &type : QStringList{"", "GPX", "FAVOURITES", "SEARCH_HISTORY", "NAVIGATION_HISTORY"}) {
            const auto token = m_syncPreferences.pendingToken(type);
            if (!token.isEmpty())
                result.insert(type, token);
        }
    }
    return result;
}

void CloudBackup::retryOptOut(const QString &type, const QString &token)
{
    if (m_state != SignedIn || token.isEmpty() || token != m_syncPreferences.pendingToken(type))
        return;
    // Saving a revocation never schedules a backup or retries an upload.
    m_syncPreferences.retryOff(type, token);
    emit changed();
}

void CloudBackup::setSyncCategoryEnabled(const QString &type, bool enabled)
{
    if (m_state != SignedIn)
        return;
    if (!m_syncPreferences.setCategory(type, enabled, m_syncing && !m_uploading.name.isEmpty(),
                                       m_uploading.type,
                                       tr("Could not save the cloud backup category setting. Check storage before restarting.")))
        return;
    if (!enabled) {
        m_retryReviewedUpload = false;
        m_uploadReview = {};
        // A request already sent must still be reconciled, not reclassified.
        if (!m_conflictUploadStarted)
            m_resolvingConflict = false;
    }
    if (m_syncPreferences.pendingToken(type).isEmpty())
        scheduleSync();
    emit changed();
}

void CloudBackup::setAutoSync(bool enabled)
{
    if (m_state != SignedIn || !m_syncPreferences.pendingToken({}).isEmpty())
        return;
    m_syncPreferences.setAutoSync(enabled, m_syncing && !m_uploading.name.isEmpty(), m_conflictUploadStarted,
                                  tr("Could not save the automatic cloud backup setting. Check storage before restarting."));
    if (autoSync())
        scheduleSync(20000);
    else {
        m_retryReviewedUpload = false;
        m_uploadReview = {};
        if (!m_conflictUploadStarted)
            m_resolvingConflict = false;
    }
    emit changed();
}

void CloudBackup::scheduleSync(int delay)
{
    m_schedule.schedule(delay);
}

void CloudBackup::syncNow()
{
    if (m_state != SignedIn || !autoSync() || !m_backup)
        return;
    if (busy() || m_syncing) {
        scheduleSync();
        return;
    }
    m_schedule.stopSyncTimer();
    m_syncPreferences.startSync();
    m_syncing = true;
    m_settings.setValue(syncKey() + "/lastAttempt", QDateTime::currentMSecsSinceEpoch());
    listFiles(SyncList);
}

void CloudBackup::retryPendingUpload()
{
    if (busy() || m_syncing || m_state != SignedIn || !autoSync() || !m_backup)
        return;
    m_retryReviewedUpload = !m_uploadReview.key.isEmpty();
    syncNow(); // Refresh remote metadata before allowing the retry.
}

void CloudBackup::resolveConflictWithLocal()
{
    if (busy() || m_syncing || !autoSync() || m_state != SignedIn || !m_backup
        || !syncCategoryEnabled(m_conflict.value("type").toString())
        || m_conflict.value("remoteRow").toMap().isEmpty()
        || m_conflict.value("remoteRow").toMap().value("deleted").toBool())
        return;
    m_resolvingConflict = true;
    m_conflictUploadStarted = false;
    syncNow();
}

void CloudBackup::resolveConflictWithCloud()
{
    const auto row = m_conflict.value("remoteRow").toMap();
    if (busy() || m_syncing || !m_backup || m_state != SignedIn || row.isEmpty()
        || row.value("deleted").toBool()
        || (row.value("type").toString() != u"FAVOURITES" && row.value("type").toString() != u"SEARCH_HISTORY"
            && row.value("type").toString() != u"NAVIGATION_HISTORY"))
        return;
    m_resolvingCloud = true;
    listFiles(ConflictCloudList);
}

void CloudBackup::stopSync(const QString &message)
{
    m_syncing = false;
    m_resolvingConflict = false;
    m_conflictUploadStarted = false;
    m_retryReviewedUpload = false;
    m_syncItems.clear();
    m_error = message;
    scheduleSync(60 * 60 * 1000);
    emit changed();
}

void CloudBackup::nextSyncItem()
{
    if (!m_syncing || !autoSync() || m_state != SignedIn || !m_backup) {
        m_syncing = false;
        m_resolvingConflict = false;
        m_conflictUploadStarted = false;
        m_retryReviewedUpload = false;
        m_uploadReview = {};
        return;
    }
    while (!m_syncItems.isEmpty()) {
        const auto row = m_syncItems.takeFirst().toMap();
        const auto type = row.value("type").toString();
        if (!syncCategoryEnabled(type))
            continue;
        const auto preparation = m_syncPreferences.beginPreparation(type);
        const auto backup = m_backup;
        QPointer<CloudBackup> self(this);
        const auto item = backup->prepareCloudItem(type, row.value("key").toString());
        if (!self)
            return;
        m_syncPreferences.endPreparation(preparation);
        if (preparation.generation != m_syncPreferences.generation())
            return;
        if (!m_syncPreferences.current(preparation)
            || !m_syncing || !autoSync()
            || m_state != SignedIn || !backup || m_backup != backup || !syncCategoryEnabled(type)) {
            m_syncing = false;
            m_syncItems.clear();
            m_resolvingConflict = false;
            m_conflictUploadStarted = false;
            m_retryReviewedUpload = false;
            m_uploadReview = {};
            return;
        }
        if (item.data.isEmpty()) {
            stopSync(m_backup->error());
            return;
        }
        const auto hash = CloudSyncBaseline::contentHash(item.type, item.data, item.info);
        const auto key = CloudSyncBaseline::itemKey(syncKey(), type, item.name);
        const auto remote = m_inventory.currentVersion(type, item.name);
        const auto sidecar = m_inventory.currentVersion(type, item.name + ".info");
        const auto localKey = row.value("key").toString();
        // Favorite group names are not encoded injectively in cloud filenames.
        // Older baselines have no owner; conservatively review ambiguous names.
        const bool ambiguousFavorite = type == u"FAVOURITES"
            && (item.name.contains(u"_%_") || item.name.contains(u"_-_"));
        const bool resolving = m_resolvingConflict
            && type == m_conflict.value("type").toString()
            && item.name == m_conflict.value("name").toString();
        if (resolving && (remote != m_conflict.value("remote").toLongLong()
                          || sidecar != m_conflict.value("info").toLongLong()
                          || hash != m_conflict.value("hash").toByteArray())) {
            m_conflict.clear();
            stopSync(tr("The local or cloud version changed. Run backup again to review the current versions."));
            return;
        }
        if (!resolving && CloudSyncBaseline::remoteChanged(
                m_settings, key, remote, sidecar, ambiguousFavorite, localKey)) {
            const auto remoteRow = m_inventory.currentRow(type, item.name);
            m_conflict = {{"type", type}, {"name", item.name}, {"key", row.value("key")},
                          {"label", row.value("label")}, {"modified", item.modified},
                          {"size", item.data.size()}, {"remote", remote}, {"info", sidecar},
                          {"remoteRow", remoteRow}, {"hash", hash}};
            stopSync(tr("Cloud sync conflict for %1. Review the cloud versions before backing up.").arg(item.name));
            return;
        }
        const bool pending = CloudSyncBaseline::uploadPending(m_settings, key);
        if (pending) {
            const bool reviewed = m_retryReviewedUpload && m_uploadReview.key == key && m_uploadReview.hash == hash;
            if (!reviewed && !resolving) {
                m_uploadReview = {key, hash};
                stopSync(tr("A previous upload of %1 may have succeeded. Review the cloud file before retrying.").arg(item.name));
                return;
            }
            m_retryReviewedUpload = false;
            m_uploadReview = {};
            // Keep the journal until the replacement upload is confirmed.
            // A crash between review and send must remain uncertain.
        }
        if (sidecar && item.info.isEmpty()) {
            stopSync(tr("Cloud appearance settings for %1 need manual review.").arg(item.name));
            return;
        }
        if (CloudSyncBaseline::shouldSkipUpload(m_settings, key, hash, pending, resolving))
            continue;
        const auto gzip = CloudGpx::encodeGzip(item.data);
        const auto info = CloudGpx::encodeGzip(item.info);
        if (gzip.isEmpty() || (!item.info.isEmpty() && info.isEmpty())) {
            stopSync(tr("Could not compress the backup."));
            return;
        }
        m_syncHash = hash;
        m_syncName = item.name;
        m_syncType = type;
        m_syncLocalKey = row.value("key").toString();
        m_syncUploadedVersion = 0;
        m_syncUploadedInfoVersion = 0;
        if (!CloudSyncBaseline::beginUpload(m_settings, key)) {
            stopSync(tr("Could not save the pending cloud upload."));
            return;
        }
        m_uploading = {item.type, item.name, item.modified, info};
        m_syncPreferences.beginUpload();
        m_conflictUploadStarted = resolving;
        sendUpload(UploadFile, item.name, gzip);
        return;
    }
    m_settings.setValue(syncKey() + "/lastSuccess", QDateTime::currentMSecsSinceEpoch());
    m_settings.sync();
    if (m_settings.status() != QSettings::NoError) {
        stopSync(tr("Could not save cloud sync state."));
        return;
    }
    m_syncing = false;
    m_resolvingConflict = false;
    m_conflictUploadStarted = false;
    m_retryReviewedUpload = false;
    m_uploadReview = {};
    m_result = tr("Cloud backup is up to date.");
    scheduleSync(60 * 60 * 1000);
    emit changed();
}
