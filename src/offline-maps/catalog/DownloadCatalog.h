#pragma once

#include "../MapRegionBrowser.h"
#include "InstalledSource.h"

#include <QMap>

class QSettings;

// Owns the snapshots and the published catalog, not transfers or model updates.
class DownloadCatalog
{
public:
    struct PluginCatalog {
        QList<MapRegionBrowser::Region> regions;
        QList<MapCatalog::Entry> entries;
    };

    explicit DownloadCatalog(QString directory);
    void setOfficialRegions(QList<MapRegionBrowser::Region> regions);
    void setOfficialEntries(QList<MapCatalog::Entry> entries);
    bool setPlugin(const QString &owner, PluginCatalog catalog, const MapCatalog::Entry *active);
    void rebuild();

    quint64 revision() const { return m_revision; }
    bool hasPlugins() const { return !m_plugins.isEmpty(); }
    const QList<MapCatalog::Entry> &entries() const { return m_entries; }
    const QList<MapRegionBrowser::Region> &regions() const { return m_regions; }

    InstalledSource &installedSources() { return m_installedSources; }

private:
    InstalledSource m_installedSources;
    quint64 m_revision = 1;
    QList<MapCatalog::Entry> m_officialEntries;
    QList<MapRegionBrowser::Region> m_officialRegions;
    QMap<QString, PluginCatalog> m_plugins;
    QList<MapCatalog::Entry> m_entries;
    QList<MapRegionBrowser::Region> m_regions;
};
