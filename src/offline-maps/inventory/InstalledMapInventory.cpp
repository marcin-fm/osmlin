#include "InstalledMapInventory.h"

#include <QFileInfo>
#include <QSet>

InstalledMapInventory::Change InstalledMapInventory::refresh(
    const QList<MapCatalog::Entry> &entries, const QDir &directory,
    bool catalogFromNetwork, const LocalPath &localPath)
{
    Change change;
    change.previousUpdateCount = m_updates.size();
    QSet<QString> activeUpdates;
    m_updates.clear();
    for (const auto &entry : entries) {
        if (entry.deprecated || entry.timestamp <= 0)
            continue;
        const QFileInfo activeFile(localPath(entry));
        const auto installed = (entry.type == MapCatalog::Type::StarMap || entry.type == MapCatalog::Type::Font
                                || entry.type == MapCatalog::Type::Hillshade || entry.type == MapCatalog::Type::Slope
                                  || entry.type == MapCatalog::Type::Sqlite || entry.type == MapCatalog::Type::GeoTiff
                                    || entry.type == MapCatalog::Type::Gpx || entry.type == MapCatalog::Type::Weather
                                    || entry.type == MapCatalog::Type::Voice)
            ? (activeFile.isFile() ? activeFile.lastModified().toMSecsSinceEpoch() : 0)
            : MapCatalog::installedTimestamp(localPath(entry));
        const QFileInfo backupFile(directory.filePath(QStringLiteral("backup/") + entry.fileName));
        const auto backup = backupFile.isFile() ? backupFile.lastModified().toMSecsSinceEpoch() : 0;
        // Android compares active and backup index dates at UTC-minute precision.
        if ((installed > 0 || backup > 0) && installed / 60000 != entry.timestamp / 60000
            && (backup <= 0 || backup / 60000 != entry.timestamp / 60000)) {
            m_updates.insert(entry.fileName);
            // Plugin entries have direct URLs; the drawer counts only active
            // updates from the primary network catalog.
            if (catalogFromNetwork && installed > 0 && entry.sourceUrl.isEmpty())
                activeUpdates.insert(entry.fileName);
        }
    }
    change.activeNetworkUpdateCount = activeUpdates.size();
    return change;
}
