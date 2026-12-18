#include "MapDownloads.h"

#include <QSettings>
#include <algorithm>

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

void MapDownloads::saveRecoverableDownloads(const QStringList &ids)
{
    m_settings->setValue(QStringLiteral("downloads/recoverableCatalogIds"), ids);
    m_settings->remove(QStringLiteral("downloads/recoverableCatalogId"));
    m_settings->sync();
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
    saveRecoverableDownloads(ids);
    emit stateChanged();
}
