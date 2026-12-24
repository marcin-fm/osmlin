#include "MapDownloads.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <QRegularExpression>
#include <QSettings>
#include <utility>

namespace {
const auto ownersKey = QStringLiteral("downloads/recoverableCatalogOwners");

QString recoveryOwner(const MapCatalog::Entry &entry, const QUrl &endpoint)
{
    if (entry.catalogOwner.isEmpty())
        return QStringLiteral("official");

    // Length-prefix each component so neither separators nor credentials can
    // make distinct identities collide in the serialized input.
    QCryptographicHash hash(QCryptographicHash::Sha256);
    const auto add = [&hash](const QByteArray &value) {
        hash.addData(QByteArray::number(value.size()) + ':' + value);
    };
    add("osmlin-plugin-recovery-v1");
    add(entry.catalogOwner.toUtf8());
    add(MapCatalog::downloadUrl(endpoint, entry).toEncoded(QUrl::FullyEncoded));
    add(entry.archiveName.toUtf8());
    add(QByteArray::number(static_cast<int>(entry.type)));
    add(entry.subfolder.toUtf8());
    add(QByteArray::number(entry.timestamp));
    add(QByteArray::number(entry.downloadSize));
    add(QByteArray::number(entry.installedSize));
    return QStringLiteral("plugin-v1:") + QString::fromLatin1(hash.result().toHex());
}
}

void MapDownloads::setPluginCatalog(const QString &owner, PluginCatalog catalog)
{
    ++m_catalogRevision;
    assignPluginCatalogOwner(owner, catalog);
    bool stale = false;
    if (!owner.isEmpty() && m_installing.catalogOwner == owner
        && m_transfer.transferring()) {
        const auto selected = MapCatalog::findEntry(catalog.entries, m_installing.catalogId()).first;
        stale = !selected || selected->regionId != m_installing.regionId
            || selected->fileName != m_installing.fileName
            || selected->archiveName != m_installing.archiveName
            || selected->sourceUrl != m_installing.sourceUrl
            || selected->type != m_installing.type || selected->subfolder != m_installing.subfolder
            || selected->timestamp != m_installing.timestamp
            || selected->downloadSize != m_installing.downloadSize
            || selected->installedSize != m_installing.installedSize
            || selected->incremental != m_installing.incremental || selected->deprecated;
    }
    if (catalog.entries.isEmpty()) {
        m_transfer.removeQueuedOwner(owner);
    }
    if (catalog.entries.isEmpty())
        m_pluginCatalogs.remove(owner);
    else
        m_pluginCatalogs.insert(owner, std::move(catalog));
    // Publish before abort: abort may synchronously reenter setPluginCatalog.
    rebuildCatalog();
    if (stale)
        cancel();
    for (const auto &entry : m_entries)
        if (entry.type != MapCatalog::Type::Gpx && !entry.sourceName.isEmpty()
            && (QFileInfo::exists(localPath(entry))
                || QFileInfo::exists(QDir(m_directory).filePath(QStringLiteral("backup/") + entry.fileName))))
            rememberInstalledSource(entry);
    m_regionBrowser.trimMissingPath();
    checkInstalledMaps();
    emit regionChanged();
}

void MapDownloads::assignPluginCatalogOwner(const QString &owner, PluginCatalog &catalog)
{
    for (auto &entry : catalog.entries)
        entry.catalogOwner = owner;
}

QString MapDownloads::recoverableDownload() const
{
    return m_recovery.first();
}

QString DownloadRecovery::first() const
{
    return downloads().value(0);
}

QStringList DownloadRecovery::downloads() const
{
    if (!m_settings)
        return {};
    auto ids = m_settings->value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList();
    const auto legacy = m_settings->value(QStringLiteral("downloads/recoverableCatalogId")).toString();
    if (!legacy.isEmpty() && !ids.contains(legacy))
        ids.prepend(legacy);
    ids.removeAll(QString());
    ids.removeDuplicates();
    return ids;
}

bool DownloadRecovery::save(const QStringList &ids, const QVariantMap &owners)
{
    const auto idsKey = QStringLiteral("downloads/recoverableCatalogIds");
    const auto legacyKey = QStringLiteral("downloads/recoverableCatalogId");
    const auto save = [&ids, &owners](QSettings &settings) {
        settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), ids);
        settings.setValue(ownersKey, owners);
        settings.remove(QStringLiteral("downloads/recoverableCatalogId"));
        settings.sync();
        return settings.status() == QSettings::NoError;
    };
    const auto restore = [this, &idsKey, &legacyKey](bool hadIds, const QVariant &oldIds,
                                                     bool hadLegacy, const QVariant &oldLegacy,
                                                     bool hadOwners, const QVariant &oldOwners) {
        if (hadIds)
            m_settings->setValue(idsKey, oldIds);
        else
            m_settings->remove(idsKey);
        if (hadLegacy)
            m_settings->setValue(legacyKey, oldLegacy);
        else
            m_settings->remove(legacyKey);
        if (hadOwners)
            m_settings->setValue(ownersKey, oldOwners);
        else
            m_settings->remove(ownersKey);
    };
    const bool hadIds = m_settings->contains(idsKey);
    const auto oldIds = m_settings->value(idsKey);
    const bool hadLegacy = m_settings->contains(legacyKey);
    const auto oldLegacy = m_settings->value(legacyKey);
    const bool hadOwners = m_settings->contains(ownersKey);
    const auto oldOwners = m_settings->value(ownersKey);
    if (m_settings->status() != QSettings::AccessError) {
        if (save(*m_settings))
            return true;
        restore(hadIds, oldIds, hadLegacy, oldLegacy, hadOwners, oldOwners);
        return false;
    }

    // QSettings retains its first error even after the directory becomes writable again.
    QSettings retry(m_settings->fileName(), m_settings->format());
    if (!save(retry)) {
        restore(hadIds, oldIds, hadLegacy, oldLegacy, hadOwners, oldOwners);
        return false;
    }
    // Keep this instance's cache in step with the successful retry; its status remains sticky.
    m_settings->setValue(idsKey, ids);
    m_settings->setValue(ownersKey, owners);
    m_settings->remove(legacyKey);
    return true;
}

bool DownloadRecovery::validate(const MapCatalog::Entry &entry, const QList<MapCatalog::Entry> &entries,
                                const QUrl &endpoint) const
{
    const auto id = entry.catalogId();
    if (!m_settings || !downloads().contains(id))
        return true;

    const auto owners = m_settings->value(ownersKey).toMap();
    const auto [current, ambiguous] = MapCatalog::findEntry(entries, id);
    // Plugin non-voice IDs can also be syntactically valid official filenames.
    static const QRegularExpression pluginId(QStringLiteral(R"(\Aplugin-[0-9a-f]{24}-)"));
    const bool legacyOfficial = !owners.contains(id) && current && !current->deprecated && !ambiguous
        && current->catalogOwner.isEmpty() && current->sourceUrl.isEmpty()
        && current->type != MapCatalog::Type::Voice && !pluginId.match(id).hasMatch();
    return legacyOfficial || (owners.contains(id) && !owners.value(id).toString().isEmpty()
                              && owners.value(id).toString() == recoveryOwner(entry, endpoint));
}

bool MapDownloads::validateRecoveryOwner(const MapCatalog::Entry &entry)
{
    if (m_recovery.validate(entry, m_entries, m_endpoint))
        return true;
    m_consent.clearDuplicate();
    m_error = tr("The original download source is unavailable. Discard this recovery entry and select the item again.");
    emit stateChanged();
    return false;
}

bool MapDownloads::beginDownloadRecovery(const MapCatalog::Entry &entry)
{
    const auto result = m_recovery.begin(entry, m_entries, m_endpoint);
    if (result == DownloadRecovery::BeginResult::SourceUnavailable) {
        m_consent.clearDuplicate();
        m_error = tr("The original download source is unavailable. Discard this recovery entry and select the item again.");
        emit stateChanged();
        return false;
    }
    if (result == DownloadRecovery::BeginResult::SaveFailed) {
        m_consent.clearDuplicate();
        m_error = tr("Could not save download recovery state.");
        emit stateChanged();
        return false;
    }
    return true;
}

DownloadRecovery::BeginResult DownloadRecovery::begin(const MapCatalog::Entry &entry,
                                                       const QList<MapCatalog::Entry> &entries,
                                                       const QUrl &endpoint)
{
    if (!m_settings)
        return BeginResult::Started;
    if (!validate(entry, entries, endpoint))
        return BeginResult::SourceUnavailable;
    const auto id = entry.catalogId();
    auto ids = downloads();
    auto owners = m_settings->value(ownersKey).toMap();
    const auto owner = recoveryOwner(entry, endpoint);
    if (!ids.contains(id))
        ids.append(id);
    owners.insert(id, owner);
    if (!save(ids, owners))
        return BeginResult::SaveFailed;
    m_active = true;
    m_activeId = id;
    return BeginResult::Started;
}

bool DownloadRecovery::finish(bool cancelled, bool hasError)
{
    if (!m_active)
        return true;
    m_active = false;
    const auto id = std::exchange(m_activeId, {});
    if (!m_settings || (!cancelled && hasError))
        return true;
    auto ids = downloads();
    ids.removeAll(id);
    auto owners = m_settings->value(ownersKey).toMap();
    owners.remove(id);
    return save(ids, owners);
}

bool MapDownloads::retryRecoverableDownload()
{
    const auto id = recoverableDownload();
    if (id.isEmpty() || !m_activity.isEmpty())
        return false;
    const auto [entry, ambiguous] = MapCatalog::findEntry(m_entries, id);
    if (!entry || entry->deprecated || ambiguous) {
        m_error = tr("This map is unavailable in the current catalog. Refresh the catalog and try again.");
        emit stateChanged();
        return false;
    }
    if (!validateRecoveryOwner(*entry))
        return false;
    return downloadInternal(id);
}

void MapDownloads::discardRecoverableDownload()
{
    const auto result = m_recovery.discard();
    if (result == DownloadRecovery::DiscardResult::Ignored)
        return;
    if (result == DownloadRecovery::DiscardResult::SaveFailed) {
        if (m_error.isEmpty())
            m_error = tr("Could not save download recovery state.");
    } else if (m_error == tr("Could not save download recovery state.")) {
        m_error.clear();
    }
    emit stateChanged();
}

DownloadRecovery::DiscardResult DownloadRecovery::discard()
{
    if (!m_settings || m_active)
        return DiscardResult::Ignored;
    auto ids = downloads();
    auto owners = m_settings->value(ownersKey).toMap();
    if (!ids.isEmpty()) {
        owners.remove(ids.constFirst());
        ids.removeFirst();
    }
    return save(ids, owners) ? DiscardResult::Saved : DiscardResult::SaveFailed;
}
