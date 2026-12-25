#pragma once

#include "MapCatalog.h"

#include <QPoint>
#include <QSet>
#include <QVariantMap>
#include <QDir>
#include <functional>

class QSettings;

class MapRegionBrowser
{
public:
    struct Region {
        QString id;
        QString parent;
        QString title;
        QString downloadName;
        QList<QList<QPoint>> boundaries;
        QString description;
    };

    struct Row {
        MapCatalog::Entry entry;
        bool backedUp = false;
        QString regionId;
        qint64 localSize = -1;
    };

    using LocalPath = std::function<QString(const MapCatalog::Entry &)>;
    using RestoreInstalledSource = std::function<void(MapCatalog::Entry &)>;

    struct CatalogRows {
        QList<Row> rows;
        bool browsingRegions = false;
    };

    enum class ViewMode { AllMaps, LocalMaps, Updates, Other };

    QList<Region> regions;

    void setSettings(QSettings *settings) { m_settings = settings; }
    const QStringList &path() const { return m_path; }
    bool rememberingPath() const { return m_rememberPath; }
    void rememberPath(bool enabled) { m_rememberPath = enabled; }
    void clearPath() { m_path.clear(); }
    bool enterRegion(const QString &id, const QList<Row> &rows);
    bool backRegion();
    bool standardBrowse(ViewMode view, MapCatalog::Type type, const QString &filter) const;
    void savePath(ViewMode view, MapCatalog::Type type, const QString &filter);
    bool restoreSavedPath(ViewMode view, MapCatalog::Type type, const QString &filter,
                          const QList<MapCatalog::Entry> &entries, bool &corrected);
    const Region *regionById(const QString &id) const;
    QSet<QString> downloadNamesAt(const QPointF &location) const;
    QVariantMap weatherRegionAt(const QPointF &location) const;
    QList<Row> regionRows(const QString &current, MapCatalog::Type type,
                          const QList<MapCatalog::Entry> &entries) const;
    CatalogRows catalogRows(MapCatalog::Type type, ViewMode view, bool regionsEnabled,
                            const QString &filter, const QSet<QString> &updates,
                            const QList<MapCatalog::Entry> &entries, const QDir &directory,
                            const RestoreInstalledSource &restoreInstalledSource) const;
    bool restorePath(const QStringList &newPath, MapCatalog::Type type,
                     const QList<MapCatalog::Entry> &entries);
    void trimMissingPath();
    void prepareSelection(const QPointF &location, const QString &search);
    void activateSelection(MapCatalog::Type type);
    void clearSelection() { m_selection = false; }
    bool selecting() const { return m_selection; }
    bool selecting(MapCatalog::Type type) const { return m_selection && m_selectionType == type; }
    bool hasSelectedRegions() const { return !m_selectionRegions.isEmpty(); }
    QList<Row> selectionRows(const QList<MapCatalog::Entry> &entries, const QStringList &localFiles,
                             const LocalPath &localPath) const;
    QVariantMap neededTravelMaps(const QVariantList &articles, const QList<MapCatalog::Entry> &entries,
                                const LocalPath &localPath) const;

private:
    QStringList m_path;
    bool m_rememberPath = false;
    QSettings *m_settings = nullptr;
    QSet<QString> m_selectionRegions;
    QString m_selectionSearch;
    bool m_selection = false;
    MapCatalog::Type m_selectionType = MapCatalog::Type::Wikipedia;
};
