#include "MapDownloads.h"

#include <QSettings>
#include <algorithm>
#include <utility>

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

bool MapDownloads::saveRecoverableDownloads(const QStringList &ids)
{
    const auto idsKey = QStringLiteral("downloads/recoverableCatalogIds");
    const auto legacyKey = QStringLiteral("downloads/recoverableCatalogId");
    const auto save = [&ids](QSettings &settings) {
        settings.setValue(QStringLiteral("downloads/recoverableCatalogIds"), ids);
        settings.remove(QStringLiteral("downloads/recoverableCatalogId"));
        settings.sync();
        return settings.status() == QSettings::NoError;
    };
    const auto restore = [this, &idsKey, &legacyKey](bool hadIds, const QVariant &oldIds,
                                                     bool hadLegacy, const QVariant &oldLegacy) {
        if (hadIds)
            m_settings->setValue(idsKey, oldIds);
        else
            m_settings->remove(idsKey);
        if (hadLegacy)
            m_settings->setValue(legacyKey, oldLegacy);
        else
            m_settings->remove(legacyKey);
    };
    const bool hadIds = m_settings->contains(idsKey);
    const auto oldIds = m_settings->value(idsKey);
    const bool hadLegacy = m_settings->contains(legacyKey);
    const auto oldLegacy = m_settings->value(legacyKey);
    if (m_settings->status() != QSettings::AccessError) {
        if (save(*m_settings))
            return true;
        restore(hadIds, oldIds, hadLegacy, oldLegacy);
        return false;
    }

    // QSettings retains its first error even after the directory becomes writable again.
    QSettings retry(m_settings->fileName(), m_settings->format());
    if (!save(retry)) {
        restore(hadIds, oldIds, hadLegacy, oldLegacy);
        return false;
    }
    // Keep this instance's cache in step with the successful retry; its status remains sticky.
    m_settings->setValue(idsKey, ids);
    m_settings->remove(legacyKey);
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
    return saveRecoverableDownloads(ids);
}

bool MapDownloads::retryRecoverableDownload()
{
    const auto id = recoverableDownload();
    if (id.isEmpty() || !m_activity.isEmpty())
        return false;
    if (std::none_of(m_entries.cbegin(), m_entries.cend(), [&id](const auto &entry) {
            return entry.catalogId() == id && !entry.deprecated;
        })) {
        m_error = tr("This map is unavailable in the current catalog. Refresh the catalog and try again.");
        emit stateChanged();
        return false;
    }
    return downloadInternal(id);
}

void MapDownloads::discardRecoverableDownload()
{
    if (!m_settings || m_recoverableActive)
        return;
    auto ids = recoverableDownloads();
    if (!ids.isEmpty())
        ids.removeFirst();
    if (!saveRecoverableDownloads(ids)) {
        if (m_error.isEmpty())
            m_error = tr("Could not save download recovery state.");
    } else if (m_error == tr("Could not save download recovery state.")) {
        m_error.clear();
    }
    emit stateChanged();
}
