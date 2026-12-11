#include "CloudBackup.h"

#include "CloudGpx.h"
#include "PlaceBackup.h"

#include <QGuiApplication>
#include <QHttpMultiPart>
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
#include <QXmlStreamReader>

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

// GPX writer attributes come from QHash and their order varies between
// processes. Compare an XML token stream with sorted attributes, without
// modifying the uploaded file or ignoring text, extension fields or ordering.
QByteArray syncHash(const PlaceBackup::CloudItem &item)
{
    QByteArray data = item.data;
    if (item.type == u"FAVOURITES") {
        QXmlStreamReader xml(item.data);
        QByteArray canonical;
        QDataStream stream(&canonical, QIODevice::WriteOnly);
        stream.setVersion(QDataStream::Qt_6_0);
        while (!xml.atEnd()) {
            const auto token = xml.readNext();
            stream << quint32(token);
            switch (token) {
            case QXmlStreamReader::StartElement: {
                stream << xml.qualifiedName().toString() << xml.namespaceUri().toString();
                QStringList attributes;
                for (const auto &attribute : xml.attributes()) {
                    QByteArray encoded;
                    QDataStream entry(&encoded, QIODevice::WriteOnly);
                    entry.setVersion(QDataStream::Qt_6_0);
                    entry << attribute.qualifiedName().toString() << attribute.namespaceUri().toString()
                          << attribute.value().toString();
                    attributes.append(QString::fromLatin1(encoded.toHex()));
                }
                for (const auto &declaration : xml.namespaceDeclarations()) {
                    QByteArray encoded;
                    QDataStream entry(&encoded, QIODevice::WriteOnly);
                    entry.setVersion(QDataStream::Qt_6_0);
                    entry << declaration.prefix().toString() << declaration.namespaceUri().toString();
                    attributes.append(QStringLiteral("namespace:") + QString::fromLatin1(encoded.toHex()));
                }
                attributes.sort();
                stream << attributes;
                break;
            }
            case QXmlStreamReader::EndElement:
                stream << xml.qualifiedName().toString() << xml.namespaceUri().toString();
                break;
            case QXmlStreamReader::Characters:
                stream << xml.text().toString() << xml.isCDATA();
                break;
            case QXmlStreamReader::Comment:
            case QXmlStreamReader::DTD:
            case QXmlStreamReader::EntityReference:
                stream << xml.name().toString() << xml.text().toString();
                break;
            case QXmlStreamReader::ProcessingInstruction:
                stream << xml.processingInstructionTarget().toString() << xml.processingInstructionData().toString();
                break;
            default:
                break;
            }
        }
        if (!xml.hasError() && stream.status() == QDataStream::Ok)
            data = canonical;
    }
    return QCryptographicHash::hash(data + '\0' + item.info, QCryptographicHash::Sha256).toHex();
}

qint64 integerField(const QJsonValue &value, bool &valid)
{
    if (!value.isDouble())
        return value.toString().toLongLong(&valid);

    // Both endpoints are valid integers, so a single fallback cannot distinguish
    // it from an invalid fractional or out-of-range value.
    const auto number = value.toInteger(std::numeric_limits<qint64>::min());
    valid = number == value.toInteger(std::numeric_limits<qint64>::max());
    return number;
}

QString stringField(const QJsonValue &value)
{
    if (!value.isDouble())
        return value.toString();

    bool valid = false;
    const auto number = integerField(value, valid);
    return valid ? QString::number(number) : QString();
}

QVariantMap inventoryEntry(const QJsonObject &file)
{
    const auto type = file.value(QStringLiteral("type")).toString();
    const auto name = file.value(QStringLiteral("name")).toString();
    bool validSize = false;
    bool validTime = false;
    const auto size = integerField(file.value(QStringLiteral("filesize")), validSize);
    const auto updated = integerField(file.value(QStringLiteral("updatetimems")), validTime);
    if (type.isEmpty() || name.isEmpty() || !validSize || !validTime || updated <= 0)
        return {};
    QVariantMap entry = {{"type", type}, {"name", name}, {"size", size}, {"updated", updated}, {"deleted", size < 0},
                         {"metadata", name.endsWith(QLatin1String(".info"))}};
    const auto sourceTime = file.value(QStringLiteral("clienttimems"));
    bool validSourceTime = false;
    qint64 modified = 0;
    if (sourceTime.isString())
        modified = sourceTime.toString().toLongLong(&validSourceTime);
    else if (sourceTime.isDouble()) {
        modified = sourceTime.toInteger(0);
        validSourceTime = modified > 0;
    }
    if (validSourceTime && modified > 0 && QDateTime::fromMSecsSinceEpoch(modified).isValid())
        entry.insert(QStringLiteral("sourceModified"), modified);
    const auto compressed = file.value(QStringLiteral("zipSize"));
    bool validCompressed = false;
    qint64 compressedSize = -1;
    if (compressed.isString())
        compressedSize = compressed.toString().toLongLong(&validCompressed);
    else if (compressed.isDouble()) {
        compressedSize = compressed.toInteger(-1);
        validCompressed = compressedSize >= 0;
    }
    if (validCompressed && compressedSize >= 0)
        entry.insert(QStringLiteral("compressedSize"), compressedSize);
    return entry;
}
}

CloudBackup::CloudBackup(QSettings &settings, QUrl endpoint)
    : m_settings(settings)
    , m_endpoint(std::move(endpoint))
    , m_nativeDevice(settings.value(QStringLiteral("cloud/deviceId")).toString())
{
    if (m_nativeDevice.isEmpty()) {
        m_nativeDevice = QUuid::createUuid().toString(QUuid::WithoutBraces);
        settings.setValue(QStringLiteral("cloud/deviceId"), m_nativeDevice);
    }
    m_syncTimer.setSingleShot(true);
    connect(&m_syncTimer, &QTimer::timeout, this, &CloudBackup::syncNow);
    m_resumeTimer.setSingleShot(true);
    connect(&m_resumeTimer, &QTimer::timeout, this, &CloudBackup::scheduleSyncOnResume);
    if (auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        connect(app, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state == Qt::ApplicationActive && m_state == SignedIn && autoSync()
                && !m_resumeTimer.isActive())
                m_resumeTimer.start(20000);
        });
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
        m_syncTimer.stop();
        m_resumeTimer.stop();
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
    if (m_state == SignedIn && autoSync()
        && (!m_syncTimer.isActive() || m_syncTimer.remainingTime() > delay))
        m_syncTimer.start(delay);
}

void CloudBackup::scheduleSyncOnResume()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 last = m_settings.value(syncKey() + "/lastAttempt", 0).toLongLong();
    // Clamp before subtraction: malformed or future timestamps must not overflow.
    const qint64 elapsed = last <= 0 ? 60000 : last >= now ? 0 : qMin<qint64>(60000, now - last);
    scheduleSync(int(60000 - elapsed));
}

void CloudBackup::syncNow()
{
    if (m_state != SignedIn || !autoSync() || !m_backup)
        return;
    if (busy() || m_syncing) {
        scheduleSync();
        return;
    }
    m_syncTimer.stop();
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

qint64 CloudBackup::currentVersion(const QString &type, const QString &name) const
{
    for (const auto &file : m_files) {
        const auto row = file.toMap();
        if (row.value("type").toString() == type && row.value("name").toString() == name
            && row.value("current").toBool())
            return row.value("updated").toLongLong();
    }
    return 0;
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
        const auto item = m_backup->prepareCloudItem(type, row.value("key").toString());
        if (item.data.isEmpty()) {
            stopSync(m_backup->error());
            return;
        }
        const auto hash = syncHash(item);
        const auto key = syncKey() + "/items/" + QString::fromLatin1(
            QCryptographicHash::hash((type + QChar(0) + item.name).toUtf8(), QCryptographicHash::Sha256).toHex());
        const auto remote = currentVersion(type, item.name);
        const auto sidecar = currentVersion(type, item.name + ".info");
        const auto known = m_settings.value(key + "/remote", 0).toLongLong();
        const auto knownInfo = m_settings.value(key + "/info", 0).toLongLong();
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
        if (!resolving && (remote != known || sidecar != knownInfo)) {
            QVariantMap remoteRow;
            for (const auto &file : std::as_const(m_files)) {
                const auto version = file.toMap();
                if (version.value("type").toString() == type && version.value("name").toString() == item.name
                    && version.value("current").toBool())
                    remoteRow = version;
            }
            m_conflict = {{"type", type}, {"name", item.name}, {"key", row.value("key")},
                          {"label", row.value("label")}, {"modified", item.modified},
                          {"size", item.data.size()}, {"remote", remote}, {"info", sidecar},
                          {"remoteRow", remoteRow}, {"hash", hash}};
            stopSync(tr("Cloud sync conflict for %1. Review the cloud versions before backing up.").arg(item.name));
            return;
        }
        const bool pending = m_settings.value(key + "/pending", false).toBool();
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
    m_syncTimer.stop();
    m_resumeTimer.stop();
    m_syncing = false;
    m_syncItems.clear();
    m_conflict.clear();
    m_resolvingConflict = false;
    m_conflictUploadStarted = false;
    m_resolvingCloud = false;
    m_retryReviewedUpload = false;
    m_uploadReview = {};
    if (auto *reply = std::exchange(m_reply, nullptr)) {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
    m_response.clear();
    m_device.clear();
    m_token.clear();
    m_email.clear();
    m_error.clear();
    m_preferenceError.clear();
    m_result.clear();
    m_files.clear();
    m_lastBackupTime = 0;
    m_restoring.clear();
    m_downloadedGpx.clear();
    m_uploading = {};
    m_trashInfoName.clear();
    m_state = SignedOut;
    emit changed();
}

void CloudBackup::setLocalBackup(PlaceBackup &backup)
{
    if (m_backup == &backup)
        return;
    if (m_backup)
        disconnect(m_backup, nullptr, this, nullptr);
    m_backup = &backup;
    connect(m_backup, &PlaceBackup::cloudItemsChanged, this, &CloudBackup::localItemsChanged);
    connect(m_backup, &PlaceBackup::cloudItemsChanged, this, [this] { scheduleSync(); });
    emit localItemsChanged();
}

QVariantList CloudBackup::localItems() const
{
    return m_backup ? m_backup->cloudItems() : QVariantList{};
}

void CloudBackup::upload(const QString &type, const QString &key)
{
    if (busy() || m_state != SignedIn || !m_backup)
        return;
    m_result.clear();
    auto item = m_backup->prepareCloudItem(type, key);
    if (item.data.isEmpty()) {
        m_error = m_backup->error();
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
    const auto row = knownVersion(version);
    if (!canRestore(row))
        return;
    m_restoring = row;
    sendDownload(DownloadFile, row.value(QStringLiteral("name")).toString(),
                 row.value(QStringLiteral("type")).toString(), row.value(QStringLiteral("updated")).toLongLong());
}

QVariantMap CloudBackup::knownVersion(const QVariantMap &version) const
{
    // Use the canonical server row, including its 64-bit timestamp.
    const auto type = version.value(QStringLiteral("type"));
    const auto name = version.value(QStringLiteral("name"));
    const auto updated = version.value(QStringLiteral("updated")).toLongLong();
    for (const auto &file : std::as_const(m_files)) {
        const auto row = file.toMap();
        if (row.value(QStringLiteral("type")) == type && row.value(QStringLiteral("name")) == name
            && row.value(QStringLiteral("updated")).toLongLong() == updated)
            return row;
    }
    return {};
}

void CloudBackup::deleteVersion(const QVariantMap &version)
{
    if (busy() || m_state != SignedIn)
        return;
    const auto row = knownVersion(version);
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
    const auto row = knownVersion(version);
    if (m_state != SignedIn || row.isEmpty() || !row.value(QStringLiteral("deleted")).toBool()
        || !row.value(QStringLiteral("current")).toBool() || row.value(QStringLiteral("metadata")).toBool())
        return false;
    for (const auto &file : m_files) {
        const auto old = file.toMap();
        if (old.value(QStringLiteral("type")) == row.value(QStringLiteral("type"))
            && old.value(QStringLiteral("name")) == row.value(QStringLiteral("name"))
            && !old.value(QStringLiteral("deleted")).toBool()
            && old.value(QStringLiteral("updated")).toLongLong() < row.value(QStringLiteral("updated")).toLongLong())
            return true;
    }
    return false;
}

void CloudBackup::restoreFromTrash(const QVariantMap &version)
{
    if (busy() || !canRestoreFromTrash(version))
        return;
    const auto row = knownVersion(version);
    send(RestoreTrash, QStringLiteral("delete-file-version"),
         {{"deviceid", m_device}, {"accessToken", m_token},
          {"name", row.value(QStringLiteral("name")).toString()},
          {"type", row.value(QStringLiteral("type")).toString()},
          {"updatetime", QString::number(row.value(QStringLiteral("updated")).toLongLong())}});
}

bool CloudBackup::canMoveToTrash(const QVariantMap &version) const
{
    const auto row = knownVersion(version);
    if (m_state != SignedIn || row.isEmpty() || row.value(QStringLiteral("deleted")).toBool()
        || row.value(QStringLiteral("metadata")).toBool())
        return false;
    for (const auto &file : m_files) {
        const auto other = file.toMap();
        if (other.value(QStringLiteral("type")) == row.value(QStringLiteral("type"))
            && other.value(QStringLiteral("name")) == row.value(QStringLiteral("name"))
            && (other.value(QStringLiteral("updated")).toLongLong() > row.value(QStringLiteral("updated")).toLongLong()
                || (other.value(QStringLiteral("updated")) == row.value(QStringLiteral("updated"))
                    && other.value(QStringLiteral("deleted")).toBool())))
            return false;
    }
    return true;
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
    const auto row = knownVersion(version);
    m_trashInfoName = latestAppearanceVersion(row) > 0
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

qint64 CloudBackup::latestAppearanceVersion(const QVariantMap &track) const
{
    const auto name = track.value(QStringLiteral("name")).toString();
    if (track.value(QStringLiteral("type")).toString() != u"GPX" || !CloudGpx::validPath(name))
        return 0;
    const auto infoName = name + QStringLiteral(".info");
    const auto updated = track.value(QStringLiteral("updated")).toLongLong();
    qint64 latestInfo = 0;
    bool infoDeleted = false;
    for (const auto &file : m_files) {
        const auto row = file.toMap();
        if (row.value(QStringLiteral("type")).toString() != u"GPX")
            continue;
        const auto fileName = row.value(QStringLiteral("name")).toString();
        const auto version = row.value(QStringLiteral("updated")).toLongLong();
        const bool deleted = row.value(QStringLiteral("deleted")).toBool();
        // Android associates one current sidecar with an item. Version history has no such pairing.
        if (fileName == name && (version > updated || (version == updated && deleted)))
            return 0;
        if (fileName == infoName && (version > latestInfo || (version == latestInfo && deleted))) {
            latestInfo = version;
            infoDeleted = deleted;
        }
    }
    return infoDeleted ? 0 : latestInfo;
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
    if (get) {
        m_reply = m_network.get(request);
    } else if (gzip.isEmpty()) {
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded;charset=UTF-8"));
        m_reply = m_network.post(request, encoded);
    } else {
        const auto name = QUrlQuery(url).queryItemValue(QStringLiteral("name"), QUrl::FullyDecoded);
        auto filename = name.toUtf8();
        filename.replace('"', "%22");
        auto *multipart = new QHttpMultiPart(QHttpMultiPart::FormDataType);
        QHttpPart part;
        part.setRawHeader("Content-Disposition", "form-data; name=\"file\"; filename=\"" + filename + ".gz\"");
        part.setRawHeader("Content-Type", "application/octet-stream");
        part.setBody(gzip);
        multipart->append(part);
        m_reply = m_network.post(request, multipart);
        multipart->setParent(m_reply);
    }
    if (!afterChange) {
        m_error.clear();
        m_result.clear();
    }
    m_response.clear();
    m_reply->setReadBufferSize(64 * 1024);
    const auto limit = (operation == DownloadFile || operation == ConflictCloudDownload) ? CloudGpx::downloadLimit
        : operation == DownloadInfo ? CloudGpx::appearanceLimit : get ? inventoryLimit : accountLimit;
    connect(m_reply, &QNetworkReply::readyRead, this, [this, limit] {
        m_response += m_reply->readAll();
        if (m_response.size() > limit)
            m_reply->abort();
    });
    connect(m_reply, &QNetworkReply::finished, this, [this, operation, limit] {
        auto *reply = std::exchange(m_reply, nullptr);
        m_response += reply->readAll();
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto networkError = reply->error();
        const bool ok = networkError == QNetworkReply::NoError;
        const bool deletion = operation == DeleteVersion || operation == RestoreTrash
            || operation == TrashFile || operation == TrashInfo;
        // Qt maps HTTP 400 to ProtocolInvalidOperationError. A connection
        // error after receiving headers does not establish a rejection.
        const bool httpError = networkError == QNetworkReply::ProtocolInvalidOperationError
            || (networkError >= QNetworkReply::ContentAccessDenied
                && networkError <= QNetworkReply::UnknownContentError)
            || networkError >= QNetworkReply::InternalServerError;
        auto response = std::exchange(m_response, {});
        reply->deleteLater();
        const bool downloaded = status == 200 && ok && response.size() <= limit;
        if (operation == ConflictCloudDownload) {
            m_resolvingCloud = false;
            const auto local = m_backup ? m_backup->prepareCloudItem(m_conflict.value("type").toString(), m_conflict.value("key").toString()) : PlaceBackup::CloudItem{};
            if (!downloaded || local.data.isEmpty() || syncHash(local) != m_conflict.value("hash").toByteArray()) {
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
            m_syncTimer.stop();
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
                const bool restored = history ? m_backup->importCloudHistory(data, navigation)
                                              : m_backup->replaceCloudFavorites(data, m_conflict.value("key").toString());
                if (!restored)
                    m_error = m_backup->error();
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
            completeDownload(std::exchange(m_downloadedGpx, {}), downloaded ? response : QByteArray{}, true);
            return;
        }
        if (operation == DownloadFile && downloaded) {
            const auto infoVersion = latestAppearanceVersion(m_restoring);
            if (infoVersion > 0) {
                m_downloadedGpx = std::move(response);
                sendDownload(DownloadInfo, m_restoring.value(QStringLiteral("name")).toString() + QStringLiteral(".info"),
                             QStringLiteral("GPX"), infoVersion);
                return;
            }
            completeDownload(response);
            return;
        }
        m_restoring.clear();
        const auto body = response.size() <= limit && (ok || (status >= 400 && (!deletion || httpError)))
            ? QJsonDocument::fromJson(response).object() : QJsonObject{};
        // A successful HTTP header does not establish that the reply finished.
        const auto completedStatus = !ok && status >= 200 && status < 300 ? 0 : status;
        complete(operation, completedStatus, body);
    });
    emit changed();
}

void CloudBackup::complete(Operation operation, int status, const QJsonObject &body)
{
    const auto errorValue = body.value(QStringLiteral("error"));
    const auto error = errorValue.toObject();
    const bool hasError = !errorValue.isUndefined() && !errorValue.isNull();
    const auto code = stringField(error.value(QStringLiteral("errorCode"))).toInt();
    if (operation == ConflictCloudList) {
        const auto local = m_backup ? m_backup->prepareCloudItem(m_conflict.value("type").toString(), m_conflict.value("key").toString()) : PlaceBackup::CloudItem{};
        if (status != 200 || hasError || !readFiles(body) || local.data.isEmpty()
            || syncHash(local) != m_conflict.value("hash").toByteArray()
            || currentVersion(local.type, local.name) != m_conflict.value("remote").toLongLong()
            || currentVersion(local.type, local.name + ".info") != m_conflict.value("info").toLongLong()
            || knownVersion(m_conflict.value("remoteRow").toMap()).value("deleted").toBool()
            || !knownVersion(m_conflict.value("remoteRow").toMap()).value("current").toBool()) {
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
            const auto version = currentVersion(m_syncType, m_syncName);
            if (!version || version != m_syncUploadedVersion
                || (m_syncUploadedInfoVersion && currentVersion(m_syncType, m_syncName + ".info") != m_syncUploadedInfoVersion)) {
                stopSync(tr("The uploaded item changed or is missing from the cloud list; sync needs review."));
                return;
            }
            const auto key = syncKey() + "/items/" + QString::fromLatin1(
                QCryptographicHash::hash((m_syncType + QChar(0) + m_syncName).toUtf8(), QCryptographicHash::Sha256).toHex());
            const auto local = m_backup ? m_backup->prepareCloudItem(m_syncType, m_syncLocalKey) : PlaceBackup::CloudItem{};
            if (local.data.isEmpty() || syncHash(local) != m_syncHash) {
                stopSync(tr("The local item changed during upload. Review the cloud version."));
                return;
            }
            const auto priorHash = m_settings.value(key + "/hash");
            const auto priorRemote = m_settings.value(key + "/remote");
            const auto priorInfo = m_settings.value(key + "/info");
            m_settings.remove(key + "/pending");
            m_settings.setValue(key + "/hash", m_syncHash);
            m_settings.setValue(key + "/remote", version);
            m_settings.setValue(key + "/info", currentVersion(m_syncType, m_syncName + ".info"));
            m_settings.sync();
            if (m_settings.status() != QSettings::NoError) {
                // QSettings retains failed writes in its process-wide cache.
                // Preserve the uncertain upload and the old baseline there as
                // well as in the previously persisted journal.
                m_settings.setValue(key + "/pending", true);
                for (const auto &entry : {qMakePair(QStringLiteral("/hash"), priorHash),
                                          qMakePair(QStringLiteral("/remote"), priorRemote),
                                          qMakePair(QStringLiteral("/info"), priorInfo)}) {
                    if (entry.second.isValid())
                        m_settings.setValue(key + entry.first, entry.second);
                    else
                        m_settings.remove(key + entry.first);
                }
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
                m_files.clear();
                m_lastBackupTime = 0;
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
            m_files.clear();
            m_lastBackupTime = 0;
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

void CloudBackup::recordManualRestore()
{
    m_settings.setValue(syncKey() + "/lastManualRestore", QDateTime::currentMSecsSinceEpoch());
    m_settings.sync();
    if (m_settings.status() != QSettings::NoError)
        m_error = tr("The restore succeeded, but its completion time could not be saved.");
}

void CloudBackup::completeDownload(const QByteArray &body, const QByteArray &info, bool expectedInfo)
{
    const auto row = std::exchange(m_restoring, {});
    if (!m_backup) {
        m_error = tr("Local backup storage is no longer available.");
        emit changed();
        return;
    }
    const auto name = row.value(QStringLiteral("name")).toString();
    const auto type = row.value(QStringLiteral("type")).toString();
    if (type == u"SEARCH_HISTORY" || type == u"NAVIGATION_HISTORY") {
        const bool navigation = type == u"NAVIGATION_HISTORY";
        const auto data = CloudGpx::decodeGzip(body, CloudGpx::downloadLimit);
        if (data.isEmpty())
            m_error = tr("The cloud download is not complete compressed history.");
        else if (!m_backup->importCloudHistory(data, navigation))
            m_error = m_backup->error();
        else {
            m_result = navigation ? tr("Merged navigation history from OsmAnd Cloud.")
                                  : tr("Merged search history from OsmAnd Cloud.");
            recordManualRestore();
        }
        emit changed();
        return;
    }
    const auto appearance = expectedInfo ? CloudGpx::decodeAppearance(name, info) : std::nullopt;
    bool appearanceSaved = true;
    bool timeSaved = true;
    m_error = CloudGpx::restore(row.value(QStringLiteral("type")).toString(), name, body,
                                appearance.value_or(CloudGpx::Appearance{}), *m_backup, appearanceSaved,
                                row.value(QStringLiteral("sourceModified")).toLongLong(), timeSaved);
    if (m_error.isEmpty()) {
        m_result = expectedInfo && (!appearance || !appearanceSaved)
            ? tr("Restored the GPX track, but its appearance settings were unavailable.")
            : tr("Restored a local copy from OsmAnd Cloud.");
        if (!timeSaved)
            m_result += tr(" The original modification time could not be preserved.");
        if (timeSaved && (!expectedInfo || (appearance && appearanceSaved)))
            recordManualRestore();
    }
    emit changed();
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
    const auto inventory = body.value(QStringLiteral("allFiles"));
    if (!inventory.isArray())
        return false;
    QVariantList files;
    QMap<std::tuple<QString, QString, qint64>, QJsonObject> versionRows;
    qint64 lastBackupTime = 0;
    for (const auto &file : inventory.toArray()) {
        const auto object = file.toObject();
        auto entry = inventoryEntry(object);
        if (entry.isEmpty())
            return false;
        const auto identity = std::make_tuple(entry.value(QStringLiteral("type")).toString(),
                                              entry.value(QStringLiteral("name")).toString(),
                                              entry.value(QStringLiteral("updated")).toLongLong());
        const auto existing = versionRows.constFind(identity);
        if (existing != versionRows.cend()) {
            if (existing.value() == object)
                continue;
            // Version requests cannot distinguish rows sharing this identity.
            m_files.clear();
            m_lastBackupTime = 0;
            return false;
        }
        versionRows.insert(identity, object);
        if (!entry.value(QStringLiteral("deleted")).toBool())
            lastBackupTime = std::max(lastBackupTime, entry.value(QStringLiteral("updated")).toLongLong());
        files.append(std::move(entry));
    }
    // list-files returns every version in no guaranteed order. A deletion marker
    // wins ties so a file cannot appear current when it is in the cloud trash.
    QMap<QPair<QString, QString>, QPair<qint64, bool>> latest;
    for (const auto &file : std::as_const(files)) {
        const auto row = file.toMap();
        const auto key = qMakePair(row.value(QStringLiteral("type")).toString(),
                                   row.value(QStringLiteral("name")).toString());
        const auto version = qMakePair(row.value(QStringLiteral("updated")).toLongLong(),
                                       row.value(QStringLiteral("deleted")).toBool());
        if (!latest.contains(key) || latest.value(key) < version)
            latest.insert(key, version);
    }
    for (auto &file : files) {
        auto row = file.toMap();
        const auto key = qMakePair(row.value(QStringLiteral("type")).toString(),
                                   row.value(QStringLiteral("name")).toString());
        const auto version = qMakePair(row.value(QStringLiteral("updated")).toLongLong(),
                                       row.value(QStringLiteral("deleted")).toBool());
        row.insert(QStringLiteral("current"), latest.value(key) == version);
        file = row;
    }
    m_files = std::move(files);
    m_lastBackupTime = lastBackupTime;
    return true;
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
