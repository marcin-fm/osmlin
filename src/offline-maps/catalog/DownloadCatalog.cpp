#include "DownloadCatalog.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QUrl>
#include <utility>

DownloadCatalog::DownloadCatalog(QString directory) : m_directory(std::move(directory)) {}

void DownloadCatalog::setOfficialRegions(QList<MapRegionBrowser::Region> regions)
{
    m_officialRegions = std::move(regions);
}

void DownloadCatalog::setOfficialEntries(QList<MapCatalog::Entry> entries)
{
    m_officialEntries = std::move(entries);
}

bool DownloadCatalog::setPlugin(const QString &owner, PluginCatalog catalog, const MapCatalog::Entry *active)
{
    ++m_revision;
    for (auto &entry : catalog.entries)
        entry.catalogOwner = owner;
    bool stale = false;
    if (!owner.isEmpty() && active && active->catalogOwner == owner) {
        const auto selected = MapCatalog::findEntry(catalog.entries, active->catalogId()).first;
        stale = !selected || selected->regionId != active->regionId
            || selected->fileName != active->fileName
            || selected->archiveName != active->archiveName
            || selected->sourceUrl != active->sourceUrl
            || selected->type != active->type || selected->subfolder != active->subfolder
            || selected->timestamp != active->timestamp
            || selected->downloadSize != active->downloadSize
            || selected->installedSize != active->installedSize
            || selected->incremental != active->incremental || selected->deprecated;
    }
    if (catalog.entries.isEmpty())
        m_plugins.remove(owner);
    else
        m_plugins.insert(owner, std::move(catalog));
    rebuild();
    return stale;
}

void DownloadCatalog::rebuild()
{
    ++m_revision;
    m_regions = m_officialRegions;
    m_entries = m_officialEntries;
    QSet<QString> voices;
    for (const auto &entry : std::as_const(m_entries))
        if (entry.type == MapCatalog::Type::Voice)
            voices.insert(entry.fileName);
    // QMap iteration follows the same sorted owner order as the original merge.
    for (auto it = m_plugins.cbegin(); it != m_plugins.cend(); ++it) {
        m_regions.append(it->regions);
        for (const auto &entry : it->entries) {
            if (entry.type == MapCatalog::Type::Voice && voices.contains(entry.fileName))
                continue;
            if (entry.type == MapCatalog::Type::Voice) {
                const QDir directory(m_directory);
                const bool active = QFileInfo::exists(directory.filePath(
                    entry.incremental ? QStringLiteral("live/") + entry.fileName : entry.fileName));
                const bool backup = QFileInfo::exists(directory.filePath(QStringLiteral("backup/") + entry.fileName));
                const auto savedOwner = m_settings
                    ? m_settings->value(installedSourceKey(entry.fileName)).toMap()
                          .value(QStringLiteral("regionId")).toString()
                    : QString();
                if ((active || backup) && (savedOwner.isEmpty() || savedOwner != entry.regionId))
                    continue;
                voices.insert(entry.fileName);
            }
            m_entries.append(entry);
        }
    }
}

QString DownloadCatalog::installedSourceKey(const QString &fileName)
{
    return QStringLiteral("downloads/installedSource/")
        + QString::fromLatin1(QUrl::toPercentEncoding(fileName));
}
