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
    , m_syncPreferences(settings, m_email, m_schedule)
    , m_endpoint(std::move(endpoint))
    , m_nativeDevice(settings.value(QStringLiteral("cloud/deviceId")).toString())
    , m_restore(this, settings, m_backup, m_error, m_result, [this] { return syncKey(); })
{
    if (m_nativeDevice.isEmpty()) {
        m_nativeDevice = QUuid::createUuid().toString(QUuid::WithoutBraces);
        settings.setValue(QStringLiteral("cloud/deviceId"), m_nativeDevice);
    }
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
    m_syncPreferences.accountChanged();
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
    m_syncPreferences.signOut();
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
    m_syncPreferences.clearError();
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
    m_syncPreferences.replaceBackup();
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
    const auto syncGeneration = m_syncPreferences.generation();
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
        || m_syncPreferences.generation() != syncGeneration || m_email != accountEmail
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
        if (operation == ConflictCloudDownload)
            return completeConflictDownload(downloaded, response);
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

void CloudBackup::completeConflictDownload(bool downloaded, const QByteArray &response)
{
    m_resolvingCloud = false;
    const auto generation = m_syncPreferences.generation();
    const auto consent = m_syncPreferences.consent();
    const auto requestGeneration = m_request.generation();
    const auto conflict = m_conflict;
    const auto backup = m_backup;
    QPointer<CloudBackup> self(this);
    const auto current = [self, backup, generation, consent, requestGeneration, conflict] {
        return self && generation == self->m_syncPreferences.generation() && consent == self->m_syncPreferences.consent()
            && requestGeneration == self->m_request.generation() && self->m_backup == backup
            && self->m_state == SignedIn && self->m_conflict == conflict;
    };
    const auto local = backup ? backup->prepareCloudItem(conflict.value("type").toString(), conflict.value("key").toString()) : PlaceBackup::CloudItem{};
    if (!backup || !current())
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
    if (!m_syncPreferences.pauseForCloudRestore()) {
        m_error = tr("Could not save the automatic backup pause. The local item was not changed; the conflict remains.");
    } else {
        const bool navigation = local.type == u"NAVIGATION_HISTORY";
        const bool history = local.type == u"SEARCH_HISTORY" || navigation;
        const bool restored = history ? backup->importCloudHistory(data, navigation)
            : backup->replaceCloudFavorites(data, conflict.value("key").toString(),
                [backup, current] { return backup && current(); });
        if (!current())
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
}

void CloudBackup::completeConflictList(int status, bool hasError, const QJsonObject &body)
{
    const auto generation = m_syncPreferences.generation();
    const auto consent = m_syncPreferences.consent();
    const auto requestGeneration = m_request.generation();
    const auto conflict = m_conflict;
    const auto backup = m_backup;
    QPointer<CloudBackup> self(this);
    const auto local = backup ? backup->prepareCloudItem(conflict.value("type").toString(), conflict.value("key").toString()) : PlaceBackup::CloudItem{};
    if (!self)
        return;
    if (generation != m_syncPreferences.generation() || consent != m_syncPreferences.consent() || requestGeneration != m_request.generation()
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
}

void CloudBackup::completeSyncList(Operation operation, int status, bool hasError, const QJsonObject &body)
{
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
        const auto type = m_syncType;
        const auto backup = m_backup;
        const auto preparation = m_syncPreferences.beginPreparation(type);
        QPointer<CloudBackup> self(this);
        const auto local = backup ? backup->prepareCloudItem(type, m_syncLocalKey) : PlaceBackup::CloudItem{};
        if (!self)
            return;
        m_syncPreferences.endPreparation(preparation);
        // Preparing the local item emits synchronously. An observer can
        // end or replace this transaction before its baseline is saved.
        if (preparation.generation != m_syncPreferences.generation())
            return;
        if (!m_syncPreferences.current(preparation)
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
}

void CloudBackup::completeRefresh(Operation operation, int status, bool hasError, const QJsonObject &body)
{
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
}

void CloudBackup::completeTrashInfo(int status, bool hasError, int code, const QJsonObject &body)
{
    m_trashInfoName.clear();
    if (status >= 200 && status < 300 && !hasError
        && body.value(QStringLiteral("status")).toString() == u"ok") {
        m_result = tr("Moved the cloud file and its appearance settings to trash.");
    } else {
        setServiceError(code, status, body.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString());
        m_error = tr("The cloud file was moved to trash, but its appearance settings were not. %1").arg(m_error);
    }
    listFiles(ListAfterDeletion);
}

void CloudBackup::completeDeletion(Operation operation)
{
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
}

void CloudBackup::complete(Operation operation, int status, const QJsonObject &body)
{
    const auto errorValue = body.value(QStringLiteral("error"));
    const auto error = errorValue.toObject();
    const bool hasError = !errorValue.isUndefined() && !errorValue.isNull();
    const auto code = stringField(error.value(QStringLiteral("errorCode"))).toInt();
    if (operation == ConflictCloudList)
        return completeConflictList(status, hasError, body);
    if (operation == SyncList || operation == SyncAfterUpload)
        return completeSyncList(operation, status, hasError, body);
    if (operation == UploadFile || operation == UploadInfo) {
        completeUpload(operation, code, status, body);
        return;
    }
    if (operation == ListAfterChange || operation == ListAfterDeletion)
        return completeRefresh(operation, status, hasError, body);
    if (operation == TrashInfo)
        return completeTrashInfo(status, hasError, code, body);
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
                m_syncPreferences.accountChanged();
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
                completeDeletion(operation);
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
    if (m_syncing && (m_syncPreferences.autoSyncRevoked() || !autoSync())) {
        stopSync(tr("Automatic backup was stopped. Review the cloud item before retrying."));
        return;
    }
    if (m_syncing && (m_syncPreferences.categoryRevoked() || !syncCategoryEnabled(m_syncType))) {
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
    m_syncPreferences.accountChanged();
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
