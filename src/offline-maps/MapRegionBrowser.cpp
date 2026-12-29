#include <OsmAndCore/QtExtensions.h>

#include "MapRegionBrowser.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>

#include <algorithm>

const MapRegionBrowser::Region *MapRegionBrowser::regionById(const QString &id) const
{
    for (const auto &region : regions)
        if (region.id == id)
            return &region;
    return nullptr;
}

QList<MapRegionBrowser::Row> MapRegionBrowser::regionRows(const QString &current, MapCatalog::Type type,
                                                          const QList<MapCatalog::Entry> &entries) const
{
    QHash<QString, Region> byId;
    QHash<QString, QString> byDownload;
    for (const auto &region : regions) {
        if (region.id.isEmpty())
            continue;
        byId.insert(region.id, region);
        if (!region.downloadName.isEmpty())
            byDownload.insert(region.downloadName.toCaseFolded(), region.id);
    }

    QList<Row> maps;
    QSet<QString> groups;
    for (const auto &entry : entries) {
        if (entry.type != type || entry.deprecated)
            continue;
        auto base = entry.archiveName.section(QStringLiteral("_2."), 0, 0);
        if (entry.type == MapCatalog::Type::Hillshade || entry.type == MapCatalog::Type::Slope
            || entry.type == MapCatalog::Type::Sqlite) {
            base.chop(QStringLiteral(".sqlitedb").size());
            if (entry.type == MapCatalog::Type::Hillshade && base.startsWith(QStringLiteral("Hillshade_"), Qt::CaseInsensitive))
                base.remove(0, 10);
            else if (entry.type == MapCatalog::Type::Slope && base.startsWith(QStringLiteral("Slope_"), Qt::CaseInsensitive))
                base.remove(0, 6);
        }
        if (entry.type == MapCatalog::Type::GeoTiff) {
            base.chop(QStringLiteral(".tif").size());
            if (base.startsWith(QStringLiteral("Heightmap_"), Qt::CaseInsensitive))
                base.remove(0, 10);
        }
        if (entry.type == MapCatalog::Type::Weather) {
            base = entry.fileName;
            base.chop(QStringLiteral(".tifsqlite").size());
        }
        base = base.toCaseFolded();
        auto id = entry.regionId.isEmpty() ? byDownload.value(base) : entry.regionId;
        if (id == current) {
            maps.append({entry});
            continue;
        }
        QSet<QString> visited;
        bool grouped = false;
        while (byId.contains(id) && !visited.contains(id)) {
            visited.insert(id);
            const auto parent = byId.value(id).parent;
            if (parent == current || (current.isEmpty() && !byId.contains(parent))) {
                if (current.isEmpty() && id.startsWith(QStringLiteral("World_"), Qt::CaseInsensitive))
                    maps.append({entry});
                else
                    groups.insert(id);
                grouped = true;
                break;
            }
            id = parent;
        }
        if (current.isEmpty() && !grouped)
            maps.append({entry});
    }

    QList<Row> rows;
    for (const auto &id : groups) {
        MapCatalog::Entry entry;
        entry.title = byId.value(id).title;
        rows.append({entry, false, id});
    }
    std::sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        return a.entry.title.compare(b.entry.title, Qt::CaseInsensitive) < 0;
    });
    rows.append(maps);
    return rows;
}

MapRegionBrowser::CatalogRows MapRegionBrowser::catalogRows(
    MapCatalog::Type type, ViewMode view, bool regionsEnabled, const QString &filter,
    const QSet<QString> &updates, const QList<MapCatalog::Entry> &entries,
    const QDir &directory,
    const RestoreInstalledSource &restoreInstalledSource) const
{
    CatalogRows result;
    QSet<QString> catalogFiles;
    const bool localView = view == ViewMode::LocalMaps;
    const bool updatesView = view == ViewMode::Updates;
    const bool allMapsView = view == ViewMode::AllMaps;
    const auto search = filter.simplified();
    result.browsingRegions = regionsEnabled && allMapsView && search.isEmpty()
        && !regions.isEmpty();
    if (result.browsingRegions) {
        const auto current = m_path.isEmpty() ? QString() : m_path.constLast();
        result.rows = regionRows(current, type, entries);
        for (const auto &entry : entries)
            catalogFiles.insert(entry.fileName);
    } else if (!localView) {
        for (const auto &entry : entries) {
            catalogFiles.insert(entry.fileName);
            if ((allMapsView ? entry.type == type && !entry.deprecated
                             : updates.contains(entry.fileName))
                && entry.matchesTitle(search))
                result.rows.append({entry});
        }
    }

    QHash<QString, const MapCatalog::Entry *> firstLocal;
    QHash<QString, const MapCatalog::Entry *> firstGpx;
    if (localView) {
        for (const auto &entry : entries) {
            if (!firstLocal.contains(entry.fileName))
                firstLocal.insert(entry.fileName, &entry);
            if (entry.type == MapCatalog::Type::Gpx && !firstGpx.contains(entry.fileName))
                firstGpx.insert(entry.fileName, &entry);
        }
    }

    const auto appendLocal = [&](const QDir &folder, bool backedUp) {
        if (result.browsingRegions && !m_path.isEmpty())
            return;
        const auto names = folder.entryList(
            {QStringLiteral("*.obf"), QStringLiteral("*.stardb"), QStringLiteral("*.otf"),
             QStringLiteral("*.sqlitedb"), QStringLiteral("*.tif"), QStringLiteral("*.tifsqlite"),
             QStringLiteral("*_0.voice.zip")},
            QDir::Files | QDir::Readable, QDir::Name);
        for (const auto &name : names) {
            if (catalogFiles.contains(name))
                continue;
            auto entry = MapCatalog::Entry{MapCatalog::fileTitle(name), {}, name, 0, 0, 0,
                                           MapCatalog::fileType(name)};
            restoreInstalledSource(entry);
            if (allMapsView && entry.type != type)
                continue;
            if (localView) {
                if (const auto *candidate = firstLocal.value(name, nullptr)) {
                    auto current = *candidate;
                    if (current.sourceName.isEmpty()) current.sourceName = entry.sourceName;
                    if (current.firstSubName.isEmpty()) current.firstSubName = entry.firstSubName;
                    if (current.secondSubName.isEmpty()) current.secondSubName = entry.secondSubName;
                    if (current.description.isEmpty()) current.description = entry.description;
                    if (current.sourceUrl.isEmpty()) current.sourceUrl = entry.sourceUrl;
                    entry = std::move(current);
                }
            }
            if (entry.matchesTitle(search))
                result.rows.append({entry, backedUp});
        }
    };

    if (!updatesView) {
        appendLocal(directory, false);
        if (localView)
            appendLocal(QDir(directory.filePath(QStringLiteral("backup"))), true);

        const QDir tracks(directory.filePath(QStringLiteral("../tracks")));
        const auto appendTracks = [&](const QDir &folder, bool backedUp) {
            for (const auto &name : folder.entryList(
                     {QStringLiteral("*.gpx")},
                     QDir::Files | QDir::Readable | QDir::NoSymLinks, QDir::Name)) {
                if (allMapsView && (type != MapCatalog::Type::Gpx || catalogFiles.contains(name)))
                    continue;
                auto entry = MapCatalog::Entry{MapCatalog::fileTitle(name), {}, name, 0, 0, 0,
                                               MapCatalog::Type::Gpx};
                restoreInstalledSource(entry);
                if (const auto *candidate = firstGpx.value(name, nullptr))
                    entry = *candidate;
                if (entry.matchesTitle(search))
                    result.rows.append({entry, backedUp});
            }
        };
        appendTracks(tracks, false);
        if (localView)
            appendTracks(QDir(directory.filePath(QStringLiteral("backup"))), true);
    }
    return result;
}

bool MapRegionBrowser::restorePath(const QStringList &newPath, MapCatalog::Type type,
                                   const QList<MapCatalog::Entry> &entries)
{
    QString current;
    for (const auto &id : newPath) {
        const auto rows = regionRows(current, type, entries);
        if (id.isEmpty() || std::none_of(rows.cbegin(), rows.cend(), [&id](const Row &row) {
            return row.regionId == id;
        }))
            return false;
        current = id;
    }
    m_path = newPath;
    return true;
}

void MapRegionBrowser::trimMissingPath()
{
    while (!m_path.isEmpty() && !regionById(m_path.constLast()))
        m_path.removeLast();
}

bool MapRegionBrowser::enterRegion(const QString &id, const QList<Row> &rows)
{
    for (const auto &row : rows) {
        if (!id.isEmpty() && row.regionId == id) {
            m_path.append(id);
            return true;
        }
    }
    return false;
}

bool MapRegionBrowser::backRegion()
{
    if (m_path.isEmpty())
        return false;
    m_path.removeLast();
    return true;
}

bool MapRegionBrowser::standardBrowse(ViewMode view, MapCatalog::Type type, const QString &filter) const
{
    return view == ViewMode::AllMaps && type == MapCatalog::Type::Standard
        && !selecting() && filter.simplified().isEmpty();
}

void MapRegionBrowser::savePath(ViewMode view, MapCatalog::Type type, const QString &filter)
{
    if (m_settings && m_rememberPath && standardBrowse(view, type, filter))
        m_settings->setValue(QStringLiteral("downloads/browsePath"), m_path);
}

bool MapRegionBrowser::restoreSavedPath(ViewMode view, MapCatalog::Type type, const QString &filter,
                                        const QList<MapCatalog::Entry> &entries, bool &corrected)
{
    corrected = false;
    if (!m_settings || !m_rememberPath || !standardBrowse(view, type, filter))
        return false;
    auto path = m_settings->value(QStringLiteral("downloads/browsePath")).toStringList();
    const auto saved = path;
    const auto previous = m_path;
    while (!restorePath(path, type, entries))
        path.removeLast();
    corrected = path != saved;
    return previous != m_path;
}

void MapRegionBrowser::prepareSelection(const QPointF &location, const QString &search)
{
    m_selectionRegions = downloadNamesAt(location);
    m_selectionSearch = search.simplified();
}

void MapRegionBrowser::activateSelection(MapCatalog::Type type)
{
    m_selectionType = type;
    m_selection = true;
}

QList<MapRegionBrowser::Row> MapRegionBrowser::selectionRows(const QList<MapCatalog::Entry> &entries,
        const QStringList &localFiles, const LocalPath &localPath) const
{
    QSet<QString> catalogFiles;
    QList<Row> candidates;
    const auto matchesRegion = [this](const QString &name) {
        return m_selectionRegions.contains(name.toCaseFolded());
    };
    for (const auto &entry : entries) {
        catalogFiles.insert(entry.fileName);
        if (entry.type == m_selectionType
            && matchesRegion(entry.archiveName.section(QStringLiteral("_2."), 0, 0)))
            candidates.append({entry});
    }
    for (const auto &name : localFiles) {
        const auto suffix = m_selectionType == MapCatalog::Type::Wikipedia
            ? QStringLiteral(".wiki.obf") : QStringLiteral(".obf");
        if (!catalogFiles.contains(name) && MapCatalog::fileType(name) == m_selectionType
            && matchesRegion(name.left(name.size() - suffix.size())))
            candidates.append(Row{{MapCatalog::fileTitle(name), {}, name, 0, 0, 0, m_selectionType}});
    }
    // Android's article lookup prefers an installed index, otherwise the
    // smallest matching index. Unknown sizes sort after known sizes.
    std::stable_sort(candidates.begin(), candidates.end(), [](const Row &a, const Row &b) {
        const auto aSize = a.entry.installedSize;
        const auto bSize = b.entry.installedSize;
        if ((aSize > 0) != (bSize > 0))
            return aSize > 0;
        return aSize > 0 && aSize < bSize;
    });
    std::stable_partition(candidates.begin(), candidates.end(), [&localPath](const Row &row) {
        return QFileInfo::exists(localPath(row.entry));
    });
    if (candidates.isEmpty() && !m_selectionSearch.isEmpty()) {
        for (const auto &entry : entries)
            if (entry.type == m_selectionType && entry.matchesTitle(m_selectionSearch))
                candidates.append({entry});
        for (const auto &name : localFiles) {
            if (catalogFiles.contains(name) || MapCatalog::fileType(name) != m_selectionType)
                continue;
            MapCatalog::Entry entry{MapCatalog::fileTitle(name), {}, name, 0, 0, 0, m_selectionType};
            if (entry.matchesTitle(m_selectionSearch))
                candidates.append({entry});
        }
    }
    return candidates;
}

QVariantMap MapRegionBrowser::neededTravelMaps(const QVariantList &articles,
                                               const QList<MapCatalog::Entry> &entries,
                                               const LocalPath &localPath) const
{
    QVariantList needed;
    if (std::none_of(regions.cbegin(), regions.cend(), [](const Region &region) {
            return !region.boundaries.isEmpty();
        }))
        return {{QStringLiteral("status"), QStringLiteral("regions")}, {QStringLiteral("items"), needed}};
    if (entries.isEmpty())
        return {{QStringLiteral("status"), QStringLiteral("catalog")}, {QStringLiteral("items"), needed}};

    QSet<QString> seen;
    int unresolved = 0;
    for (const auto &value : articles) {
        const auto article = value.toMap();
        const auto locationValue = article.value(QStringLiteral("location"));
        if (!locationValue.canConvert<QPointF>()) {
            ++unresolved;
            continue;
        }
        const auto names = downloadNamesAt(locationValue.toPointF());
        if (names.isEmpty()) {
            ++unresolved;
            continue;
        }
        bool incomplete = false;
        for (const auto type : {MapCatalog::Type::Standard, MapCatalog::Type::Wikipedia}) {
            const MapCatalog::Entry *best = nullptr;
            for (const auto &entry : entries) {
                if (entry.type != type
                    || !names.contains(entry.archiveName.section(QStringLiteral("_2."), 0, 0).toCaseFolded()))
                    continue;
                // Android considers an installed matching region sufficient even
                // when a smaller overlapping region is available for download.
                if (QFileInfo::exists(localPath(entry))) {
                    best = &entry;
                    break;
                }
                if (!best || (entry.installedSize > 0
                    && (best->installedSize <= 0 || entry.installedSize < best->installedSize)))
                    best = &entry;
            }
            if (!best)
                incomplete = true;
            if (best && !QFileInfo::exists(localPath(*best)) && !seen.contains(best->catalogId())) {
                seen.insert(best->catalogId());
                needed.append(QVariantMap{{QStringLiteral("archiveName"), best->catalogId()},
                                          {QStringLiteral("title"), best->title},
                                          {QStringLiteral("type"), MapCatalog::typeLabel(type)}});
            }
        }
        if (incomplete)
            ++unresolved;
    }
    return {{QStringLiteral("status"), unresolved ? QStringLiteral("partial") : QStringLiteral("ready")},
            {QStringLiteral("unresolved"), unresolved}, {QStringLiteral("items"), needed}};
}
