#include "CloudBackup.h"

#include "CloudGpx.h"
#include "cloud/CloudInventory.h"
#include "PlaceBackup.h"
#include "CloudSyncBaseline.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDataStream>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMap>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSettings>
#include <QSysInfo>
#include <QUrlQuery>
#include <QUuid>

#include <algorithm>
#include <limits>
#include <tuple>
#include <utility>

namespace {
constexpr qsizetype inventoryLimit = 8 * 1024 * 1024;
constexpr qsizetype accountLimit = 64 * 1024;

bool isSubmittedEmail(const QString &email)
{
    static const QRegularExpression address(QStringLiteral(R"(^[^\s@]+@[^\s@]+\.[^\s@]+$)"));
    return email.size() <= 254 && address.match(email).hasMatch();
}

using CloudJsonFields::integerField;
using CloudJsonFields::stringField;
}

CloudBackup::CloudBackup(QSettings &settings, QUrl endpoint)
    : m_settings(settings)
    , m_schedule(settings, [this] { return m_state == SignedIn && autoSync(); },
                 [this] { return syncKey(); }, [this] { syncNow(); })
    , m_endpoint(std::move(endpoint))
    , m_nativeDevice(settings.value(QStringLiteral("cloud/deviceId")).toString())
    , m_restore(this, settings, m_backup, m_error, m_result, [this] { return syncKey(); })
{
    if (m_nativeDevice.isEmpty()) {
        m_nativeDevice = QUuid::createUuid().toString(QUuid::WithoutBraces);
        settings.setValue(QStringLiteral("cloud/deviceId"), m_nativeDevice);
    }
}

QString CloudBackup::syncKey() const
{
    return QStringLiteral("cloud/sync/") + QString::fromLatin1(
        QCryptographicHash::hash(m_email.toCaseFolded().toUtf8(), QCryptographicHash::Sha256).toHex());
}

bool CloudBackup::autoSync() const { return m_settings.value(syncKey() + "/enabled", false).toBool(); }
qint64 CloudBackup::lastSyncTime() const { return m_settings.value(syncKey() + "/lastSuccess", 0).toLongLong(); }
qint64 CloudBackup::lastManualRestoreTime() const { return m_settings.value(syncKey() + "/lastManualRestore", 0).toLongLong(); }
qint64 CloudBackup::lastManualUploadTime() const { return m_settings.value(syncKey() + "/lastManualUpload", 0).toLongLong(); }

bool CloudBackup::syncCategoryEnabled(const QString &type) const
{
    if (type != u"GPX" && type != u"FAVOURITES" && type != u"SEARCH_HISTORY" && type != u"NAVIGATION_HISTORY")
        return false;
    return m_settings.value(syncKey() + "/categories/" + type, false).toBool();
}

void CloudBackup::setSyncCategoryEnabled(const QString &type, bool enabled)
{
    if (m_state != SignedIn)
        return;
    if (type != u"GPX" && type != u"FAVOURITES" && type != u"SEARCH_HISTORY" && type != u"NAVIGATION_HISTORY")
        return;
    saveSyncPreference(syncKey() + "/categories/" + type, enabled,
                       tr("Could not save the cloud backup category setting. Check storage before restarting."));
    if (!enabled) {
        if (type == m_preparingCategory)
            ++m_categoryConsentGeneration;
        if (m_syncing && !m_uploading.name.isEmpty() && type == m_uploading.type)
            m_uploadCategoryRevoked = true;
        m_retryReviewedUpload = false;
        m_uploadReview = {};
        // A request already sent must still be reconciled, not reclassified.
        if (!m_conflictUploadStarted)
            m_resolvingConflict = false;
    }
    scheduleSync();
    emit changed();
}

void CloudBackup::setAutoSync(bool enabled)
{
    if (m_state != SignedIn)
        return;
    saveSyncPreference(syncKey() + "/enabled", enabled,
                       tr("Could not save the automatic cloud backup setting. Check storage before restarting."));
    if (autoSync())
        scheduleSync(20000);
    else {
        ++m_consentGeneration;
        m_schedule.cancel();
        if (m_syncing && !m_uploading.name.isEmpty() && !m_conflictUploadStarted)
            m_uploadAutoSyncRevoked = true;
        m_retryReviewedUpload = false;
        m_uploadReview = {};
        if (!m_conflictUploadStarted)
            m_resolvingConflict = false;
    }
    emit changed();
}

void CloudBackup::saveSyncPreference(const QString &key, bool enabled, const QString &errorMessage)
{
    // QSettings retains its first error. Use a fresh handle to the same file
    // so a user can retry after fixing the storage problem.
    QSettings settings(m_settings.fileName(), m_settings.format());
    const auto previous = settings.value(key);
    settings.setValue(key, enabled);
    settings.sync();
    if (settings.status() == QSettings::NoError) {
        m_preferenceError.clear();
        return;
    }

    // A failed opt-in must not take effect. A failed opt-out still takes
    // effect in this process, even though it may not survive a restart.
    if (enabled) {
        if (previous.isValid())
            settings.setValue(key, previous);
        else
            settings.remove(key);
    }
    m_preferenceError = errorMessage;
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
    ++m_syncGeneration;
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
        const auto generation = m_syncGeneration;
        const auto consent = m_consentGeneration;
        const auto categoryConsent = m_categoryConsentGeneration;
        const auto previousCategory = m_preparingCategory;
        m_preparingCategory = type;
        const auto backup = m_backup;
        QPointer<CloudBackup> self(this);
        const auto item = backup->prepareCloudItem(type, row.value("key").toString());
        if (!self)
            return;
        m_preparingCategory = previousCategory;
        if (generation != m_syncGeneration)
            return;
        if (consent != m_consentGeneration || categoryConsent != m_categoryConsentGeneration
            || !m_syncing || !autoSync()
            || m_state != SignedIn || m_backup != backup || !syncCategoryEnabled(type)) {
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
        if (!pending && !resolving && m_settings.value(key + "/hash").toByteArray() == hash)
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
        m_settings.setValue(key + "/pending", true);
        m_settings.sync();
        if (m_settings.status() != QSettings::NoError) {
            stopSync(tr("Could not save the pending cloud upload."));
            return;
        }
        m_uploading = {item.type, item.name, item.modified, info};
        m_uploadCategoryRevoked = false;
        m_uploadAutoSyncRevoked = false;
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

bool CloudBackup::canSubmitEmail(const QString &email) const
{
    return isSubmittedEmail(email.trimmed());
}

void CloudBackup::begin(const QString &email, bool signIn)
{
    if (busy() || m_state == SignedIn)
        return;
    const auto candidate = email.trimmed();
    if (!isSubmittedEmail(candidate)) {
        m_error = tr("Enter a valid email address.");
        emit changed();
        return;
    }
    m_email = candidate;
    m_signIn = signIn;
    m_state = SignedOut;
    registerDevice({}, Probe);
}

void CloudBackup::verify(const QString &code)
{
    if (busy() || m_state != CodeRequired)
        return;
    const auto candidate = code.trimmed();
    if (candidate.isEmpty() || candidate.size() > 128) {
        m_error = tr("Enter the code from your email.");
        emit changed();
        return;
    }
    registerDevice(candidate, VerifyCode);
}

void CloudBackup::resend()
{
    if (!busy() && m_state == CodeRequired)
        requestCode(true);
}

QString CloudBackup::codeSentKey() const
{
    return QStringLiteral("cloud/codeSent/") + QString::fromLatin1(
        QCryptographicHash::hash(m_email.toCaseFolded().toUtf8(), QCryptographicHash::Sha256).toHex());
}

bool CloudBackup::codeResendDue() const
{
    if (m_state != CodeRequired)
        return false;
    const qint64 sent = m_settings.value(codeSentKey(), 0).toLongLong();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    return sent > 0 && sent <= now && now - sent >= 10 * 60 * 1000;
}

void CloudBackup::refresh()
{
    if (busy() || m_state != SignedIn)
        return;
    listFiles(ListFiles);
}

void CloudBackup::listFiles(Operation operation)
{
    send(operation, QStringLiteral("list-files"), {{"deviceid", m_device}, {"accessToken", m_token},
                                                   {"allVersions", QStringLiteral("true")}});
}

void CloudBackup::signOut()
{
    ++m_syncGeneration;
    m_schedule.cancel();
    m_syncing = false;
    m_syncItems.clear();
    m_conflict.clear();
    m_resolvingConflict = false;
    m_conflictUploadStarted = false;
    m_resolvingCloud = false;
    m_retryReviewedUpload = false;
    m_uploadReview = {};
    m_request.cancel();
    m_device.clear();
    m_token.clear();
    m_email.clear();
    m_error.clear();
    m_preferenceError.clear();
    m_result.clear();
    m_inventory.clear();
    m_restore.clear();
    m_uploading = {};
    m_trashInfoName.clear();
    m_state = SignedOut;
    emit changed();
}

void CloudBackup::setLocalBackup(PlaceBackup &backup)
{
    if (m_backup == &backup)
        return;
    ++m_consentGeneration;
    if (m_backup)
        disconnect(m_backup, nullptr, this, nullptr);
    m_backup = &backup;
    connect(m_backup, &PlaceBackup::cloudItemsChanged, this, &CloudBackup::localItemsChanged);
    connect(m_backup, &PlaceBackup::cloudItemsChanged, this, [this] { scheduleSync(); });
    scheduleSync();
    emit localItemsChanged();
}

QVariantList CloudBackup::localItems() const
{
    return m_backup ? m_backup->cloudItems() : QVariantList{};
}

void CloudBackup::upload(const QString &type, const QString &key)
{
    if (busy() || m_syncing || m_manualUploadPreparing || m_state != SignedIn || !m_backup)
        return;
    m_result.clear();
    const auto backup = m_backup;
    const auto syncGeneration = m_syncGeneration;
    const auto accountEmail = m_email;
    const auto accountDevice = m_device;
    const auto accountToken = m_token;
    m_manualUploadPreparing = true;
    QPointer<CloudBackup> self(this);
    auto item = backup->prepareCloudItem(type, key);
    if (!self)
        return;
    m_manualUploadPreparing = false;
    const bool interrupted = m_state != SignedIn || !backup || m_backup != backup || m_syncing || busy()
        || m_syncGeneration != syncGeneration || m_email != accountEmail
        || m_device != accountDevice || m_token != accountToken;
    if (interrupted)
        return;
    if (item.data.isEmpty()) {
        m_error = backup->error();
        emit changed();
        return;
    }
    auto gzip = CloudGpx::encodeGzip(item.data);
    auto info = CloudGpx::encodeGzip(item.info);
    if (gzip.isEmpty() || (!item.info.isEmpty() && info.isEmpty())) {
        m_error = tr("Could not compress the backup.");
        emit changed();
        return;
    }
    m_uploading = {std::move(item.type), std::move(item.name), item.modified, std::move(info)};
    sendUpload(UploadFile, m_uploading.name, gzip);
}

void CloudBackup::sendUpload(Operation operation, const QString &name, const QByteArray &gzip)
{
    send(operation, QStringLiteral("upload-file"),
         {{"deviceid", m_device}, {"accessToken", m_token}, {"type", m_uploading.type}, {"name", name},
          {"clienttime", QString::number(m_uploading.modified)}, {"autoSync", m_syncing ? QStringLiteral("true") : QStringLiteral("false")}},
         gzip);
}

bool CloudBackup::canRestore(const QVariantMap &version) const
{
    const auto type = version.value(QStringLiteral("type")).toString();
    const auto name = version.value(QStringLiteral("name")).toString();
    return m_backup && m_state == SignedIn
        && (((type == u"GPX" || type == u"FAVOURITES") && CloudGpx::validPath(name))
            || (type == u"SEARCH_HISTORY" && name == u"search_history.json" && m_backup->supportsSearchHistory())
            || (type == u"NAVIGATION_HISTORY" && name == u"navigation_history.json" && m_backup->supportsNavigationHistory()))
        && !version.value(QStringLiteral("deleted")).toBool();
}

void CloudBackup::restore(const QVariantMap &version)
{
    if (busy() || m_state != SignedIn)
        return;
    const auto row = m_inventory.knownVersion(version);
    if (!canRestore(row))
        return;
    m_restore.begin(row);
    sendDownload(DownloadFile, row.value(QStringLiteral("name")).toString(),
                 row.value(QStringLiteral("type")).toString(), row.value(QStringLiteral("updated")).toLongLong());
}

void CloudBackup::deleteVersion(const QVariantMap &version)
{
    if (busy() || m_state != SignedIn)
        return;
    const auto row = m_inventory.knownVersion(version);
    if (row.isEmpty() || row.value(QStringLiteral("deleted")).toBool())
        return;
    send(DeleteVersion, QStringLiteral("delete-file-version"),
         {{"deviceid", m_device}, {"accessToken", m_token},
          {"name", row.value(QStringLiteral("name")).toString()},
          {"type", row.value(QStringLiteral("type")).toString()},
          {"updatetime", QString::number(row.value(QStringLiteral("updated")).toLongLong())}});
}

bool CloudBackup::canRestoreFromTrash(const QVariantMap &version) const
{
    const auto row = m_inventory.knownVersion(version);
    if (m_state != SignedIn || row.isEmpty() || !row.value(QStringLiteral("deleted")).toBool()
        || !row.value(QStringLiteral("current")).toBool() || row.value(QStringLiteral("metadata")).toBool())
        return false;
    return m_inventory.hasEarlierLiveVersion(row);
}

void CloudBackup::restoreFromTrash(const QVariantMap &version)
{
    if (busy() || !canRestoreFromTrash(version))
        return;
    const auto row = m_inventory.knownVersion(version);
    send(RestoreTrash, QStringLiteral("delete-file-version"),
         {{"deviceid", m_device}, {"accessToken", m_token},
          {"name", row.value(QStringLiteral("name")).toString()},
          {"type", row.value(QStringLiteral("type")).toString()},
          {"updatetime", QString::number(row.value(QStringLiteral("updated")).toLongLong())}});
}

bool CloudBackup::canMoveToTrash(const QVariantMap &version) const
{
    const auto row = m_inventory.knownVersion(version);
    if (m_state != SignedIn || row.isEmpty() || row.value(QStringLiteral("deleted")).toBool()
        || row.value(QStringLiteral("metadata")).toBool())
        return false;
    return m_inventory.isLatestLiveVersion(row);
}

QString CloudBackup::trashDeletionAge(qint64 deletedAt, qint64 now)
{
    if (deletedAt <= 0)
        return {};

    constexpr auto secondsPerHour = 3600;
    constexpr auto secondsPerDay = 24 * secondsPerHour;
    const auto seconds = now > deletedAt ? (now - deletedAt) / 1000 : 0;
    const auto date = QDateTime::fromMSecsSinceEpoch(deletedAt);
    const QLocale locale;
    if (seconds > 2 * secondsPerDay)
        return locale.toString(date, QStringLiteral("MMM d, HH:mm"));
    if (seconds > secondsPerDay)
        return tr("Yesterday, %1").arg(locale.toString(date.time(), QStringLiteral("HH:mm")));

    const auto hours = seconds / secondsPerHour;
    const auto minutes = (seconds / 60) % 60;
    if (hours > 0 && minutes > 0)
        return tr("%1 hr %2 min ago").arg(locale.toString(hours), locale.toString(minutes));
    if (hours > 0)
        return tr("%1 hr ago").arg(locale.toString(hours));
    if (minutes > 0)
        return tr("%1 min ago").arg(locale.toString(minutes));
    return tr("<%1 min ago").arg(locale.toString(1));
}

QString CloudBackup::trashDeletionDescription(qint64 deletedAt, qint64 now) const
{
    const auto age = trashDeletionAge(deletedAt, now);
    return age.isEmpty() ? QString() : tr("Deleted: %1").arg(age);
}

void CloudBackup::moveToTrash(const QVariantMap &version)
{
    if (busy() || !canMoveToTrash(version))
        return;
    const auto row = m_inventory.knownVersion(version);
    m_trashInfoName = m_inventory.latestAppearanceVersion(row) > 0
        ? row.value(QStringLiteral("name")).toString() + QStringLiteral(".info") : QString();
    send(TrashFile, QStringLiteral("delete-file"),
         {{"deviceid", m_device}, {"accessToken", m_token},
          {"name", row.value(QStringLiteral("name")).toString()},
          {"type", row.value(QStringLiteral("type")).toString()}});
}

void CloudBackup::sendDownload(Operation operation, const QString &name, const QString &type, qint64 updated)
{
    send(operation, QStringLiteral("download-file"),
         {{"deviceid", m_device}, {"accessToken", m_token}, {"name", name}, {"type", type},
          {"updatetime", QString::number(updated)}, {"autoSync", QStringLiteral("false")}});
}

void CloudBackup::registerDevice(const QString &code, Operation operation)
{
    send(operation, QStringLiteral("device-register"),
         {{"email", m_email}, {"deviceid", m_nativeDevice}, {"token", code},
          {"brand", QStringLiteral("Linux")}, {"model", QSysInfo::productType()},
          {"lang", QLocale().name().section(u'_', 0, 0)}});
}

void CloudBackup::requestCode(bool login)
{
    send(RequestCode, QStringLiteral("user-register"), {{"email", m_email}, {"deviceid", m_nativeDevice},
         {"login", login ? QStringLiteral("true") : QStringLiteral("false")},
         {"lang", QLocale().name().section(u'_', 0, 0)}});
}

void CloudBackup::send(Operation operation, const QString &path, const Form &fields, const QByteArray &gzip)
{
    QByteArray encoded;
    for (const auto &[name, value] : fields) {
        if (!encoded.isEmpty())
            encoded += '&';
        encoded += QUrl::toPercentEncoding(name) + '=' + QUrl::toPercentEncoding(value);
    }
    auto url = m_endpoint.resolved(QUrl(path));
    const bool download = operation == DownloadFile || operation == DownloadInfo || operation == ConflictCloudDownload;
    const bool afterChange = operation == ListAfterChange || operation == ListAfterDeletion;
    const bool get = download || operation == ListFiles || afterChange || operation == SyncList || operation == SyncAfterUpload || operation == ConflictCloudList;
    if (get || !gzip.isEmpty())
        url.setQuery(QString::fromLatin1(encoded), QUrl::StrictMode);
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("OsmAnd"));
    if (download)
        request.setRawHeader("Accept-Encoding", "deflate, gzip");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(30000);
    const auto limit = (operation == DownloadFile || operation == ConflictCloudDownload) ? CloudGpx::downloadLimit
        : operation == DownloadInfo ? CloudGpx::appearanceLimit : get ? inventoryLimit : accountLimit;
    const auto completion = [this, operation, limit](CloudHttpRequest::Result result) {
        const auto status = result.status;
        const auto networkError = result.error;
        const bool ok = networkError == QNetworkReply::NoError;
        const bool deletion = operation == DeleteVersion || operation == RestoreTrash
            || operation == TrashFile || operation == TrashInfo;
        // Qt maps HTTP 400 to ProtocolInvalidOperationError. A connection
        // error after receiving headers does not establish a rejection.
        const bool httpError = networkError == QNetworkReply::ProtocolInvalidOperationError
            || (networkError >= QNetworkReply::ContentAccessDenied
                && networkError <= QNetworkReply::UnknownContentError)
            || networkError >= QNetworkReply::InternalServerError;
        auto response = std::move(result.body);
        const bool downloaded = status == 200 && ok && response.size() <= limit;
        if (operation == ConflictCloudDownload) {
            m_resolvingCloud = false;
            const auto generation = m_syncGeneration;
            const auto consent = m_consentGeneration;
            const auto requestGeneration = m_request.generation();
            const auto conflict = m_conflict;
            const auto backup = m_backup;
            QPointer<CloudBackup> self(this);
            const auto local = backup ? backup->prepareCloudItem(conflict.value("type").toString(), conflict.value("key").toString()) : PlaceBackup::CloudItem{};
            if (!self)
                return;
            if (generation != m_syncGeneration || consent != m_consentGeneration || requestGeneration != m_request.generation()
                || !backup || m_backup != backup || m_state != SignedIn || m_conflict != conflict)
                return;
            if (!downloaded || local.data.isEmpty()
                || CloudSyncBaseline::contentHash(local.type, local.data, local.info)
                    != m_conflict.value("hash").toByteArray()) {
                m_error = tr("Could not safely download the cloud version; the conflict remains.");
                emit changed();
                return;
            }
            const auto data = CloudGpx::decodeGzip(response, CloudGpx::downloadLimit);
            if (data.isEmpty()) {
                m_error = tr("The cloud download is invalid.");
                emit changed();
                return;
            }
            m_schedule.stopSyncTimer();
            m_retryReviewedUpload = false;
            m_uploadReview = {};
            m_resolvingConflict = false;
            m_settings.setValue(syncKey() + "/enabled", false);
            m_settings.sync();
            if (m_settings.status() != QSettings::NoError) {
                m_error = tr("Could not save the automatic backup pause. The local item was not changed; the conflict remains.");
            } else {
                const bool navigation = local.type == u"NAVIGATION_HISTORY";
                const bool history = local.type == u"SEARCH_HISTORY" || navigation;
                const bool restored = history ? backup->importCloudHistory(data, navigation)
                                              : backup->replaceCloudFavorites(data, conflict.value("key").toString());
                if (!self)
                    return;
                if (generation != m_syncGeneration || consent != m_consentGeneration
                    || requestGeneration != m_request.generation() || m_backup != backup
                    || m_state != SignedIn || m_conflict != conflict)
                    return;
                if (!backup) {
                    emit changed();
                    return;
                }
                if (!restored)
                    m_error = backup->error();
                else {
                    m_conflict.clear();
                    m_result = history
                        ? (navigation ? tr("Merged cloud navigation history. Automatic backup is paused for review; the merged history has not been uploaded.")
                                      : tr("Merged cloud search history. Automatic backup is paused for review; the merged history has not been uploaded."))
                        : tr("Restored the cloud favorites and kept a local copy. Automatic backup is paused for review.");
                }
            }
            emit changed();
            return;
        }
        if (operation == DownloadInfo) {
            if (m_restore.complete(m_restore.takeDownload(), downloaded ? response : QByteArray{}, true))
                emit changed();
            return;
        }
        if (operation == DownloadFile && downloaded) {
            const auto infoVersion = m_inventory.latestAppearanceVersion(m_restore.row());
            if (infoVersion > 0) {
                m_restore.saveDownload(std::move(response));
                sendDownload(DownloadInfo, m_restore.row().value(QStringLiteral("name")).toString() + QStringLiteral(".info"),
                             QStringLiteral("GPX"), infoVersion);
                return;
            }
            if (m_restore.complete(response))
                emit changed();
            return;
        }
        m_restore.clearRow();
        const auto body = response.size() <= limit && (ok || (status >= 400 && (!deletion || httpError)))
            ? QJsonDocument::fromJson(response).object() : QJsonObject{};
        // A successful HTTP header does not establish that the reply finished.
        const auto completedStatus = !ok && status >= 200 && status < 300 ? 0 : status;
        complete(operation, completedStatus, body);
    };
    if (get) {
        m_request.get(request, limit, completion);
    } else if (gzip.isEmpty()) {
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded;charset=UTF-8"));
        m_request.post(request, encoded, limit, completion);
    } else {
        const auto name = QUrlQuery(url).queryItemValue(QStringLiteral("name"), QUrl::FullyDecoded);
        m_request.upload(request, name, gzip, limit, completion);
    }
    if (!afterChange) {
        m_error.clear();
        m_result.clear();
    }
    emit changed();
}

void CloudBackup::complete(Operation operation, int status, const QJsonObject &body)
{
    const auto errorValue = body.value(QStringLiteral("error"));
    const auto error = errorValue.toObject();
    const bool hasError = !errorValue.isUndefined() && !errorValue.isNull();
    const auto code = stringField(error.value(QStringLiteral("errorCode"))).toInt();
    if (operation == ConflictCloudList) {
        const auto generation = m_syncGeneration;
        const auto consent = m_consentGeneration;
        const auto requestGeneration = m_request.generation();
        const auto conflict = m_conflict;
        const auto backup = m_backup;
        QPointer<CloudBackup> self(this);
        const auto local = backup ? backup->prepareCloudItem(conflict.value("type").toString(), conflict.value("key").toString()) : PlaceBackup::CloudItem{};
        if (!self)
            return;
        if (generation != m_syncGeneration || consent != m_consentGeneration || requestGeneration != m_request.generation()
            || !backup || m_backup != backup || m_state != SignedIn || m_conflict != conflict)
            return;
        if (status != 200 || hasError || !readFiles(body) || local.data.isEmpty()
             || CloudSyncBaseline::contentHash(local.type, local.data, local.info)
                    != m_conflict.value("hash").toByteArray()
            || m_inventory.currentVersion(local.type, local.name) != m_conflict.value("remote").toLongLong()
            || m_inventory.currentVersion(local.type, local.name + ".info") != m_conflict.value("info").toLongLong()
            || m_inventory.knownVersion(m_conflict.value("remoteRow").toMap()).value("deleted").toBool()
            || !m_inventory.knownVersion(m_conflict.value("remoteRow").toMap()).value("current").toBool()) {
            m_resolvingCloud = false;
            m_error = tr("The local or cloud version changed or could not be checked. The conflict remains.");
            emit changed();
            return;
        }
        sendDownload(ConflictCloudDownload, local.name, local.type, m_conflict.value("remote").toLongLong());
        return;
    }
    if (operation == SyncList || operation == SyncAfterUpload) {
        if (status != 200 || hasError || !readFiles(body)) {
            stopSync(tr("Could not refresh the cloud file list; sync will retry."));
            return;
        }
        if (operation == SyncAfterUpload) {
            const auto version = m_inventory.currentVersion(m_syncType, m_syncName);
            if (!version || version != m_syncUploadedVersion
                || (m_syncUploadedInfoVersion && m_inventory.currentVersion(m_syncType, m_syncName + ".info") != m_syncUploadedInfoVersion)) {
                stopSync(tr("The uploaded item changed or is missing from the cloud list; sync needs review."));
                return;
            }
            const auto key = CloudSyncBaseline::itemKey(syncKey(), m_syncType, m_syncName);
            const auto generation = m_syncGeneration;
            const auto consent = m_consentGeneration;
            const auto categoryConsent = m_categoryConsentGeneration;
            const auto type = m_syncType;
            const auto backup = m_backup;
            const auto previousCategory = m_preparingCategory;
            m_preparingCategory = type;
            QPointer<CloudBackup> self(this);
            const auto local = backup ? backup->prepareCloudItem(type, m_syncLocalKey) : PlaceBackup::CloudItem{};
            if (!self)
                return;
            m_preparingCategory = previousCategory;
            // Preparing the local item emits synchronously. An observer can
            // end or replace this transaction before its baseline is saved.
            if (generation != m_syncGeneration)
                return;
            if (consent != m_consentGeneration || categoryConsent != m_categoryConsentGeneration
                || !m_syncing || !autoSync() || m_state != SignedIn || !backup
                || m_backup != backup || !syncCategoryEnabled(type)) {
                stopSync(tr("The local item changed during upload. Review the cloud version."));
                return;
            }
            if (local.data.isEmpty()
                || CloudSyncBaseline::contentHash(local.type, local.data, local.info) != m_syncHash) {
                stopSync(tr("The local item changed during upload. Review the cloud version."));
                return;
            }
            if (!CloudSyncBaseline::saveConfirmed(
                    m_settings, key, m_syncHash, version,
                    m_inventory.currentVersion(m_syncType, m_syncName + ".info"),
                    m_syncType == u"FAVOURITES", m_syncLocalKey)) {
                stopSync(tr("Could not save cloud sync state."));
                return;
            }
            if (m_resolvingConflict) {
                m_conflict.clear();
                m_resolvingConflict = false;
                m_conflictUploadStarted = false;
            }
        } else {
            if (m_resolvingConflict)
                m_syncItems = {QVariantMap{{"type", m_conflict.value("type")}, {"key", m_conflict.value("key")}}};
            else
                m_syncItems = localItems();
        }
        nextSyncItem();
        return;
    }
    if (operation == UploadFile || operation == UploadInfo) {
        completeUpload(operation, code, status, body);
        return;
    }
    if (operation == ListAfterChange || operation == ListAfterDeletion) {
        if (status != 200 || hasError || !readFiles(body)) {
            if (operation == ListAfterDeletion) {
                m_inventory.clear();
                m_result.clear();
            }
            if (!m_error.isEmpty())
                m_error += u' ';
            m_error += tr("Could not refresh the cloud file list.");
        }
        emit changed();
        return;
    }
    if (operation == TrashInfo) {
        m_trashInfoName.clear();
        if (status >= 200 && status < 300 && !hasError
            && body.value(QStringLiteral("status")).toString() == u"ok") {
            m_result = tr("Moved the cloud file and its appearance settings to trash.");
        } else {
            setServiceError(code, status, error.value(QStringLiteral("message")).toString());
            m_error = tr("The cloud file was moved to trash, but its appearance settings were not. %1").arg(m_error);
        }
        listFiles(ListAfterDeletion);
        return;
    }
    if (operation == Probe && code == (m_signIn ? 104 : 103)) {
        requestCode(m_signIn);
        return;
    }

    bool success = false;
    if (status >= 200 && status < 300 && !hasError) {
        switch (operation) {
        case Probe:
        case VerifyCode:
            success = setDevice(body);
            if (success) {
                refresh();
                return;
            }
            break;
        case RequestCode:
            success = body.value(QStringLiteral("status")).toString() == u"ok";
            if (success) {
                m_settings.setValue(codeSentKey(), QDateTime::currentMSecsSinceEpoch());
                m_state = CodeRequired;
            }
            break;
        case ListFiles:
            success = readFiles(body);
            if (success)
                scheduleSync(20000);
            break;
        case DeleteVersion:
        case RestoreTrash:
        case TrashFile:
            if (body.value(QStringLiteral("status")).toString() == u"ok") {
                if (operation == TrashFile && !m_trashInfoName.isEmpty()) {
                    send(TrashInfo, QStringLiteral("delete-file"),
                         {{"deviceid", m_device}, {"accessToken", m_token},
                          {"name", m_trashInfoName}, {"type", QStringLiteral("GPX")}});
                    return;
                }
                m_result = operation == TrashFile ? tr("Moved the cloud file to trash.")
                    : operation == RestoreTrash ? tr("Restored the cloud file from trash.")
                                                : tr("Deleted the selected cloud version.");
                listFiles(ListAfterDeletion);
                return;
            }
            break;
        case DownloadFile:
        case DownloadInfo:
        case UploadFile:
        case UploadInfo:
        case TrashInfo:
        case ListAfterDeletion:
        case ListAfterChange:
        case SyncList:
        case SyncAfterUpload:
        case ConflictCloudList:
        case ConflictCloudDownload:
            break;
        }
    }
    if (!success) {
        if (operation == TrashFile)
            m_trashInfoName.clear();
        // Android's device registration treats 404 and 5xx as temporary
        // service outages even when the response has no structured error.
        const bool registrationUnavailable = (operation == Probe || operation == VerifyCode)
            && (status == 404 || (status >= 500 && status < 600));
        setServiceError(registrationUnavailable ? 6 : code, status,
                        error.value(QStringLiteral("message")).toString());
        if (operation == ListFiles)
            scheduleSync(60 * 60 * 1000);
        if ((operation == DeleteVersion || operation == RestoreTrash || operation == TrashFile)
            && (status < 400 || status >= 500 || error.isEmpty())) {
            m_inventory.clear();
            m_error = tr("The cloud operation may have succeeded. Refresh the cloud file list and review it before trying again.");
        }
    }
    emit changed();
}

void CloudBackup::completeUpload(Operation operation, int code, int status, const QJsonObject &body)
{
    const auto uploadStatus = body.value(QStringLiteral("status")).toString();
    const auto error = body.value(QStringLiteral("error"));
    if (status != 200 || uploadStatus != u"ok"
        || (!error.isUndefined() && !error.isNull())) {
        m_uploading = {};
        setServiceError(code, status, error.toObject().value(QStringLiteral("message")).toString());
        if (m_syncing) {
            stopSync(tr("Cloud sync upload failed. %1").arg(m_error));
            return;
        }
        const bool rejected = (status >= 400 && status < 500)
            || (status == 200 && (code != 0 || uploadStatus == u"failed"));
        if (operation == UploadInfo) {
            m_error = rejected
                ? tr("The GPX file was uploaded, but its appearance settings were not backed up. %1").arg(m_error)
                : tr("The GPX file was uploaded, but the appearance upload could not be confirmed. Review cloud versions before retrying. %1").arg(m_error);
            listFiles(ListAfterChange);
        } else {
            if (!rejected)
                m_error = tr("The cloud upload could not be confirmed and may have succeeded. Review cloud versions before retrying. %1").arg(m_error);
            emit changed();
        }
        return;
    }
    if (m_syncing && (m_uploadAutoSyncRevoked || !autoSync())) {
        stopSync(tr("Automatic backup was stopped. Review the cloud item before retrying."));
        return;
    }
    if (m_syncing && (m_uploadCategoryRevoked || !syncCategoryEnabled(m_syncType))) {
        stopSync(tr("Automatic backup for this category was stopped. Review the cloud item before retrying."));
        return;
    }
    bool ok = false;
    const auto version = integerField(body.value(QStringLiteral("updatetime")), ok);
    if (!ok || version <= 0) {
        if (m_syncing) {
            stopSync(tr("The cloud did not confirm the uploaded version; sync needs review."));
        } else {
            m_uploading = {};
            m_error = operation == UploadInfo
                ? tr("The GPX file was uploaded, but the appearance upload could not be confirmed. Review cloud versions before retrying.")
                : tr("The cloud upload could not be confirmed and may have succeeded. Review cloud versions before retrying.");
            listFiles(ListAfterChange);
        }
        return;
    }
    if (m_syncing) {
        if (operation == UploadFile)
            m_syncUploadedVersion = version;
        else
            m_syncUploadedInfoVersion = version;
    }
    if (operation == UploadFile && !m_uploading.info.isEmpty()) {
        sendUpload(UploadInfo, m_uploading.name + QStringLiteral(".info"), m_uploading.info);
        return;
    }
    if (m_syncing) {
        m_uploading = {};
        listFiles(SyncAfterUpload);
        return;
    }
    m_settings.setValue(syncKey() + "/lastManualUpload", QDateTime::currentMSecsSinceEpoch());
    m_settings.sync();
    m_result = tr("Backed up %1 to OsmAnd Cloud.").arg(m_uploading.name);
    if (m_settings.status() != QSettings::NoError)
        m_error = tr("The backup succeeded, but its completion time could not be saved.");
    m_uploading = {};
    listFiles(ListAfterChange);
}

bool CloudBackup::setDevice(const QJsonObject &body)
{
    const auto device = stringField(body.value(QStringLiteral("id")));
    const auto token = body.value(QStringLiteral("accesstoken")).toString();
    if (device.isEmpty() || token.isEmpty())
        return false;
    m_device = device;
    m_token = token;
    m_state = SignedIn;
    return true;
}

bool CloudBackup::readFiles(const QJsonObject &body)
{
    return m_inventory.refresh(body) == CloudInventory::Status::Valid;
}

void CloudBackup::setServiceError(int code, int status, const QString &detail)
{
    switch (code) {
    case 4: m_error = tr("This account needs an OsmAnd Cloud subscription."); break;
    case 6: m_error = tr("OsmAnd Cloud is temporarily unavailable. Please try again later."); break;
    case 101: m_error = tr("OsmAnd Cloud did not accept this email address."); break;
    case 102: m_error = tr("This account needs a valid OsmAnd Cloud subscription."); break;
    case 103: m_error = tr("This email is not registered. Create an account to continue."); break;
    case 104: m_error = tr("The code or session has expired or is invalid."); break;
    case 105: m_error = tr("OsmAnd Cloud rejected the device ID or token."); break;
    case 106: m_error = tr("This cloud file is no longer available. Refresh the file list."); break;
    case 107: m_error = tr("OsmAnd Cloud only accepts gzip-compressed uploads."); break;
    case 108: {
        static const QRegularExpression quota(QStringLiteral(
            R"(^Maximum size of OsmAnd Cloud exceeded ([0-9]{1,6}(?:\.[0-9]{1,3})? ?(?:B|KB|MB|GB|TB|KiB|MiB|GiB|TiB))\.)"));
        const auto match = quota.match(detail);
        m_error = match.hasMatch() ? tr("The OsmAnd Cloud storage limit of %1 has been reached.").arg(match.captured(1))
                                  : tr("The OsmAnd Cloud storage limit has been reached.");
        break;
    }
    case 109: {
        const auto prefix = QStringLiteral("user was already signed up as ");
        const auto index = detail.indexOf(prefix);
        const auto login = index < 0 ? QString() : detail.mid(index + prefix.size());
        // Never render arbitrary service text, markup, or control characters.
        static const QRegularExpression email(
            QStringLiteral(R"(\A[A-Za-z0-9.!#$%&'*+/=?^_`{|}~-]+@[A-Za-z0-9-]+(?:\.[A-Za-z0-9-]+)+\z)"));
        m_error = login.size() <= 254 && email.match(login).hasMatch()
            ? tr("This subscription is already linked to another account: %1.").arg(login)
            : tr("This subscription is already linked to another account.");
        break;
    }
    case 110: m_error = tr("The OsmAnd Cloud subscription has expired or is not available. Check your subscription."); break;
    case 111: m_error = tr("This email is already registered. Sign in to continue."); break;
    default:
        m_error = status == 0 || status >= 500 ? tr("Could not reach OsmAnd Cloud.")
                                             : tr("OsmAnd Cloud did not return the expected response.");
        break;
    }
}
