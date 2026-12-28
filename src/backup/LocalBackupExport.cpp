#include <OsmAndCore/QtExtensions.h>

#include "LocalBackupExport.h"
#include "BackupNaming.h"
#include "BackupMetadata.h"

#include "OsfArchive.h"
#include "settings/ApplicationProfiles.h"
#include "places/Favorites.h"
#include "map/MapStyles.h"
#include "offline-maps/MapCatalog.h"
#include "search/SearchHistory.h"
#include "routing/RoutePlanner.h"
#include "tracks/Tracks.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <QTemporaryDir>

#include <optional>
#include <utility>

namespace {
using namespace OsfArchive;
constexpr qint64 maxGpxBytes = 128 * 1024 * 1024;
constexpr qint64 maxBackupBytes = 1024 * 1024 * 1024;
const auto favoritesType = QStringLiteral("FAVOURITES");
const auto tracksPrefix = QStringLiteral("tracks/");
const auto generalSettings = QStringLiteral("general_settings.json");
const auto smartFolderPreference = QStringLiteral("track_filters_settings_pref");

}


LocalBackupExport::LocalBackupExport(Dependencies dependencies, Completion completion)
    : m_dependencies(dependencies), m_completion(std::move(completion))
{
}

bool LocalBackupExport::finish(const QString &error, const QString &message)
{
    return m_completion({error, message});
}

bool LocalBackupExport::exportSelected(const QUrl &destination, bool favorites, bool tracks, bool smartFolders, bool profile, bool searchHistory, bool styles, bool maps, bool avoidedRoads, bool navigationHistory)
{
    QStringList files;
    if (tracks) {
        for (int row = 0; row < m_dependencies.tracks.rowCount(); ++row)
            files.append(m_dependencies.tracks.fileName(row));
    }
    if (!favorites && !tracks && !smartFolders && !profile && !searchHistory && !styles && !maps && !avoidedRoads && !navigationHistory)
        return finish(QCoreApplication::translate("PlaceBackup", "Select at least one category."));
    return writeArchive(files, favorites, smartFolders, profile, searchHistory, styles, maps, avoidedRoads, navigationHistory, destination);
}

bool LocalBackupExport::exportTracks(const QStringList &files, const QUrl &destination)
{
    if (files.isEmpty())
        return finish(QCoreApplication::translate("PlaceBackup", "Select tracks to export."));
    return writeArchive(files, false, false, false, false, false, false, false, false, destination);
}

struct LocalBackupExport::ArchiveStaging {
    LocalBackupExport &owner;
    const QTemporaryDir &staging;
    const QJsonObject &metadata;
    QJsonArray &items;
    QStringList &paths;
    QSet<QString> &mapPaths;

    bool writeSharedItems(const QJsonArray &entries, const QString &name,
                                      const QString &type, const QString &sizeError,
                                      const QString &writeError) {
        if (entries.isEmpty())
            return true;
        const auto data = QJsonDocument(QJsonObject{{"items", entries}}).toJson();
        if (data.size() > maxManifestBytes)
            return owner.finish(sizeError);
        QFile output(staging.filePath(name));
        if (!output.open(QIODevice::WriteOnly) || output.write(data) != data.size() || !output.flush())
            return owner.finish(writeError);
        items.append(QJsonObject{{"type", type}, {"file", name}});
        paths.append(name);
        return true;
    }

    // An engaged result means the synchronous completion callback already
    // ran. Return its value immediately, even if it returned true.
    std::optional<bool> stageNavigationHistory()
    {
        if (!owner.m_dependencies.navigationHistory || !owner.m_dependencies.navigationHistory->available())
            return owner.finish(QCoreApplication::translate("PlaceBackup", "Navigation history is not available."));
        if (!writeSharedItems(owner.m_dependencies.navigationHistory->backupEntries(), QStringLiteral("navigation_history.json"),
                              QStringLiteral("NAVIGATION_HISTORY"),
                              QCoreApplication::translate("PlaceBackup", "Navigation history exceeds the supported backup size."),
                              QCoreApplication::translate("PlaceBackup", "Could not prepare navigation history.")))
            return false;
        return std::nullopt;
    }

    std::optional<bool> stageAvoidedRoads()
    {
        if (!owner.m_dependencies.routePlanner)
            return owner.finish(QCoreApplication::translate("PlaceBackup", "Avoided roads are not available."));
        if (!writeSharedItems(owner.m_dependencies.routePlanner->avoidedRoadsForBackup(), QStringLiteral("avoid_roads.json"),
                              QStringLiteral("AVOID_ROADS"),
                              QCoreApplication::translate("PlaceBackup", "Avoided roads exceed the supported backup size."),
                              QCoreApplication::translate("PlaceBackup", "Could not prepare avoided roads.")))
            return false;
        return std::nullopt;
    }

    std::optional<bool> stageMaps()
    {
        if (owner.m_dependencies.mapDirectory.isEmpty() || QFileInfo(owner.m_dependencies.mapDirectory).isSymLink())
            return owner.finish(QCoreApplication::translate("PlaceBackup", "Offline maps are not available."));
        const QDir source(owner.m_dependencies.mapDirectory);
        for (const auto &name : source.entryList({QStringLiteral("*.obf")}, QDir::Files | QDir::NoSymLinks)) {
            QString subtype;
            QString prefix;
            switch (MapCatalog::fileType(name)) {
            case MapCatalog::Type::Standard: subtype = QStringLiteral("obf_map"); break;
            case MapCatalog::Type::Roads: subtype = QStringLiteral("road_map"); prefix = QStringLiteral("roads/"); break;
            case MapCatalog::Type::Contours: subtype = QStringLiteral("srtm_map"); prefix = QStringLiteral("srtm/"); break;
            case MapCatalog::Type::Wikipedia: subtype = QStringLiteral("wiki_map"); prefix = QStringLiteral("wiki/"); break;
            case MapCatalog::Type::Depth: subtype = QStringLiteral("nautical_depth"); prefix = QStringLiteral("nautical/"); break;
            case MapCatalog::Type::DepthContour: subtype = QStringLiteral("nautical_depth"); prefix = QStringLiteral("nautical/"); break;
            case MapCatalog::Type::Travel: subtype = QStringLiteral("travel"); prefix = QStringLiteral("travel/"); break;
            case MapCatalog::Type::StarMap: continue;
            case MapCatalog::Type::Font: continue;
            case MapCatalog::Type::Hillshade:
            case MapCatalog::Type::Slope:
            case MapCatalog::Type::Sqlite:
            case MapCatalog::Type::GeoTiff:
            case MapCatalog::Type::Gpx: continue;
            }
            const auto path = prefix + name;
            if (entryPath(path).isEmpty() || !MapCatalog::validMapFile(source.filePath(name))
                || !QDir().mkpath(QFileInfo(staging.filePath(path)).absolutePath())
                || !QFile::copy(source.filePath(name), staging.filePath(path)))
                return owner.finish(QCoreApplication::translate("PlaceBackup", "Could not prepare offline map %1.").arg(name));
            items.append(QJsonObject{{"type", QStringLiteral("FILE")}, {"subtype", subtype}, {"file", u'/' + path}});
            paths.append(path);
            mapPaths.insert(path);
        }
        return std::nullopt;
    }

    std::optional<bool> stageStyles()
    {
        if (owner.m_dependencies.styleDirectory.isEmpty())
            return owner.finish(QCoreApplication::translate("PlaceBackup", "Map styles are not available."));
        const QDir source(owner.m_dependencies.styleDirectory);
        const auto names = source.entryList({QStringLiteral("*.render.xml")}, QDir::Files | QDir::NoSymLinks);
        if (!names.isEmpty() && !QDir().mkpath(staging.filePath(QStringLiteral("rendering"))))
            return owner.finish(QCoreApplication::translate("PlaceBackup", "Could not prepare map styles."));
        for (const auto &name : names) {
            const auto path = QStringLiteral("rendering/") + name;
            if (entryPath(path).isEmpty() || QFileInfo(source.filePath(name)).size() > MapStyles::maxStyleBytes
                || !QFile::copy(source.filePath(name), staging.filePath(path)))
                return owner.finish(QCoreApplication::translate("PlaceBackup", "Could not prepare map style %1.").arg(name));
            items.append(QJsonObject{{"type", QStringLiteral("FILE")}, {"subtype", QStringLiteral("rendering_style")},
                                     {"file", u'/' + path}});
            paths.append(path);
        }
        return std::nullopt;
    }

    std::optional<bool> stageSearchHistory()
    {
        if (!owner.m_dependencies.searchHistory || !owner.m_dependencies.searchHistory->available())
            return owner.finish(QCoreApplication::translate("PlaceBackup", "Search history is not available."));
        if (!writeSharedItems(owner.m_dependencies.searchHistory->backupEntries(), QStringLiteral("search_history.json"),
                              QStringLiteral("SEARCH_HISTORY"),
                              QCoreApplication::translate("PlaceBackup", "Search history exceeds the supported backup size."),
                              QCoreApplication::translate("PlaceBackup", "Could not prepare search history.")))
            return false;
        return std::nullopt;
    }

    std::optional<bool> stageProfile()
    {
        if (!owner.m_dependencies.profiles)
            return owner.finish(QCoreApplication::translate("PlaceBackup", "App profiles are not available."));
        const auto profile = owner.m_dependencies.profiles->activeProfileForBackup();
        const auto item = ProfileArchive::manifestItem(profile);
        const auto data = QJsonDocument(profile.preferences).toJson();
        if (item.isEmpty() || data.size() > maxManifestBytes)
            return owner.finish(QCoreApplication::translate("PlaceBackup", "Could not prepare the app profile."));
        const auto name = item.value("file").toString();
        QFile output(staging.filePath(name));
        if (!output.open(QIODevice::WriteOnly) || output.write(data) != data.size() || !output.flush())
            return owner.finish(QCoreApplication::translate("PlaceBackup", "Could not prepare the app profile."));
        items.append(item);
        paths.append(name);
        return std::nullopt;
    }

    std::optional<bool> stageSmartFolders(bool includeSmartFolders)
    {
        auto *smartFolders = owner.m_dependencies.tracks.smartFolders();
        if (includeSmartFolders && !smartFolders->m_loaded)
            return owner.finish(smartFolders->error());
        const auto smart = includeSmartFolders ? smartFolders->backupEntries() : QJsonArray{};
        auto global = includeSmartFolders ? metadata.value(QStringLiteral("global")).toObject() : QJsonObject{};
        if (!smart.isEmpty()) {
            const auto inner = QJsonDocument(smart).toJson(QJsonDocument::Compact);
            global.insert(smartFolderPreference, QString::fromUtf8(inner));
        }
        if (!global.isEmpty()) {
            const auto settings = QJsonDocument(global).toJson(QJsonDocument::Compact);
            QFile output(staging.filePath(generalSettings));
            if (settings.size() > maxManifestBytes)
                return owner.finish(QCoreApplication::translate("PlaceBackup", "The smart folder settings exceed the supported backup size."));
            if (!output.open(QIODevice::WriteOnly) || output.write(settings) != settings.size() || !output.flush())
                return owner.finish(QCoreApplication::translate("PlaceBackup", "Could not prepare the smart folder settings."));
            paths.append(generalSettings);
            items.append(QJsonObject{{QStringLiteral("type"), QStringLiteral("GLOBAL")},
                                     {QStringLiteral("file"), generalSettings}});
        }
        return std::nullopt;
    }

    std::optional<bool> stageFavorites(bool favorites)
    {
        const auto groups = favorites ? owner.m_dependencies.favorites.groups() : QStringList{};
        QSet<QString> favoritePaths;
        int alternative = 0;
        for (const auto &group : groups) {
            auto name = BackupNaming::favoriteGroupFilename(group);
            // The GPX stores the original category, even when two names encode alike.
            while (entryPath(name).isEmpty() || QFile::encodeName(name).size() > 255 || favoritePaths.contains(name))
                name = QStringLiteral("favorites-export-%1.gpx").arg(++alternative);
            if (!owner.m_dependencies.favorites.exportGroupGpx(group, staging.filePath(name)))
                return owner.finish(owner.m_dependencies.favorites.error());
            favoritePaths.insert(name);
            paths.append(name);
            items.append(QJsonObject{{QStringLiteral("type"), favoritesType}, {QStringLiteral("file"), name}});
        }
        return std::nullopt;
    }

    std::optional<bool> stageTracks(const QStringList &files)
    {
        if (!QDir(staging.path()).mkdir(tracksPrefix.chopped(1)))
            return owner.finish(QCoreApplication::translate("PlaceBackup", "Could not prepare the backup."));
        QSet<QString> remaining(files.cbegin(), files.cend());
        for (int row = 0; row < owner.m_dependencies.tracks.rowCount() && !remaining.isEmpty(); ++row) {
            const auto name = owner.m_dependencies.tracks.fileName(row);
            if (!remaining.remove(name))
                continue;
            const auto path = tracksPrefix + name;
            if (entryPath(path).isEmpty())
                return owner.finish(QCoreApplication::translate("PlaceBackup", "Could not back up track %1: unsupported filename.").arg(name));
            if (!QDir().mkpath(QFileInfo(staging.filePath(path)).absolutePath()))
                return owner.finish(QCoreApplication::translate("PlaceBackup", "Could not prepare the backup."));
            if (!owner.m_dependencies.tracks.exportBackupGpx(name, QUrl::fromLocalFile(staging.filePath(path))))
                return owner.finish(owner.m_dependencies.tracks.error());
            const auto appearance = owner.m_dependencies.tracks.appearance(row);
            const auto stored = metadata.value(QStringLiteral("tracks")).toObject().value(name).toObject();
            auto item = stored.value(QStringLiteral("sha256")).toString() == BackupMetadata::fileDigest(staging.filePath(path))
                ? stored.value(QStringLiteral("item")).toObject() : QJsonObject{};
            item.insert(QStringLiteral("type"), QStringLiteral("GPX"));
            item.insert(QStringLiteral("file"), u'/' + path);
            item.insert(QStringLiteral("subtype"), QStringLiteral("gpx"));
            for (const auto &key : {QStringLiteral("color"), QStringLiteral("width")}) {
                if (appearance.contains(key))
                    item.insert(key, appearance.value(key).toString());
            }
            items.append(item);
            paths.append(path);
        }
        if (!remaining.isEmpty())
            return owner.finish(QCoreApplication::translate("PlaceBackup", "Some of the selected tracks are no longer available."));
        return std::nullopt;
    }
};

bool LocalBackupExport::writeArchive(const QStringList &files, bool favorites, bool includeSmartFolders,
                               bool includeProfile, bool includeSearchHistory, bool includeStyles, bool includeMaps, bool includeAvoidedRoads, bool includeNavigationHistory, const QUrl &destination)
{
    if (!destination.isLocalFile() || !destination.fileName().endsWith(QStringLiteral(".osf"), Qt::CaseInsensitive))
        return finish(QCoreApplication::translate("PlaceBackup", "Choose a local .osf backup file."));
    const QTemporaryDir staging;
    if (!staging.isValid())
        return finish(QCoreApplication::translate("PlaceBackup", "Could not prepare the backup."));

    QJsonArray items;
    QStringList paths;
    QJsonObject metadata;
    if (!BackupMetadata::read(m_dependencies.metadataFile, metadata, true, maxManifestBytes))
        return finish(QCoreApplication::translate("PlaceBackup", "Could not read preserved backup metadata."));
    QSet<QString> mapPaths;
    ArchiveStaging archive{*this, staging, metadata, items, paths, mapPaths};
    if (const auto completed = includeNavigationHistory ? archive.stageNavigationHistory() : std::nullopt)
        return *completed;
    if (const auto completed = includeAvoidedRoads ? archive.stageAvoidedRoads() : std::nullopt)
        return *completed;
    if (const auto completed = includeMaps ? archive.stageMaps() : std::nullopt)
        return *completed;
    if (const auto completed = includeStyles ? archive.stageStyles() : std::nullopt)
        return *completed;
    if (const auto completed = includeSearchHistory ? archive.stageSearchHistory() : std::nullopt)
        return *completed;
    if (const auto completed = includeProfile ? archive.stageProfile() : std::nullopt)
        return *completed;
    if (const auto completed = archive.stageSmartFolders(includeSmartFolders))
        return *completed;
    if (const auto completed = archive.stageFavorites(favorites))
        return *completed;
    if (const auto completed = archive.stageTracks(files))
        return *completed;
    if (items.isEmpty())
        return finish(QCoreApplication::translate("PlaceBackup", "There are no favorites, tracks or smart folders to back up."));

    const QJsonObject manifest{{QStringLiteral("version"), manifestVersion}, {QStringLiteral("items"), items}};
    auto json = QJsonDocument(manifest).toJson();
    qint64 totalBytes = 0;
    for (const auto &path : paths) {
        const auto bytes = QFileInfo(staging.filePath(path)).size();
        if (bytes <= 0 || (!mapPaths.contains(path) && bytes > maxGpxBytes) || bytes > maxBackupBytes - totalBytes)
            return finish(QCoreApplication::translate("PlaceBackup", "The backup exceeds the supported archive size."));
        totalBytes += bytes;
    }
    if (json.size() > maxManifestBytes || paths.size() + 1 > maxEntries)
        return finish(QCoreApplication::translate("PlaceBackup", "The backup contains too many items."));
    QBuffer manifestInput(&json);
    manifestInput.open(QIODevice::ReadOnly);
    QSaveFile output(destination.toLocalFile());
    const auto writeError = QCoreApplication::translate("PlaceBackup", "Could not write the backup file.");
    if (!output.open(QIODevice::WriteOnly))
        return finish(writeError);
    auto writer = openZipWriter(output);
    if (!writer || !writeEntry(writer.get(), manifestName, manifestInput))
        return finish(writeError);
    for (const auto &path : paths) {
        QFile input(staging.filePath(path));
        if (!input.open(QIODevice::ReadOnly) || !writeEntry(writer.get(), path, input))
            return finish(writeError);
    }
    if (archive_write_close(writer.get()) != ARCHIVE_OK || !output.commit())
        return finish(writeError);
    return finish({}, QCoreApplication::translate("PlaceBackup", "Backup saved."));
}
