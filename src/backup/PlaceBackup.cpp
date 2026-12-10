#include <OsmAndCore/QtExtensions.h>

#include "PlaceBackup.h"

#include "settings/ApplicationProfiles.h"
#include "CloudGpx.h"
#include "places/Favorites.h"
#include "map/MapStyles.h"
#include "offline-maps/MapCatalog.h"
#include "OsfArchive.h"
#include "search/SearchHistory.h"
#include "routing/RoutePlanner.h"
#include "tracks/Tracks.h"

#include <OsmAndCore/GpxDocument.h>
#include <archive.h>
#include <archive_entry.h>

#include <QBuffer>
#include <QColor>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QSet>
#include <QTemporaryDir>
#include <QTemporaryFile>

#include <algorithm>
#include <utility>

namespace {
using namespace OsfArchive;
constexpr qint64 maxGpxBytes = 128 * 1024 * 1024;
constexpr qint64 maxBackupBytes = 1024 * 1024 * 1024;
const auto favoritesType = QStringLiteral("FAVOURITES");
const auto tracksPrefix = QStringLiteral("tracks/");
const auto generalSettings = QStringLiteral("general_settings.json");
const auto smartFolderPreference = QStringLiteral("track_filters_settings_pref");
using Gpx = OsmAnd::GpxDocument;

QString favoriteGroupFilename(const QString &group)
{
    if (group.isEmpty())
        return QStringLiteral("favorites.gpx");
    auto encoded = group;
    if (encoded.contains(u'/'))
        encoded.replace(u'/', QStringLiteral("_%_"));
    else
        encoded.replace(u':', QStringLiteral("_-_"));
    return QStringLiteral("favorites-%1.gpx").arg(encoded);
}

struct BackupEntry {
    enum Kind { Favorite, Track, GlobalSettings, SearchHistory, NavigationHistory, Style, Map, AvoidRoads };
    Kind kind;
    QString path;
    QString stagedPath;
    QString color;
    QString width;
    QJsonObject metadata;
};

bool readMetadata(const QString &path, QJsonObject &metadata)
{
    if (path.isEmpty() || !QFileInfo::exists(path))
        return true;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxManifestBytes)
        return false;
    const auto json = QJsonDocument::fromJson(file.readAll());
    if (!json.isObject())
        return false;
    metadata = json.object();
    return true;
}

bool writeMetadata(const QString &path, const QJsonObject &metadata)
{
    if (path.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    const auto data = QJsonDocument(metadata).toJson(QJsonDocument::Compact);
    if (data.size() > maxManifestBytes)
        return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

QString fileDigest(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return hash.addData(&file) ? QString::fromLatin1(hash.result().toHex()) : QString();
}

bool installResource(const QString &source, const QString &target)
{
    QTemporaryFile temporary(QFileInfo(target).absolutePath() + QStringLiteral("/.osf-resource-XXXXXX"));
    if (!temporary.open())
        return false;
    QFile input(source);
    if (!input.open(QIODevice::ReadOnly))
        return false;
    while (!input.atEnd()) {
        const auto bytes = input.read(1024 * 1024);
        if (bytes.isEmpty() || temporary.write(bytes) != bytes.size())
            return false;
    }
    if (!temporary.flush())
        return false;
    temporary.close();
    if (!temporary.rename(target))
        return false;
    temporary.setAutoRemove(false);
    return true;
}

bool stageEntries(const QString &path, const QTemporaryDir &staging, QList<BackupEntry> &entries)
{
    auto reader = openZip(path);
    if (!reader)
        return false;
    QHash<QString, qsizetype> pending;
    for (qsizetype index = 0; index < entries.size(); ++index)
        pending.insert(entries.at(index).path, index);
    QSet<QString> extracted;
    archive_entry *header = nullptr;
    int status;
    qsizetype count = 0;
    qint64 remaining = maxBackupBytes;
    while ((status = archive_read_next_header(reader.get(), &header)) == ARCHIVE_OK) {
        if (++count > maxEntries)
            return false;
        const auto name = zipEntryPath(header);
        if (name == manifestName) {
            if (extracted.contains(name))
                return false;
            extracted.insert(name);
        }
        const auto index = pending.constFind(name);
        if (index == pending.cend())
            continue;
        const auto size = archive_entry_size(header);
        auto &entry = entries[index.value()];
        const auto limit = entry.kind == BackupEntry::Map ? maxBackupBytes : entry.kind == BackupEntry::Style ? MapStyles::maxStyleBytes
            : (entry.kind == BackupEntry::GlobalSettings || entry.kind == BackupEntry::SearchHistory || entry.kind == BackupEntry::NavigationHistory || entry.kind == BackupEntry::AvoidRoads)
            ? maxManifestBytes : maxGpxBytes;
        if (!regularFile(header) || extracted.contains(name) || size <= 0
            || size > limit || size > remaining)
            return false;
        const QDir folder(staging.filePath(QString::number(index.value())));
        if (!QDir().mkpath(folder.path()))
            return false;
        // Use the entry's basename only, in a per-item directory owned by us.
        entry.stagedPath = folder.filePath(QFileInfo(name).fileName());
        QFile file(entry.stagedPath);
        if (!file.open(QIODevice::WriteOnly) || !extract(reader.get(), file, size) || file.size() != size)
            return false;
        extracted.insert(name);
        remaining -= size;
    }
    if (status != ARCHIVE_EOF || !extracted.contains(manifestName))
        return false;
    return std::all_of(entries.cbegin(), entries.cend(), [](const BackupEntry &entry) {
        return !entry.stagedPath.isEmpty();
    });
}

}

PlaceBackup::PlaceBackup(Favorites &favorites, Tracks &tracks, ApplicationProfiles *profiles)
    : m_favorites(favorites), m_tracks(tracks), m_profiles(profiles)
{
    connect(&m_favorites, &Favorites::locationsChanged, this, &PlaceBackup::cloudItemsChanged);
    connect(&m_tracks, &Tracks::rowsInserted, this, &PlaceBackup::cloudItemsChanged);
    connect(&m_tracks, &Tracks::rowsRemoved, this, &PlaceBackup::cloudItemsChanged);
    connect(&m_tracks, &Tracks::modelReset, this, &PlaceBackup::cloudItemsChanged);
    connect(&m_tracks, &Tracks::tracksRelocated, this, &PlaceBackup::cloudItemsChanged);
    connect(&m_tracks, &Tracks::backupSettingsChanged, this, [this] {
        if (!m_importingCloudTrackSettings)
            emit cloudItemsChanged();
    });
}

bool PlaceBackup::recoverResources(const QString &journal, const QString &mapDirectory, const QString &styleDirectory)
{
    if (QFileInfo(journal).isSymLink())
        return false;
    if (!QFileInfo::exists(journal))
        return true;
    QJsonObject data;
    if (!readMetadata(journal, data) || data.value(QStringLiteral("version")).toInt() != 1
        || !data.value(QStringLiteral("resources")).isArray())
        return false;
    for (const auto &value : data.value(QStringLiteral("resources")).toArray()) {
        const auto item = value.toObject();
        const auto kind = item.value(QStringLiteral("kind")).toString();
        const auto name = item.value(QStringLiteral("name")).toString();
        const auto digest = item.value(QStringLiteral("sha256")).toString();
        const auto dir = kind == u"map" ? mapDirectory : kind == u"style" ? styleDirectory : QString();
        if (dir.isEmpty() || QFileInfo(dir).isSymLink() || name.isEmpty() || name == u"." || name == u".."
            || name.contains(u'/') || name.contains(u'\\') || digest.size() != 64)
            return false;
        const QFileInfo target(QDir(dir).filePath(name));
        if (target.isSymLink() || (target.exists() && (!target.isFile() || fileDigest(target.filePath()) != digest)))
            return false;
    }
    for (const auto &value : data.value(QStringLiteral("resources")).toArray()) {
        const auto item = value.toObject();
        const auto dir = item.value(QStringLiteral("kind")).toString() == u"map" ? mapDirectory : styleDirectory;
        const auto path = QDir(dir).filePath(item.value(QStringLiteral("name")).toString());
        if (QFileInfo::exists(path) && !QFile::remove(path))
            return false;
    }
    return QFile::remove(journal);
}

QVariantList PlaceBackup::cloudItems() const
{
    QVariantList items;
    if (m_profiles) {
        const auto profile = m_profiles->activeProfileForBackup();
        if (!ProfileArchive::manifestItem(profile).isEmpty())
            items.append(QVariantMap{{"type", QStringLiteral("PROFILE")}, {"key", profile.id},
                                     {"label", tr("Active profile: %1").arg(profile.name.isEmpty() ? profile.id : profile.name)}});
    }
    if (m_searchHistory && m_searchHistory->available() && !m_searchHistory->backupEntries().isEmpty())
        items.append(QVariantMap{{"type", QStringLiteral("SEARCH_HISTORY")}, {"key", QStringLiteral("search_history.json")},
                                 {"label", tr("Search history")}});
    if (m_navigationHistory && m_navigationHistory->available() && !m_navigationHistory->backupEntries().isEmpty())
        items.append(QVariantMap{{"type", QStringLiteral("NAVIGATION_HISTORY")}, {"key", QStringLiteral("navigation_history.json")},
                                 {"label", tr("Navigation history")}});
    for (const auto &group : m_favorites.groups()) {
        items.append(QVariantMap{{"type", favoritesType}, {"key", group},
                                 {"label", group.isEmpty() ? tr("Favorites (default group)") : tr("Favorites: %1").arg(group)}});
    }
    for (int row = 0; row < m_tracks.rowCount(); ++row) {
        const auto file = m_tracks.fileName(row);
        items.append(QVariantMap{{"type", QStringLiteral("GPX")}, {"key", file}, {"label", tr("Track: %1").arg(file)}});
    }
    return items;
}

void PlaceBackup::setSearchHistory(SearchHistory *history)
{
    if (m_searchHistory)
        disconnect(m_searchHistory, nullptr, this, nullptr);
    m_searchHistory = history;
    if (history)
        connect(history, &QAbstractItemModel::modelReset, this, &PlaceBackup::cloudItemsChanged);
    emit cloudItemsChanged();
}

void PlaceBackup::setNavigationHistory(SearchHistory *history)
{
    if (m_navigationHistory)
        disconnect(m_navigationHistory, nullptr, this, nullptr);
    m_navigationHistory = history;
    if (history)
        connect(history, &QAbstractItemModel::modelReset, this, &PlaceBackup::cloudItemsChanged);
    emit cloudItemsChanged();
}

bool PlaceBackup::importCloudHistory(const QByteArray &data, bool navigation)
{
    const auto json = QJsonDocument::fromJson(data);
    auto *history = navigation ? m_navigationHistory : m_searchHistory;
    if (!history || !history->available())
        return finish(navigation ? tr("Navigation history is not available.") : tr("Search history is not available."));
    if (!json.isObject())
        return finish(tr("The backup contains invalid history."));
    if (!json.object().contains(QStringLiteral("items")))
        return finish({});
    if (!json.object().value(QStringLiteral("items")).isArray())
        return finish(tr("The backup contains invalid history."));
    const auto entries = json.object().value(QStringLiteral("items")).toArray();
    if (!history->importBackup(entries, true) || !history->importBackup(entries))
        return finish(tr("Could not import history."));
    return finish({});
}

bool PlaceBackup::replaceCloudFavorites(const QByteArray &data, const QString &group)
{
    const QTemporaryDir directory;
    if (!directory.isValid())
        return finish(tr("Could not prepare the cloud download."));
    const auto path = directory.filePath(QStringLiteral("favorites.gpx"));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.flush())
        return finish(tr("Could not stage the cloud download."));
    file.close();
    const auto document = Gpx::loadFrom(path);
    emit cloudFavoritesStaged();
    if (!m_favorites.replaceCloudGroup(document, group))
        return finish(m_favorites.error());
    return finish({});
}

PlaceBackup::CloudItem PlaceBackup::prepareCloudItem(const QString &type, const QString &key)
{
    CloudItem item;
    item.type = type;
    if (type == u"PROFILE") {
        if (!m_profiles) {
            finish(tr("App profiles are not available."));
            return {};
        }
        const auto profile = m_profiles->activeProfileForBackup();
        const auto metadata = ProfileArchive::manifestItem(profile);
        if (profile.id != key || metadata.isEmpty()) {
            finish(tr("The selected profile is no longer available."));
            return {};
        }
        item.name = metadata.value(QStringLiteral("file")).toString();
        item.data = QJsonDocument(profile.preferences).toJson();
        item.info = QJsonDocument(metadata).toJson(QJsonDocument::Compact);
        // manifestItem validates the ID and constructs a single profile_<id>.json
        // basename; the GPX path validator intentionally accepts only .gpx files.
        if (item.data.size() > CloudGpx::downloadLimit
            || item.info.size() > CloudGpx::downloadLimit) {
            finish(tr("The profile exceeds the supported cloud backup size."));
            return {};
        }
        finish({});
        return item;
    }
    const bool navigation = type == u"NAVIGATION_HISTORY" && key == u"navigation_history.json";
    if ((type == u"SEARCH_HISTORY" && key == u"search_history.json") || navigation) {
        auto *history = navigation ? m_navigationHistory : m_searchHistory;
        if (!history || !history->available()) {
            finish(navigation ? tr("Navigation history is not available.") : tr("Search history is not available."));
            return {};
        }
        const auto entries = history->backupEntries();
        if (entries.isEmpty()) {
            finish(navigation ? tr("Navigation history is empty.") : tr("Search history is empty."));
            return {};
        }
        item.name = key;
        for (const auto &entry : entries)
            item.modified = std::max(item.modified, entry.toObject().value(QStringLiteral("lastAccessedTime")).toVariant().toLongLong());
        item.data = QJsonDocument(QJsonObject{{QStringLiteral("items"), entries}}).toJson();
        if (item.data.size() > CloudGpx::downloadLimit) {
            finish(tr("History exceeds the supported cloud backup size."));
            return {};
        }
        finish({});
        return item;
    }
    const QTemporaryDir staging;
    if (!staging.isValid()) {
        finish(tr("Could not prepare the backup."));
        return {};
    }
    const auto path = staging.filePath(QStringLiteral("backup.gpx"));
    QString exportError;
    if (type == favoritesType) {
        item.name = favoriteGroupFilename(key);
        for (const auto &other : m_favorites.groups()) {
            if (other != key && favoriteGroupFilename(other) == item.name) {
                finish(tr("Favorites groups %1 and %2 map to the same cloud filename. Rename one group before backing up.")
                           .arg(key, other));
                return {};
            }
        }
        item.modified = m_favorites.modifiedTime();
        if (CloudGpx::validPath(item.name) && !m_favorites.exportGroupGpx(key, path))
            exportError = m_favorites.error();
    } else if (type == u"GPX") {
        item.name = key;
        const auto row = m_tracks.rowForFile(key);
        if (row < 0) {
            finish(tr("The selected track is no longer available."));
            return {};
        }
        item.modified = m_tracks.data(m_tracks.index(row), Tracks::Modified).toLongLong();
        if (CloudGpx::validPath(item.name) && !m_tracks.exportBackupGpx(key, QUrl::fromLocalFile(path)))
            exportError = m_tracks.error();
        const auto appearance = m_tracks.appearance(row);
        const auto split = m_tracks.splitOptions(row);
        if (!appearance.isEmpty() || !split.isEmpty()) {
            QJsonObject metadata{{"type", QStringLiteral("GPX")}, {"file", u'/' + tracksPrefix + key},
                                 {"subtype", QStringLiteral("gpx")}};
            for (const auto &field : {QStringLiteral("color"), QStringLiteral("width")}) {
                if (appearance.contains(field))
                    metadata.insert(field, appearance.value(field).toString());
            }
            if (!split.isEmpty()) {
                metadata.insert(QStringLiteral("split_type"), split.value(QStringLiteral("type")).toString());
                metadata.insert(QStringLiteral("split_interval"), split.value(QStringLiteral("interval")).toDouble());
            }
            if (metadata.size() > 3)
                item.info = QJsonDocument(metadata).toJson(QJsonDocument::Compact);
        }
    }
    if (!CloudGpx::validPath(item.name)) {
        finish(tr("This item has a filename that cannot be backed up to the cloud."));
        return {};
    }
    if (!exportError.isEmpty()) {
        finish(exportError);
        return {};
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > CloudGpx::downloadLimit) {
        finish(tr("The GPX file could not be read or exceeds the supported cloud backup size."));
        return {};
    }
    item.data = file.read(CloudGpx::downloadLimit + 1);
    if (item.data.size() > CloudGpx::downloadLimit || item.data.size() != file.size()) {
        finish(tr("Could not read the entire GPX file for backup."));
        return {};
    }
    finish({});
    return item;
}

bool PlaceBackup::exportArchive(const QUrl &destination)
{
    return exportSelected(destination, true, true, true);
}

bool PlaceBackup::exportSelected(const QUrl &destination, bool favorites, bool tracks, bool smartFolders, bool profile, bool searchHistory, bool styles, bool maps, bool avoidedRoads, bool navigationHistory)
{
    QStringList files;
    if (tracks) {
        for (int row = 0; row < m_tracks.rowCount(); ++row)
            files.append(m_tracks.fileName(row));
    }
    if (!favorites && !tracks && !smartFolders && !profile && !searchHistory && !styles && !maps && !avoidedRoads && !navigationHistory)
        return finish(tr("Select at least one category."));
    return writeArchive(files, favorites, smartFolders, profile, searchHistory, styles, maps, avoidedRoads, navigationHistory, destination);
}

bool PlaceBackup::exportTracks(const QStringList &files, const QUrl &destination)
{
    if (files.isEmpty())
        return finish(tr("Select tracks to export."));
    return writeArchive(files, false, false, false, false, false, false, false, false, destination);
}

bool PlaceBackup::writeArchive(const QStringList &files, bool favorites, bool includeSmartFolders,
                               bool includeProfile, bool includeSearchHistory, bool includeStyles, bool includeMaps, bool includeAvoidedRoads, bool includeNavigationHistory, const QUrl &destination)
{
    if (!destination.isLocalFile() || !destination.fileName().endsWith(QStringLiteral(".osf"), Qt::CaseInsensitive))
        return finish(tr("Choose a local .osf backup file."));
    const QTemporaryDir staging;
    if (!staging.isValid())
        return finish(tr("Could not prepare the backup."));

    QJsonArray items;
    QStringList paths;
    QJsonObject metadata;
    if (!readMetadata(m_metadataFile, metadata))
        return finish(tr("Could not read preserved backup metadata."));
    QSet<QString> mapPaths;
    if (includeNavigationHistory) {
        if (!m_navigationHistory || !m_navigationHistory->available())
            return finish(tr("Navigation history is not available."));
        const auto history = m_navigationHistory->backupEntries();
        if (!history.isEmpty()) {
            const auto data = QJsonDocument(QJsonObject{{"items", history}}).toJson();
            if (data.size() > maxManifestBytes)
                return finish(tr("Navigation history exceeds the supported backup size."));
            const auto name = QStringLiteral("navigation_history.json");
            QFile output(staging.filePath(name));
            if (!output.open(QIODevice::WriteOnly) || output.write(data) != data.size() || !output.flush())
                return finish(tr("Could not prepare navigation history."));
            items.append(QJsonObject{{"type", QStringLiteral("NAVIGATION_HISTORY")}, {"file", name}});
            paths.append(name);
        }
    }
    if (includeAvoidedRoads) {
        if (!m_routePlanner)
            return finish(tr("Avoided roads are not available."));
        const auto roads = m_routePlanner->avoidedRoadsForBackup();
        if (!roads.isEmpty()) {
            const auto data = QJsonDocument(QJsonObject{{"items", roads}}).toJson();
            if (data.size() > maxManifestBytes)
                return finish(tr("Avoided roads exceed the supported backup size."));
            const auto name = QStringLiteral("avoid_roads.json");
            QFile output(staging.filePath(name));
            if (!output.open(QIODevice::WriteOnly) || output.write(data) != data.size() || !output.flush())
                return finish(tr("Could not prepare avoided roads."));
            items.append(QJsonObject{{"type", QStringLiteral("AVOID_ROADS")}, {"file", name}});
            paths.append(name);
        }
    }
    if (includeMaps) {
        if (m_mapDirectory.isEmpty() || QFileInfo(m_mapDirectory).isSymLink())
            return finish(tr("Offline maps are not available."));
        const QDir source(m_mapDirectory);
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
                return finish(tr("Could not prepare offline map %1.").arg(name));
            items.append(QJsonObject{{"type", QStringLiteral("FILE")}, {"subtype", subtype}, {"file", u'/' + path}});
            paths.append(path);
            mapPaths.insert(path);
        }
    }
    if (includeStyles) {
        if (m_styleDirectory.isEmpty())
            return finish(tr("Map styles are not available."));
        const QDir source(m_styleDirectory);
        const auto names = source.entryList({QStringLiteral("*.render.xml")}, QDir::Files | QDir::NoSymLinks);
        if (!names.isEmpty() && !QDir().mkpath(staging.filePath(QStringLiteral("rendering"))))
            return finish(tr("Could not prepare map styles."));
        for (const auto &name : names) {
            const auto path = QStringLiteral("rendering/") + name;
            if (entryPath(path).isEmpty() || QFileInfo(source.filePath(name)).size() > MapStyles::maxStyleBytes
                || !QFile::copy(source.filePath(name), staging.filePath(path)))
                return finish(tr("Could not prepare map style %1.").arg(name));
            items.append(QJsonObject{{"type", QStringLiteral("FILE")}, {"subtype", QStringLiteral("rendering_style")},
                                     {"file", u'/' + path}});
            paths.append(path);
        }
    }
    if (includeSearchHistory) {
        if (!m_searchHistory || !m_searchHistory->available())
            return finish(tr("Search history is not available."));
        const auto history = m_searchHistory->backupEntries();
        if (!history.isEmpty()) {
            const auto data = QJsonDocument(QJsonObject{{"items", history}}).toJson();
            if (data.size() > maxManifestBytes)
                return finish(tr("Search history exceeds the supported backup size."));
            const auto name = QStringLiteral("search_history.json");
            QFile output(staging.filePath(name));
            if (!output.open(QIODevice::WriteOnly) || output.write(data) != data.size() || !output.flush())
                return finish(tr("Could not prepare search history."));
            items.append(QJsonObject{{"type", QStringLiteral("SEARCH_HISTORY")}, {"file", name}});
            paths.append(name);
        }
    }
    if (includeProfile) {
        if (!m_profiles)
            return finish(tr("App profiles are not available."));
        const auto profile = m_profiles->activeProfileForBackup();
        const auto item = ProfileArchive::manifestItem(profile);
        const auto data = QJsonDocument(profile.preferences).toJson();
        if (item.isEmpty() || data.size() > maxManifestBytes)
            return finish(tr("Could not prepare the app profile."));
        const auto name = item.value("file").toString();
        QFile output(staging.filePath(name));
        if (!output.open(QIODevice::WriteOnly) || output.write(data) != data.size() || !output.flush())
            return finish(tr("Could not prepare the app profile."));
        items.append(item);
        paths.append(name);
    }
    auto *smartFolders = m_tracks.smartFolders();
    if (includeSmartFolders && !smartFolders->m_loaded)
        return finish(smartFolders->error());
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
            return finish(tr("The smart folder settings exceed the supported backup size."));
        if (!output.open(QIODevice::WriteOnly) || output.write(settings) != settings.size() || !output.flush())
            return finish(tr("Could not prepare the smart folder settings."));
        paths.append(generalSettings);
        items.append(QJsonObject{{QStringLiteral("type"), QStringLiteral("GLOBAL")},
                                 {QStringLiteral("file"), generalSettings}});
    }
    const auto groups = favorites ? m_favorites.groups() : QStringList{};
    QSet<QString> favoritePaths;
    int alternative = 0;
    for (const auto &group : groups) {
        auto name = favoriteGroupFilename(group);
        // The GPX stores the original category, even when two names encode alike.
        while (entryPath(name).isEmpty() || QFile::encodeName(name).size() > 255 || favoritePaths.contains(name))
            name = QStringLiteral("favorites-export-%1.gpx").arg(++alternative);
        if (!m_favorites.exportGroupGpx(group, staging.filePath(name)))
            return finish(m_favorites.error());
        favoritePaths.insert(name);
        paths.append(name);
        items.append(QJsonObject{{QStringLiteral("type"), favoritesType}, {QStringLiteral("file"), name}});
    }
    if (!QDir(staging.path()).mkdir(tracksPrefix.chopped(1)))
        return finish(tr("Could not prepare the backup."));
    QSet<QString> remaining(files.cbegin(), files.cend());
    for (int row = 0; row < m_tracks.rowCount() && !remaining.isEmpty(); ++row) {
        const auto name = m_tracks.fileName(row);
        if (!remaining.remove(name))
            continue;
        const auto path = tracksPrefix + name;
        if (entryPath(path).isEmpty())
            return finish(tr("Could not back up track %1: unsupported filename.").arg(name));
        if (!QDir().mkpath(QFileInfo(staging.filePath(path)).absolutePath()))
            return finish(tr("Could not prepare the backup."));
        if (!m_tracks.exportBackupGpx(name, QUrl::fromLocalFile(staging.filePath(path))))
            return finish(m_tracks.error());
        const auto appearance = m_tracks.appearance(row);
        const auto stored = metadata.value(QStringLiteral("tracks")).toObject().value(name).toObject();
        auto item = stored.value(QStringLiteral("sha256")).toString() == fileDigest(staging.filePath(path))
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
        return finish(tr("Some of the selected tracks are no longer available."));
    if (items.isEmpty())
        return finish(tr("There are no favorites, tracks or smart folders to back up."));

    const QJsonObject manifest{{QStringLiteral("version"), manifestVersion}, {QStringLiteral("items"), items}};
    auto json = QJsonDocument(manifest).toJson();
    qint64 totalBytes = 0;
    for (const auto &path : paths) {
        const auto bytes = QFileInfo(staging.filePath(path)).size();
        if (bytes <= 0 || (!mapPaths.contains(path) && bytes > maxGpxBytes) || bytes > maxBackupBytes - totalBytes)
            return finish(tr("The backup exceeds the supported archive size."));
        totalBytes += bytes;
    }
    if (json.size() > maxManifestBytes || paths.size() + 1 > maxEntries)
        return finish(tr("The backup contains too many items."));
    QBuffer manifestInput(&json);
    manifestInput.open(QIODevice::ReadOnly);
    QSaveFile output(destination.toLocalFile());
    const auto writeError = tr("Could not write the backup file.");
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
    return finish({}, tr("Backup saved."));
}

bool PlaceBackup::applyTrackAppearance(int row, const QString &color, const QString &width)
{
    const auto parsedColor = QColor::fromString(color);
    const bool supportedWidth = !width.isEmpty() && Tracks::isValidWidth(width);
    if (!parsedColor.isValid() && !supportedWidth)
        return true;
    return m_tracks.setAppearance(row,
        parsedColor.isValid() ? parsedColor.name(QColor::HexArgb) : QString(), supportedWidth ? width : QString());
}

bool PlaceBackup::importCloudGpx(const QString &path, bool favorites, const QString &folder,
                                const CloudGpx::Appearance &appearance, bool &appearanceSaved,
                                qint64 sourceTime, bool &timeSaved)
{
    if (favorites) {
        const auto document = Gpx::loadFrom(path);
        if (!document || (document->points.isEmpty() && document->pointsGroups.isEmpty()))
            return finish(tr("The cloud file contains no valid favorites."));
        if (!m_favorites.importBackup({document}))
            return finish(m_favorites.error());
    } else {
        if (!Tracks::canImportGpx(path))
            return finish(tr("The cloud file contains no valid track geometry or waypoints."));
        QStringList created;
        QString importedFile;
        if (!m_tracks.ensureFolder(folder, created)
            || !m_tracks.importGpxWithSourceTime(QUrl::fromLocalFile(path), folder, sourceTime, timeSaved, &importedFile)) {
            const auto error = m_tracks.error();
            for (auto it = created.crbegin(); it != created.crend(); ++it)
                m_tracks.removeEmptyFolder(*it);
            return finish(error);
        }
        const QScopedValueRollback<bool> importing(m_importingCloudTrackSettings, true);
        const auto row = m_tracks.rowForFile(importedFile);
        appearanceSaved = applyTrackAppearance(row, appearance.color, appearance.width);
        if (appearance.split) {
            const auto &split = *appearance.split;
            const bool splitSaved = m_tracks.setSplitOptions(row, split.type, split.interval);
            appearanceSaved = appearanceSaved && splitSaved;
        }
    }
    return finish({}, tr("Restored a local copy from OsmAnd Cloud."));
}

bool PlaceBackup::importArchive(const QUrl &source)
{
    return importSelected(source, true, true, true);
}

bool PlaceBackup::isImportFileName(const QString &name)
{
    return name.endsWith(QLatin1String(".osf"), Qt::CaseInsensitive)
        || name.endsWith(QLatin1String(".osf.zip"), Qt::CaseInsensitive);
}

bool PlaceBackup::importSelected(const QUrl &source, bool includeFavorites, bool includeTracks,
                                 bool includeSmartFolders, bool includeProfiles, bool includeSearchHistory, bool includeStyles, bool includeMaps, bool includeAvoidedRoads, bool includeNavigationHistory)
{
    if (!includeFavorites && !includeTracks && !includeSmartFolders && !includeProfiles && !includeSearchHistory && !includeStyles && !includeMaps && !includeAvoidedRoads && !includeNavigationHistory)
        return finish(tr("Select at least one category."));
    if (!source.isLocalFile() || !isImportFileName(source.fileName()))
        return finish(tr("Choose a local .osf or .osf.zip backup file."));
    if (!m_metadataFile.isEmpty() && QFileInfo::exists(m_metadataFile + QStringLiteral(".restore")))
        return finish(tr("An interrupted resource restore requires recovery."));
    const auto path = source.toLocalFile();
    const auto manifest = readManifest(path);
    const auto version = manifest.value(QStringLiteral("version")).toInt(-1);
    const auto items = manifest.value(QStringLiteral("items")).toArray();
    if (items.isEmpty() || items.size() >= maxEntries
        || (manifest.contains(QStringLiteral("version")) && (version < 1 || version > manifestVersion)))
        return finish(tr("This is not a supported OsmAnd backup."));

    QList<ProfileArchive::Profile> profiles;
    if (includeProfiles) {
        if (!m_profiles)
            return finish(tr("App profiles are not available."));
        for (const auto &item : items) {
            const auto entry = item.toObject();
            const auto owner = entry.value(QStringLiteral("pluginId"));
            if (entry.value(QStringLiteral("type")).toString() == QLatin1String("PROFILE")
                && !owner.isUndefined() && !owner.isString())
                return finish(tr("Could not read the backup's app profiles."));
        }
        const bool hasProfiles = std::any_of(items.begin(), items.end(), [](const auto &item) {
            const auto entry = item.toObject();
            return entry.value("type").toString() == QLatin1String("PROFILE")
                && entry.value("pluginId").toString().isEmpty();
        });
        if (hasProfiles) {
            const auto decoded = ProfileArchive::read(path);
            if (!decoded)
                return finish(tr("Could not read the backup's app profiles."));
            profiles = *decoded;
        }
    }

    QList<BackupEntry> entries;
    QSet<QString> names;
    QSet<QString> unsupported;
    bool foundHistory = false;
    bool foundNavigationHistory = false;
    bool foundRoads = false;
    for (const auto &item : items) {
        const auto data = item.toObject();
        const auto type = data.value(QStringLiteral("type")).toString();
        const auto subtype = data.value(QStringLiteral("subtype")).toString();
        const bool favorite = type == favoritesType;
        const bool history = type == QStringLiteral("SEARCH_HISTORY");
        const bool navigationHistory = type == QStringLiteral("NAVIGATION_HISTORY");
        const bool roads = type == QStringLiteral("AVOID_ROADS");
        const bool global = type == QStringLiteral("GLOBAL");
        const bool gpx = type == QStringLiteral("GPX") || (type == u"FILE" && subtype == u"gpx");
        auto fileName = data.value(QStringLiteral("file")).toString();
        const auto legacyName = data.value(QStringLiteral("name"));
        if (!data.contains(QStringLiteral("file")) && legacyName.isString()) {
            if (favorite)
                fileName = legacyName.toString() + QStringLiteral(".gpx");
            else if (history || navigationHistory || roads || global)
                fileName = legacyName.toString() + QStringLiteral(".json");
            else if (gpx)
                fileName = legacyName.toString();
        }
        const auto name = entryPath(fileName);
        const bool settings = global && name == generalSettings;
        const bool style = type == QStringLiteral("FILE") && subtype == QStringLiteral("rendering_style");
        const bool map = type == QStringLiteral("FILE") && (subtype == u"obf_map" || subtype == u"road_map"
            || subtype == u"wiki_map" || subtype == u"srtm_map" || subtype == u"nautical_depth" || subtype == u"travel");
        const bool track = gpx || (type == u"FILE" && subtype.isEmpty() && name.startsWith(tracksPrefix));
        if (!favorite && !track && !settings && !history && !navigationHistory && !style && !map && !roads) {
            if (type == u"PROFILE" && includeProfiles && !data.value(QStringLiteral("pluginId")).toString().isEmpty())
                unsupported.insert(tr("plugin profiles"));
            else if (!type.isEmpty() && type != QStringLiteral("PROFILE"))
                unsupported.insert(type);
            continue;
        }
        if ((favorite && !includeFavorites) || (track && !includeTracks) || (settings && !includeSmartFolders)
            || (history && !includeSearchHistory) || (navigationHistory && !includeNavigationHistory) || (style && !includeStyles) || (map && !includeMaps) || (roads && !includeAvoidedRoads))
            continue;
        if (name.isEmpty() || ((favorite || track) && !name.endsWith(QStringLiteral(".gpx"), Qt::CaseInsensitive))
            || (style && (!name.startsWith(QStringLiteral("rendering/"))
                          || name.mid(10).contains(u'/') || !name.endsWith(QStringLiteral(".render.xml"), Qt::CaseInsensitive)))
            || (map && !name.endsWith(QStringLiteral(".obf"), Qt::CaseInsensitive))
            || names.contains(name))
            return finish(tr("The backup contains an invalid or repeated entry."));
        if (history && std::exchange(foundHistory, true))
            return finish(tr("The backup contains repeated search history."));
        if (navigationHistory && std::exchange(foundNavigationHistory, true))
            return finish(tr("The backup contains repeated navigation history."));
        if (roads && std::exchange(foundRoads, true))
            return finish(tr("The backup contains repeated avoided roads."));
        names.insert(name);
        if (track) {
            static const QSet<QString> supportedFields{QStringLiteral("type"), QStringLiteral("file"),
                QStringLiteral("subtype"), QStringLiteral("color"), QStringLiteral("width"),
                QStringLiteral("modifiedTime"), QStringLiteral("lastModifiedTime"),
                QStringLiteral("size"), QStringLiteral("pluginId")};
            for (auto field = data.begin(); field != data.end(); ++field) {
                if (m_metadataFile.isEmpty() && !supportedFields.contains(field.key()))
                    unsupported.insert(tr("track field: %1").arg(field.key()));
            }
            if ((!data.value(QStringLiteral("color")).toString().isEmpty()
                 && !QColor::fromString(data.value(QStringLiteral("color")).toString()).isValid())
                || (!data.value(QStringLiteral("width")).toString().isEmpty()
                    && !Tracks::isValidWidth(data.value(QStringLiteral("width")).toString())))
                unsupported.insert(tr("track appearance"));
        }
        const auto kind = roads ? BackupEntry::AvoidRoads : settings ? BackupEntry::GlobalSettings : history ? BackupEntry::SearchHistory : navigationHistory ? BackupEntry::NavigationHistory : style ? BackupEntry::Style : map ? BackupEntry::Map : favorite ? BackupEntry::Favorite : BackupEntry::Track;
        entries.append({kind, name, {}, data.value(QStringLiteral("color")).toString(),
                        data.value(QStringLiteral("width")).toString(), data});
    }
    if (entries.isEmpty() && profiles.isEmpty())
        return finish(tr("This backup has no supported items in the selected categories."));
    const QTemporaryDir staging;
    if (!entries.isEmpty() && (!staging.isValid() || !stageEntries(path, staging, entries)))
        return finish(tr("Could not read the backup's files."));

    QList<std::shared_ptr<const Gpx>> favorites;
    QList<BackupEntry> tracks;
    QList<BackupEntry> styles;
    QList<BackupEntry> maps;
    SmartTrackFolders::Folders smart;
    QJsonArray history;
    QJsonArray navigationHistory;
    QJsonArray roads;
    QJsonObject preservedGlobal;
    for (const auto &entry : std::as_const(entries)) {
        if (entry.kind == BackupEntry::GlobalSettings) {
            if (entry.stagedPath.isEmpty())
                continue;
            QFile settings(entry.stagedPath);
            if (!settings.open(QIODevice::ReadOnly))
                return finish(tr("Could not read the backup's settings."));
            const auto json = QJsonDocument::fromJson(settings.readAll());
            if (!json.isObject())
                return finish(tr("The backup contains invalid settings."));
            const auto settingsObject = json.object();
            preservedGlobal = settingsObject;
            preservedGlobal.remove(smartFolderPreference);
            if (!m_metadataFile.isEmpty() && !preservedGlobal.isEmpty())
                unsupported.insert(tr("preserved global settings (not applied)"));
            for (auto field = settingsObject.begin(); field != settingsObject.end(); ++field) {
                if (m_metadataFile.isEmpty() && field.key() != smartFolderPreference)
                    unsupported.insert(tr("global setting: %1").arg(field.key()));
            }
            const auto preference = settingsObject.value(smartFolderPreference);
            if (preference.isUndefined() || (preference.isString() && preference.toString().isEmpty()))
                continue;
            // Android's nullable List<SmartFolder> decoder accepts JSON null as an empty collection.
            if (preference.isString() && preference.toString().trimmed() == QLatin1String("null"))
                continue;
            const auto folders = QJsonDocument::fromJson(preference.toString().toUtf8());
            const auto decoded = SmartTrackFolders::decodeBackup(folders.array());
            if (!folders.isArray() || !decoded)
                return finish(tr("The backup contains invalid smart folder settings."));
            smart = *decoded;
        } else if (entry.kind == BackupEntry::AvoidRoads) {
            QFile file(entry.stagedPath);
            if (!m_routePlanner || !file.open(QIODevice::ReadOnly))
                return finish(tr("Avoided roads are not available."));
            const auto document = QJsonDocument::fromJson(file.readAll());
            if (!document.isObject() || (document.object().contains("items") && !document.object().value("items").isArray()))
                return finish(tr("The backup contains invalid avoided roads."));
            roads = document.object().value("items").toArray();
        } else if (entry.kind == BackupEntry::NavigationHistory) {
            QFile file(entry.stagedPath);
            if (!m_navigationHistory || !m_navigationHistory->available() || !file.open(QIODevice::ReadOnly))
                return finish(tr("Navigation history is not available."));
            const auto document = QJsonDocument::fromJson(file.readAll());
            if (!document.isObject() || (document.object().contains("items") && !document.object().value("items").isArray()))
                return finish(tr("The backup contains invalid navigation history."));
            navigationHistory = document.object().value("items").toArray();
            if (!m_navigationHistory->importBackup(navigationHistory, true))
                return finish(tr("The backup contains invalid navigation history."));
        } else if (entry.kind == BackupEntry::SearchHistory) {
            QFile file(entry.stagedPath);
            if (!m_searchHistory || !m_searchHistory->available() || !file.open(QIODevice::ReadOnly))
                return finish(tr("Search history is not available."));
            const auto document = QJsonDocument::fromJson(file.readAll());
            if (!document.isObject() || (document.object().contains("items") && !document.object().value("items").isArray()))
                return finish(tr("The backup contains invalid search history."));
            history = document.object().value("items").toArray();
            if (!m_searchHistory->importBackup(history, true))
                return finish(tr("The backup contains invalid search history."));
        } else if (entry.kind == BackupEntry::Favorite) {
            auto document = Gpx::loadFrom(entry.stagedPath);
            if (!document || (document->points.isEmpty() && document->pointsGroups.isEmpty()))
                return finish(tr("Invalid favorites GPX: %1").arg(entry.path));
            favorites.append(std::move(document));
        } else if (entry.kind == BackupEntry::Style) {
            styles.append(entry);
        } else if (entry.kind == BackupEntry::Map) {
            if (!MapCatalog::validMapFile(entry.stagedPath))
                return finish(tr("Invalid offline map: %1").arg(entry.path));
            maps.append(entry);
        } else {
            if (!Tracks::canImportGpx(entry.stagedPath))
                return finish(tr("Invalid track GPX: %1").arg(entry.path));
            tracks.append(entry);
        }
    }
    if (favorites.isEmpty() && tracks.isEmpty() && smart.isEmpty() && profiles.isEmpty() && history.isEmpty() && navigationHistory.isEmpty() && styles.isEmpty() && maps.isEmpty() && roads.isEmpty() && (m_metadataFile.isEmpty() || preservedGlobal.isEmpty())) {
        // An explicitly selected, valid empty history or avoided-roads item is a successful no-op.
        // Do not touch any store or silently accept another empty category.
        if (entries.size() == 1 && (entries.first().kind == BackupEntry::SearchHistory
                                   || entries.first().kind == BackupEntry::NavigationHistory
                                   || entries.first().kind == BackupEntry::AvoidRoads)) {
            auto skipped = unsupported.values();
            skipped.sort();
            return finish({}, skipped.isEmpty() ? tr("Backup imported.") : tr("Backup imported. Unsupported items were not restored: %1.").arg(skipped.join(QStringLiteral(", "))));
        }
        return finish(tr("This backup has no supported items in the selected categories."));
    }
    if (!roads.isEmpty()) {
        if (!favorites.isEmpty() || !tracks.isEmpty() || !smart.isEmpty() || !profiles.isEmpty() || !history.isEmpty() || !navigationHistory.isEmpty() || !styles.isEmpty() || !maps.isEmpty() || !preservedGlobal.isEmpty())
            return finish(tr("Restore avoided roads separately from other categories to protect existing data."));
        QString error;
        QStringList skipped;
        if (!m_routePlanner->restoreAvoidedRoads(roads, skipped, error))
            return finish(error);
        for (const auto &item : std::as_const(unsupported))
            skipped.append(item);
        skipped.removeDuplicates();
        skipped.sort();
        return finish({}, skipped.isEmpty() ? tr("Backup imported.") : tr("Backup imported. Unsupported items were not restored: %1.").arg(skipped.join(QStringLiteral(", "))));
    }

    QJsonObject metadata;
    if (!readMetadata(m_metadataFile, metadata))
        return finish(tr("Could not read preserved backup metadata."));
    const auto originalMetadata = metadata;
    const bool metadataExisted = QFileInfo::exists(m_metadataFile);
    bool metadataWritten = false;
    auto globalMetadata = metadata.value(QStringLiteral("global")).toObject();
    for (auto it = preservedGlobal.begin(); it != preservedGlobal.end(); ++it)
        globalMetadata.insert(it.key(), it.value());
    metadata.insert(QStringLiteral("global"), globalMetadata);
    auto trackMetadata = metadata.value(QStringLiteral("tracks")).toObject();

    QSet<QString> mapNames;
    if (!maps.isEmpty() && QFileInfo(m_mapDirectory).isSymLink())
        return finish(tr("The offline map directory must not be a symbolic link."));
    if (!maps.isEmpty()) {
        for (const auto &name : QDir(m_mapDirectory).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))
            mapNames.insert(name.toCaseFolded());
    }
    for (const auto &entry : std::as_const(maps)) {
        const auto name = QFileInfo(entry.path).fileName();
        const auto key = name.toCaseFolded();
        if (m_mapDirectory.isEmpty())
            return finish(tr("Offline maps are not available."));
        if (mapNames.contains(key) || QFileInfo::exists(QDir(m_mapDirectory).filePath(name))
            || QFileInfo(QDir(m_mapDirectory).filePath(name)).isSymLink())
            return finish(tr("Offline map already exists: %1").arg(name));
        mapNames.insert(key);
    }

    // Validate all styles against a private copy first; never replace an existing style.
    QTemporaryDir styleValidation;
    QStringList installedStyles;
    if (!styles.isEmpty()) {
        if (m_styleDirectory.isEmpty() || QFileInfo(m_styleDirectory).isSymLink() || !styleValidation.isValid())
            return finish(tr("Map styles are not available."));
        const QDir existing(m_styleDirectory);
        for (const auto &name : existing.entryList({QStringLiteral("*.render.xml")}, QDir::Files | QDir::NoSymLinks)) {
            if (!QFile::copy(existing.filePath(name), styleValidation.filePath(name)))
                return finish(tr("Could not prepare map styles."));
        }
        MapStyles validator;
        validator.load(styleValidation.path());
        auto pending = styles;
        QString error;
        while (!pending.isEmpty()) {
            bool progress = false;
            for (auto it = pending.begin(); it != pending.end();) {
                const auto name = QFileInfo(it->path).fileName();
                const auto id = name.left(name.size() - QStringLiteral(".render.xml").size()).toLower();
                if (validator.contains(id) || QFileInfo::exists(existing.filePath(name)))
                    return finish(tr("Map style already exists: %1").arg(name));
                if (!validator.importFile(QUrl::fromLocalFile(it->stagedPath), error).isEmpty()) {
                    it = pending.erase(it);
                    progress = true;
                } else {
                    ++it;
                }
            }
            if (!progress)
                return finish(error);
        }
    }
    // Resource-only transactions can be recovered before the resource catalog is loaded.
    // Mixed restores also mutate other stores, so do not claim crash atomicity for them.
    const bool resourceOnly = favorites.isEmpty() && tracks.isEmpty() && smart.isEmpty()
        && profiles.isEmpty() && history.isEmpty() && navigationHistory.isEmpty() && preservedGlobal.isEmpty();
    if ((!maps.isEmpty() || !styles.isEmpty()) && !resourceOnly)
        return finish(tr("Restore map resources separately from other categories to protect existing data."));
    const auto journal = m_metadataFile.isEmpty() ? QString() : m_metadataFile + QStringLiteral(".restore");
    bool journalActive = false;
    if (resourceOnly && (!maps.isEmpty() || !styles.isEmpty()) && !journal.isEmpty()) {
        if (QFileInfo(journal).isSymLink() || QFileInfo::exists(journal))
            return finish(tr("An interrupted resource restore requires recovery."));
        QJsonArray resources;
        for (const auto &entry : std::as_const(styles))
            resources.append(QJsonObject{{"kind", "style"}, {"name", QFileInfo(entry.path).fileName()},
                                         {"sha256", fileDigest(entry.stagedPath)}});
        for (const auto &entry : std::as_const(maps))
            resources.append(QJsonObject{{"kind", "map"}, {"name", QFileInfo(entry.path).fileName()},
                                         {"sha256", fileDigest(entry.stagedPath)}});
        for (const auto &resource : std::as_const(resources)) {
            if (resource.toObject().value(QStringLiteral("sha256")).toString().size() != 64)
                return finish(tr("Could not prepare resource recovery."));
        }
        if (!writeMetadata(journal, QJsonObject{{"version", 1}, {"resources", resources}}))
            return finish(tr("Could not prepare resource recovery."));
        journalActive = true;
    }
    QStringList installedMaps;
    auto *smartFolders = m_tracks.smartFolders();
    const auto originalFolders = smartFolders->m_folders;
    const auto originalHistory = m_searchHistory ? m_searchHistory->m_entries : QList<SearchHistory::Entry>{};
    const auto originalNavigationHistory = m_navigationHistory ? m_navigationHistory->m_entries : QList<SearchHistory::Entry>{};
    bool restoredSmartFolders = false;
    bool restoredHistory = false;
    bool restoredNavigationHistory = false;
    const int firstTrack = m_tracks.rowCount();
    QStringList createdFolders;
    const auto rollback = [&] {
        bool removed = true;
        if (metadataWritten)
            removed = (metadataExisted ? writeMetadata(m_metadataFile, originalMetadata)
                                       : QFile::remove(m_metadataFile)) && removed;
        for (const auto &file : std::as_const(installedMaps))
            removed = QFile::remove(file) && removed;
        for (const auto &file : std::as_const(installedStyles))
            removed = QFile::remove(file) && removed;
        while (m_tracks.rowCount() > firstTrack) {
            if (!m_tracks.removeTrack(m_tracks.rowCount() - 1)) {
                removed = false;
                break;
            }
        }
        for (auto folder = createdFolders.crbegin(); folder != createdFolders.crend(); ++folder)
            removed = m_tracks.removeEmptyFolder(*folder) && removed;
        if (restoredSmartFolders)
            removed = smartFolders->commit(originalFolders) && removed;
        if (restoredHistory)
            removed = m_searchHistory->save(originalHistory) && removed;
        if (restoredNavigationHistory)
            removed = m_navigationHistory->save(originalNavigationHistory) && removed;
        if (removed && journalActive)
            removed = QFile::remove(journal);
        return removed;
    };
    if (!styles.isEmpty() && !QDir().mkpath(m_styleDirectory))
        return finish(rollback() ? tr("Could not create the map styles directory.")
                                 : tr("Import stopped. Some changes could not be rolled back."));
    for (const auto &entry : std::as_const(styles)) {
        const auto target = QDir(m_styleDirectory).filePath(QFileInfo(entry.path).fileName());
        if (!installResource(entry.stagedPath, target))
            return finish(rollback() ? tr("Could not save map styles.")
                                     : tr("Import stopped. Some changes could not be rolled back."));
        installedStyles.append(target);
    }
    if (!maps.isEmpty() && !QDir().mkpath(m_mapDirectory))
        return finish(rollback() ? tr("Could not create the offline map directory.")
                                 : tr("Import stopped. Some changes could not be rolled back."));
    for (const auto &entry : std::as_const(maps)) {
        const auto target = QDir(m_mapDirectory).filePath(QFileInfo(entry.path).fileName());
        if (!installResource(entry.stagedPath, target))
            return finish(rollback() ? tr("Could not save offline map %1.").arg(entry.path)
                                     : tr("Import stopped. Some changes could not be rolled back."));
        installedMaps.append(target);
    }
    for (const auto &entry : std::as_const(tracks)) {
        const auto relative = entry.path.startsWith(tracksPrefix) ? entry.path.mid(tracksPrefix.size()) : QString();
        const auto separator = relative.lastIndexOf(u'/');
        const auto folder = separator < 0 ? QString() : relative.left(separator);
        if (!m_tracks.ensureFolder(folder, createdFolders)
            || !m_tracks.importGpx(QUrl::fromLocalFile(entry.stagedPath), folder)) {
            const auto error = m_tracks.error();
            return finish(rollback() ? error : tr("Import stopped. Some tracks could not be rolled back."));
        }
        if (!applyTrackAppearance(m_tracks.rowCount() - 1, entry.color, entry.width)) {
            const auto error = m_tracks.error();
            return finish(rollback() ? error : tr("Import stopped. Some tracks could not be rolled back."));
        }
        trackMetadata.insert(m_tracks.fileName(m_tracks.rowCount() - 1),
                             QJsonObject{{QStringLiteral("sha256"), fileDigest(entry.stagedPath)},
                                         {QStringLiteral("item"), entry.metadata}});
    }
    if (!m_metadataFile.isEmpty() && (!preservedGlobal.isEmpty() || !tracks.isEmpty())) {
        metadata.insert(QStringLiteral("tracks"), trackMetadata);
        if (!writeMetadata(m_metadataFile, metadata))
            return finish(rollback() ? tr("Could not save preserved backup metadata.")
                                     : tr("Import stopped. Some changes could not be rolled back."));
        metadataWritten = true;
    }
    if (!smart.isEmpty()) {
        if (!smartFolders->importBackup(smart)) {
            const auto error = smartFolders->error();
            return finish(rollback() ? error : tr("Import stopped. Some changes could not be rolled back."));
        }
        restoredSmartFolders = true;
    }
    if (!history.isEmpty()) {
        if (!m_searchHistory->importBackup(history)) {
            const auto error = m_searchHistory->error();
            return finish(rollback() ? error : tr("Import stopped. Some changes could not be rolled back."));
        }
        restoredHistory = true;
    }
    if (!navigationHistory.isEmpty()) {
        if (!m_navigationHistory->importBackup(navigationHistory)) {
            const auto error = m_navigationHistory->error();
            return finish(rollback() ? error : tr("Import stopped. Some changes could not be rolled back."));
        }
        restoredNavigationHistory = true;
    }
    if (!favorites.isEmpty() && !m_favorites.importBackup(favorites)) {
        const auto error = m_favorites.error();
        return finish(rollback() ? error : tr("Import stopped. Some changes could not be rolled back."));
    }
    if (!profiles.isEmpty())
        m_profiles->addProfiles(profiles);
    if (journalActive && !QFile::remove(journal))
        return finish(tr("Could not complete resource recovery journal; restart to recover."));
    if (!unsupported.isEmpty()) {
        auto ignored = QStringList(unsupported.cbegin(), unsupported.cend());
        ignored.sort();
        const auto warning = tr("Backup imported. Unsupported items or fields were not restored: %1.")
                                 .arg(ignored.join(QStringLiteral(", ")));
        return finish({}, styles.isEmpty() && maps.isEmpty() ? warning : warning + u' ' + tr("Restart to load restored map resources."));
    }
    return finish({}, styles.isEmpty() && maps.isEmpty() ? tr("Backup imported.") : tr("Backup imported. Restart to load restored map resources."));
}

bool PlaceBackup::finish(const QString &error, const QString &result)
{
    m_error = error;
    m_result = result;
    emit resultChanged();
    return error.isEmpty();
}
