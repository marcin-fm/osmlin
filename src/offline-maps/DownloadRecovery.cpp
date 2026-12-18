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
        && ((m_reply && m_archive) || m_installControl)) {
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
        const auto prefix = QStringLiteral("plugin:") + owner + u'/';
        m_updateQueue.erase(std::remove_if(m_updateQueue.begin(), m_updateQueue.end(),
                                         [&prefix](const auto &entry) {
                                             return entry.regionId.startsWith(prefix);
                                         }), m_updateQueue.end());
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
    while (!m_regionPath.isEmpty() && !regionById(m_regionPath.constLast()))
        m_regionPath.removeLast();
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
    return recoverableDownloads().value(0);
}

QStringList MapDownloads::recoverableDownloads() const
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

bool MapDownloads::saveRecoverableDownloads(const QStringList &ids, const QVariantMap &owners)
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

bool MapDownloads::validateRecoveryOwner(const MapCatalog::Entry &entry)
{
    const auto id = entry.catalogId();
    if (!m_settings || !recoverableDownloads().contains(id))
        return true;

    const auto owners = m_settings->value(ownersKey).toMap();
    const auto [current, ambiguous] = MapCatalog::findEntry(m_entries, id);
    // Plugin non-voice IDs can also be syntactically valid official filenames.
    static const QRegularExpression pluginId(QStringLiteral(R"(\Aplugin-[0-9a-f]{24}-)"));
    const bool legacyOfficial = !owners.contains(id) && current && !current->deprecated && !ambiguous
        && current->catalogOwner.isEmpty() && current->sourceUrl.isEmpty()
        && current->type != MapCatalog::Type::Voice && !pluginId.match(id).hasMatch();
    if (legacyOfficial || (owners.contains(id) && !owners.value(id).toString().isEmpty()
                           && owners.value(id).toString() == recoveryOwner(entry, m_endpoint)))
        return true;

    m_duplicateApprovedId.clear();
    m_error = tr("The original download source is unavailable. Discard this recovery entry and select the item again.");
    emit stateChanged();
    return false;
}

bool MapDownloads::beginDownloadRecovery(const MapCatalog::Entry &entry)
{
    if (!m_settings)
        return true;
    if (!validateRecoveryOwner(entry))
        return false;
    const auto id = entry.catalogId();
    auto ids = recoverableDownloads();
    auto owners = m_settings->value(ownersKey).toMap();
    const auto owner = recoveryOwner(entry, m_endpoint);
    if (!ids.contains(id))
        ids.append(id);
    owners.insert(id, owner);
    if (!saveRecoverableDownloads(ids, owners)) {
        m_duplicateApprovedId.clear();
        m_error = tr("Could not save download recovery state.");
        emit stateChanged();
        return false;
    }
    m_recoverableActive = true;
    m_activeRecoveryId = id;
    return true;
}

bool MapDownloads::finishDownloadRecovery()
{
    if (!m_recoverableActive)
        return true;
    m_recoverableActive = false;
    const auto id = std::exchange(m_activeRecoveryId, {});
    if (!m_settings || (!m_cancelled && !m_error.isEmpty()))
        return true;
    auto ids = recoverableDownloads();
    ids.removeAll(id);
    auto owners = m_settings->value(ownersKey).toMap();
    owners.remove(id);
    return saveRecoverableDownloads(ids, owners);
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
    if (!m_settings || m_recoverableActive)
        return;
    auto ids = recoverableDownloads();
    auto owners = m_settings->value(ownersKey).toMap();
    if (!ids.isEmpty()) {
        owners.remove(ids.constFirst());
        ids.removeFirst();
    }
    if (!saveRecoverableDownloads(ids, owners)) {
        if (m_error.isEmpty())
            m_error = tr("Could not save download recovery state.");
    } else if (m_error == tr("Could not save download recovery state.")) {
        m_error.clear();
    }
    emit stateChanged();
}
