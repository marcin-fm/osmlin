#include <OsmAndCore/QtExtensions.h>

#include "LocalBackupImport.h"
#include "BackupNaming.h"
#include "OsfArchive.h"
#include "ResourceRestore.h"
#include "settings/ApplicationProfiles.h"
#include "places/Favorites.h"
#include "map/MapStyles.h"
#include "offline-maps/MapCatalog.h"
#include "search/SearchHistory.h"
#include "routing/RoutePlanner.h"
#include "tracks/Tracks.h"
#include "tracks/SmartTrackFolders.h"
#include "ProfileArchive.h"

#include <OsmAndCore/GpxDocument.h>
#include <archive.h>
#include <archive_entry.h>

#include <QColor>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopedValueRollback>
#include <QSaveFile>
#include <QSet>
#include <QTemporaryDir>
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

struct BackupEntry {
    enum Kind { Favorite, Track, GlobalSettings, SearchHistory, NavigationHistory, Style, Map, AvoidRoads };
    Kind kind;
    QString path;
    QString stagedPath;
    QString color;
    QString width;
    QJsonObject metadata;
};

bool readMetadata(const QString &path, QJsonObject &metadata) {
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

bool writeMetadata(const QString &path, const QJsonObject &metadata) {
    if (path.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;
    const auto data = QJsonDocument(metadata).toJson(QJsonDocument::Compact);
    if (data.size() > maxManifestBytes)
        return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

QString fileDigest(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return hash.addData(&file) ? QString::fromLatin1(hash.result().toHex()) : QString();
}

bool stageEntries(const QString &path, const QTemporaryDir &staging, QList<BackupEntry> &entries) {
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

LocalBackupImport::LocalBackupImport(Dependencies dependencies, Completion completion)
    : m_dependencies(dependencies), m_completion(std::move(completion))
{
}

bool LocalBackupImport::finish(const QString &error, const QString &message)
{
    return m_completion({error, message});
}

bool LocalBackupImport::applyTrackAppearance(int row, const QString &color, const QString &width) {
    const auto parsedColor = QColor::fromString(color);
    const bool supportedWidth = !width.isEmpty() && Tracks::isValidWidth(width);
    if (!parsedColor.isValid() && !supportedWidth) return true;
    return m_dependencies.tracks.setAppearance(row, parsedColor.isValid() ? parsedColor.name(QColor::HexArgb) : QString(),
                                               supportedWidth ? width : QString());
}

bool LocalBackupImport::importSelected(const QUrl &source, bool includeFavorites, bool includeTracks,
                                       bool includeSmartFolders, bool includeProfiles, bool includeSearchHistory, bool includeStyles,
                                       bool includeMaps, bool includeAvoidedRoads, bool includeNavigationHistory,
                                       const std::function<bool(const QString &)> &validFileName)
{
    if (!includeFavorites && !includeTracks && !includeSmartFolders && !includeProfiles && !includeSearchHistory && !includeStyles && !includeMaps && !includeAvoidedRoads && !includeNavigationHistory)
        return finish(QCoreApplication::translate("PlaceBackup", "Select at least one category."));
    if (!source.isLocalFile() || !validFileName(source.fileName()))
        return finish(QCoreApplication::translate("PlaceBackup", "Choose a local .osf or .osf.zip backup file."));
    if (!m_dependencies.metadataFile.isEmpty() && QFileInfo::exists(m_dependencies.metadataFile + QStringLiteral(".restore")))
        return finish(QCoreApplication::translate("PlaceBackup", "An interrupted resource restore requires recovery."));
    const auto path = source.toLocalFile();
    const auto manifest = readManifest(path);
    const auto version = manifest.value(QStringLiteral("version")).toInt(-1);
    const auto items = manifest.value(QStringLiteral("items")).toArray();
    if (items.isEmpty() || items.size() >= maxEntries
        || (manifest.contains(QStringLiteral("version")) && (version < 1 || version > manifestVersion)))
        return finish(QCoreApplication::translate("PlaceBackup", "This is not a supported OsmAnd backup."));

    QList<ProfileArchive::Profile> profiles;
    if (includeProfiles) {
        if (!m_dependencies.profiles)
            return finish(QCoreApplication::translate("PlaceBackup", "App profiles are not available."));
        for (const auto &item : items) {
            const auto entry = item.toObject();
            const auto owner = entry.value(QStringLiteral("pluginId"));
            if (entry.value(QStringLiteral("type")).toString() == QLatin1String("PROFILE")
                && !owner.isUndefined() && !owner.isString())
                return finish(QCoreApplication::translate("PlaceBackup", "Could not read the backup's app profiles."));
        }
        const bool hasProfiles = std::any_of(items.begin(), items.end(), [](const auto &item) {
            const auto entry = item.toObject();
            return entry.value("type").toString() == QLatin1String("PROFILE")
                && entry.value("pluginId").toString().isEmpty();
        });
        if (hasProfiles) {
            const auto decoded = ProfileArchive::read(path);
            if (!decoded)
                return finish(QCoreApplication::translate("PlaceBackup", "Could not read the backup's app profiles."));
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
                unsupported.insert(QCoreApplication::translate("PlaceBackup", "plugin profiles"));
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
            return finish(QCoreApplication::translate("PlaceBackup", "The backup contains an invalid or repeated entry."));
        if (history && std::exchange(foundHistory, true))
            return finish(QCoreApplication::translate("PlaceBackup", "The backup contains repeated search history."));
        if (navigationHistory && std::exchange(foundNavigationHistory, true))
            return finish(QCoreApplication::translate("PlaceBackup", "The backup contains repeated navigation history."));
        if (roads && std::exchange(foundRoads, true))
            return finish(QCoreApplication::translate("PlaceBackup", "The backup contains repeated avoided roads."));
        names.insert(name);
        if (track) {
            static const QSet<QString> supportedFields{QStringLiteral("type"), QStringLiteral("file"),
                QStringLiteral("subtype"), QStringLiteral("color"), QStringLiteral("width"),
                QStringLiteral("modifiedTime"), QStringLiteral("lastModifiedTime"),
                QStringLiteral("size"), QStringLiteral("pluginId")};
            for (auto field = data.begin(); field != data.end(); ++field) {
                if (m_dependencies.metadataFile.isEmpty() && !supportedFields.contains(field.key()))
                    unsupported.insert(QCoreApplication::translate("PlaceBackup", "track field: %1").arg(field.key()));
            }
            if ((!data.value(QStringLiteral("color")).toString().isEmpty()
                 && !QColor::fromString(data.value(QStringLiteral("color")).toString()).isValid())
                || (!data.value(QStringLiteral("width")).toString().isEmpty()
                    && !Tracks::isValidWidth(data.value(QStringLiteral("width")).toString())))
                unsupported.insert(QCoreApplication::translate("PlaceBackup", "track appearance"));
        }
        const auto kind = roads ? BackupEntry::AvoidRoads : settings ? BackupEntry::GlobalSettings : history ? BackupEntry::SearchHistory : navigationHistory ? BackupEntry::NavigationHistory : style ? BackupEntry::Style : map ? BackupEntry::Map : favorite ? BackupEntry::Favorite : BackupEntry::Track;
        entries.append({kind, name, {}, data.value(QStringLiteral("color")).toString(),
                        data.value(QStringLiteral("width")).toString(), data});
    }
    if (entries.isEmpty() && profiles.isEmpty())
        return finish(QCoreApplication::translate("PlaceBackup", "This backup has no supported items in the selected categories."));
    const QTemporaryDir staging;
    if (!entries.isEmpty() && (!staging.isValid() || !stageEntries(path, staging, entries)))
        return finish(QCoreApplication::translate("PlaceBackup", "Could not read the backup's files."));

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
                return finish(QCoreApplication::translate("PlaceBackup", "Could not read the backup's settings."));
            const auto json = QJsonDocument::fromJson(settings.readAll());
            if (!json.isObject())
                return finish(QCoreApplication::translate("PlaceBackup", "The backup contains invalid settings."));
            const auto settingsObject = json.object();
            preservedGlobal = settingsObject;
            preservedGlobal.remove(smartFolderPreference);
            if (!m_dependencies.metadataFile.isEmpty() && !preservedGlobal.isEmpty())
                unsupported.insert(QCoreApplication::translate("PlaceBackup", "preserved global settings (not applied)"));
            for (auto field = settingsObject.begin(); field != settingsObject.end(); ++field) {
                if (m_dependencies.metadataFile.isEmpty() && field.key() != smartFolderPreference)
                    unsupported.insert(QCoreApplication::translate("PlaceBackup", "global setting: %1").arg(field.key()));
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
                return finish(QCoreApplication::translate("PlaceBackup", "The backup contains invalid smart folder settings."));
            smart = *decoded;
        } else if (entry.kind == BackupEntry::AvoidRoads) {
            QFile file(entry.stagedPath);
            if (!m_dependencies.routePlanner || !file.open(QIODevice::ReadOnly))
                return finish(QCoreApplication::translate("PlaceBackup", "Avoided roads are not available."));
            const auto document = QJsonDocument::fromJson(file.readAll());
            if (!document.isObject() || (document.object().contains("items") && !document.object().value("items").isArray()))
                return finish(QCoreApplication::translate("PlaceBackup", "The backup contains invalid avoided roads."));
            roads = document.object().value("items").toArray();
        } else if (entry.kind == BackupEntry::NavigationHistory) {
            QFile file(entry.stagedPath);
            if (!m_dependencies.navigationHistory || !m_dependencies.navigationHistory->available() || !file.open(QIODevice::ReadOnly))
                return finish(QCoreApplication::translate("PlaceBackup", "Navigation history is not available."));
            const auto document = QJsonDocument::fromJson(file.readAll());
            if (!document.isObject() || (document.object().contains("items") && !document.object().value("items").isArray()))
                return finish(QCoreApplication::translate("PlaceBackup", "The backup contains invalid navigation history."));
            navigationHistory = document.object().value("items").toArray();
            if (!m_dependencies.navigationHistory->importBackup(navigationHistory, true))
                return finish(QCoreApplication::translate("PlaceBackup", "The backup contains invalid navigation history."));
        } else if (entry.kind == BackupEntry::SearchHistory) {
            QFile file(entry.stagedPath);
            if (!m_dependencies.searchHistory || !m_dependencies.searchHistory->available() || !file.open(QIODevice::ReadOnly))
                return finish(QCoreApplication::translate("PlaceBackup", "Search history is not available."));
            const auto document = QJsonDocument::fromJson(file.readAll());
            if (!document.isObject() || (document.object().contains("items") && !document.object().value("items").isArray()))
                return finish(QCoreApplication::translate("PlaceBackup", "The backup contains invalid search history."));
            history = document.object().value("items").toArray();
            if (!m_dependencies.searchHistory->importBackup(history, true))
                return finish(QCoreApplication::translate("PlaceBackup", "The backup contains invalid search history."));
        } else if (entry.kind == BackupEntry::Favorite) {
            auto document = Gpx::loadFrom(entry.stagedPath);
            if (!document || (document->points.isEmpty() && document->pointsGroups.isEmpty()))
                return finish(QCoreApplication::translate("PlaceBackup", "Invalid favorites GPX: %1").arg(entry.path));
            favorites.append(std::move(document));
        } else if (entry.kind == BackupEntry::Style) {
            styles.append(entry);
        } else if (entry.kind == BackupEntry::Map) {
            if (!MapCatalog::validMapFile(entry.stagedPath))
                return finish(QCoreApplication::translate("PlaceBackup", "Invalid offline map: %1").arg(entry.path));
            maps.append(entry);
        } else {
            if (!Tracks::canImportGpx(entry.stagedPath))
                return finish(QCoreApplication::translate("PlaceBackup", "Invalid track GPX: %1").arg(entry.path));
            tracks.append(entry);
        }
    }
    if (favorites.isEmpty() && tracks.isEmpty() && smart.isEmpty() && profiles.isEmpty() && history.isEmpty() && navigationHistory.isEmpty() && styles.isEmpty() && maps.isEmpty() && roads.isEmpty() && (m_dependencies.metadataFile.isEmpty() || preservedGlobal.isEmpty())) {
        // An explicitly selected, valid empty history or avoided-roads item is a successful no-op.
        // Do not touch any store or silently accept another empty category.
        if (entries.size() == 1 && (entries.first().kind == BackupEntry::SearchHistory
                                   || entries.first().kind == BackupEntry::NavigationHistory
                                   || entries.first().kind == BackupEntry::AvoidRoads)) {
            auto skipped = unsupported.values();
            skipped.sort();
            return finish({}, skipped.isEmpty() ? QCoreApplication::translate("PlaceBackup", "Backup imported.") : QCoreApplication::translate("PlaceBackup", "Backup imported. Unsupported items were not restored: %1.").arg(skipped.join(QStringLiteral(", "))));
        }
        return finish(QCoreApplication::translate("PlaceBackup", "This backup has no supported items in the selected categories."));
    }
    if (!roads.isEmpty()) {
        if (!favorites.isEmpty() || !tracks.isEmpty() || !smart.isEmpty() || !profiles.isEmpty() || !history.isEmpty() || !navigationHistory.isEmpty() || !styles.isEmpty() || !maps.isEmpty() || !preservedGlobal.isEmpty())
            return finish(QCoreApplication::translate("PlaceBackup", "Restore avoided roads separately from other categories to protect existing data."));
        QString error;
        QStringList skipped;
        if (!m_dependencies.routePlanner->restoreAvoidedRoads(roads, skipped, error))
            return finish(error);
        for (const auto &item : std::as_const(unsupported))
            skipped.append(item);
        skipped.removeDuplicates();
        skipped.sort();
        return finish({}, skipped.isEmpty() ? QCoreApplication::translate("PlaceBackup", "Backup imported.") : QCoreApplication::translate("PlaceBackup", "Backup imported. Unsupported items were not restored: %1.").arg(skipped.join(QStringLiteral(", "))));
    }

    QJsonObject metadata;
    if (!readMetadata(m_dependencies.metadataFile, metadata))
        return finish(QCoreApplication::translate("PlaceBackup", "Could not read preserved backup metadata."));
    const auto originalMetadata = metadata;
    const bool metadataExisted = QFileInfo::exists(m_dependencies.metadataFile);
    bool metadataWritten = false;
    auto globalMetadata = metadata.value(QStringLiteral("global")).toObject();
    for (auto it = preservedGlobal.begin(); it != preservedGlobal.end(); ++it)
        globalMetadata.insert(it.key(), it.value());
    metadata.insert(QStringLiteral("global"), globalMetadata);
    auto trackMetadata = metadata.value(QStringLiteral("tracks")).toObject();

    QSet<QString> mapNames;
    if (!maps.isEmpty() && QFileInfo(m_dependencies.mapDirectory).isSymLink())
        return finish(QCoreApplication::translate("PlaceBackup", "The offline map directory must not be a symbolic link."));
    if (!maps.isEmpty()) {
        for (const auto &name : QDir(m_dependencies.mapDirectory).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))
            mapNames.insert(name.toCaseFolded());
    }
    for (const auto &entry : std::as_const(maps)) {
        const auto name = QFileInfo(entry.path).fileName();
        const auto key = name.toCaseFolded();
        if (m_dependencies.mapDirectory.isEmpty())
            return finish(QCoreApplication::translate("PlaceBackup", "Offline maps are not available."));
        if (mapNames.contains(key) || QFileInfo::exists(QDir(m_dependencies.mapDirectory).filePath(name))
            || QFileInfo(QDir(m_dependencies.mapDirectory).filePath(name)).isSymLink())
            return finish(QCoreApplication::translate("PlaceBackup", "Offline map already exists: %1").arg(name));
        mapNames.insert(key);
    }

    // Validate all styles against a private copy first; never replace an existing style.
    QTemporaryDir styleValidation;
    QStringList installedStyles;
    if (!styles.isEmpty()) {
        if (m_dependencies.styleDirectory.isEmpty() || QFileInfo(m_dependencies.styleDirectory).isSymLink() || !styleValidation.isValid())
            return finish(QCoreApplication::translate("PlaceBackup", "Map styles are not available."));
        const QDir existing(m_dependencies.styleDirectory);
        for (const auto &name : existing.entryList({QStringLiteral("*.render.xml")}, QDir::Files | QDir::NoSymLinks)) {
            if (!QFile::copy(existing.filePath(name), styleValidation.filePath(name)))
                return finish(QCoreApplication::translate("PlaceBackup", "Could not prepare map styles."));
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
                    return finish(QCoreApplication::translate("PlaceBackup", "Map style already exists: %1").arg(name));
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
        return finish(QCoreApplication::translate("PlaceBackup", "Restore map resources separately from other categories to protect existing data."));
    const auto journal = m_dependencies.metadataFile.isEmpty() ? QString() : m_dependencies.metadataFile + QStringLiteral(".restore");
    ResourceRestore resourceRestore(journal, m_dependencies.mapDirectory, m_dependencies.styleDirectory);
    QList<QPair<QString, QString>> styleJournalEntries;
    QList<QPair<QString, QString>> mapJournalEntries;
    for (const auto &entry : std::as_const(styles))
        styleJournalEntries.append({entry.stagedPath, QFileInfo(entry.path).fileName()});
    for (const auto &entry : std::as_const(maps))
        mapJournalEntries.append({entry.stagedPath, QFileInfo(entry.path).fileName()});
    if (resourceOnly && (!maps.isEmpty() || !styles.isEmpty())) {
        const auto started = resourceRestore.begin(styleJournalEntries, mapJournalEntries);
        if (started == ResourceRestore::BeginResult::RecoveryRequired)
            return finish(QCoreApplication::translate("PlaceBackup", "An interrupted resource restore requires recovery."));
        if (started == ResourceRestore::BeginResult::Failed)
            return finish(QCoreApplication::translate("PlaceBackup", "Could not prepare resource recovery."));
    }
    auto *smartFolders = m_dependencies.tracks.smartFolders();
    const auto originalFolders = smartFolders->m_folders;
    const auto originalHistory = m_dependencies.searchHistory ? m_dependencies.searchHistory->m_entries : QList<SearchHistory::Entry>{};
    const auto originalNavigationHistory = m_dependencies.navigationHistory ? m_dependencies.navigationHistory->m_entries : QList<SearchHistory::Entry>{};
    bool restoredSmartFolders = false;
    bool restoredHistory = false;
    bool restoredNavigationHistory = false;
    const int firstTrack = m_dependencies.tracks.rowCount();
    QStringList createdFolders;
    const auto rollback = [&] {
        bool removed = true;
        if (metadataWritten)
            removed = (metadataExisted ? writeMetadata(m_dependencies.metadataFile, originalMetadata)
                                       : QFile::remove(m_dependencies.metadataFile)) && removed;
        removed = resourceRestore.rollback() && removed;
        while (m_dependencies.tracks.rowCount() > firstTrack) {
            if (!m_dependencies.tracks.removeTrack(m_dependencies.tracks.rowCount() - 1)) {
                removed = false;
                break;
            }
        }
        for (auto folder = createdFolders.crbegin(); folder != createdFolders.crend(); ++folder)
            removed = m_dependencies.tracks.removeEmptyFolder(*folder) && removed;
        if (restoredSmartFolders)
            removed = smartFolders->commit(originalFolders) && removed;
        if (restoredHistory)
            removed = m_dependencies.searchHistory->save(originalHistory) && removed;
        if (restoredNavigationHistory)
            removed = m_dependencies.navigationHistory->save(originalNavigationHistory) && removed;
        if (removed)
            removed = resourceRestore.finishRollback();
        return removed;
    };
    if (!styles.isEmpty() && !QDir().mkpath(m_dependencies.styleDirectory))
        return finish(rollback() ? QCoreApplication::translate("PlaceBackup", "Could not create the map styles directory.")
                                 : QCoreApplication::translate("PlaceBackup", "Import stopped. Some changes could not be rolled back."));
    for (const auto &entry : std::as_const(styles)) {
        if (!resourceRestore.installStyle(entry.stagedPath, QFileInfo(entry.path).fileName()))
            return finish(rollback() ? QCoreApplication::translate("PlaceBackup", "Could not save map styles.")
                                     : QCoreApplication::translate("PlaceBackup", "Import stopped. Some changes could not be rolled back."));
    }
    if (!maps.isEmpty() && !QDir().mkpath(m_dependencies.mapDirectory))
        return finish(rollback() ? QCoreApplication::translate("PlaceBackup", "Could not create the offline map directory.")
                                 : QCoreApplication::translate("PlaceBackup", "Import stopped. Some changes could not be rolled back."));
    for (const auto &entry : std::as_const(maps)) {
        if (!resourceRestore.installMap(entry.stagedPath, QFileInfo(entry.path).fileName()))
            return finish(rollback() ? QCoreApplication::translate("PlaceBackup", "Could not save offline map %1.").arg(entry.path)
                                     : QCoreApplication::translate("PlaceBackup", "Import stopped. Some changes could not be rolled back."));
    }
    for (const auto &entry : std::as_const(tracks)) {
        const auto relative = entry.path.startsWith(tracksPrefix) ? entry.path.mid(tracksPrefix.size()) : QString();
        const auto separator = relative.lastIndexOf(u'/');
        const auto folder = separator < 0 ? QString() : relative.left(separator);
        if (!m_dependencies.tracks.ensureFolder(folder, createdFolders)
            || !m_dependencies.tracks.importGpx(QUrl::fromLocalFile(entry.stagedPath), folder)) {
            const auto error = m_dependencies.tracks.error();
            return finish(rollback() ? error : QCoreApplication::translate("PlaceBackup", "Import stopped. Some tracks could not be rolled back."));
        }
        if (!applyTrackAppearance(m_dependencies.tracks.rowCount() - 1, entry.color, entry.width)) {
            const auto error = m_dependencies.tracks.error();
            return finish(rollback() ? error : QCoreApplication::translate("PlaceBackup", "Import stopped. Some tracks could not be rolled back."));
        }
        trackMetadata.insert(m_dependencies.tracks.fileName(m_dependencies.tracks.rowCount() - 1),
                             QJsonObject{{QStringLiteral("sha256"), fileDigest(entry.stagedPath)},
                                         {QStringLiteral("item"), entry.metadata}});
    }
    if (!m_dependencies.metadataFile.isEmpty() && (!preservedGlobal.isEmpty() || !tracks.isEmpty())) {
        metadata.insert(QStringLiteral("tracks"), trackMetadata);
        if (!writeMetadata(m_dependencies.metadataFile, metadata))
            return finish(rollback() ? QCoreApplication::translate("PlaceBackup", "Could not save preserved backup metadata.")
                                     : QCoreApplication::translate("PlaceBackup", "Import stopped. Some changes could not be rolled back."));
        metadataWritten = true;
    }
    if (!smart.isEmpty()) {
        if (!smartFolders->importBackup(smart)) {
            const auto error = smartFolders->error();
            return finish(rollback() ? error : QCoreApplication::translate("PlaceBackup", "Import stopped. Some changes could not be rolled back."));
        }
        restoredSmartFolders = true;
    }
    if (!history.isEmpty()) {
        if (!m_dependencies.searchHistory->importBackup(history)) {
            const auto error = m_dependencies.searchHistory->error();
            return finish(rollback() ? error : QCoreApplication::translate("PlaceBackup", "Import stopped. Some changes could not be rolled back."));
        }
        restoredHistory = true;
    }
    if (!navigationHistory.isEmpty()) {
        if (!m_dependencies.navigationHistory->importBackup(navigationHistory)) {
            const auto error = m_dependencies.navigationHistory->error();
            return finish(rollback() ? error : QCoreApplication::translate("PlaceBackup", "Import stopped. Some changes could not be rolled back."));
        }
        restoredNavigationHistory = true;
    }
    if (!favorites.isEmpty() && !m_dependencies.favorites.importBackup(favorites)) {
        const auto error = m_dependencies.favorites.error();
        return finish(rollback() ? error : QCoreApplication::translate("PlaceBackup", "Import stopped. Some changes could not be rolled back."));
    }
    if (!profiles.isEmpty())
        m_dependencies.profiles->addProfiles(profiles);
    if (!resourceRestore.complete())
        return finish(QCoreApplication::translate("PlaceBackup", "Could not complete resource recovery journal; restart to recover."));
    if (!unsupported.isEmpty()) {
        auto ignored = QStringList(unsupported.cbegin(), unsupported.cend());
        ignored.sort();
        const auto warning = QCoreApplication::translate("PlaceBackup", "Backup imported. Unsupported items or fields were not restored: %1.")
                                 .arg(ignored.join(QStringLiteral(", ")));
        return finish({}, styles.isEmpty() && maps.isEmpty() ? warning : warning + u' ' + QCoreApplication::translate("PlaceBackup", "Restart to load restored map resources."));
    }
    return finish({}, styles.isEmpty() && maps.isEmpty() ? QCoreApplication::translate("PlaceBackup", "Backup imported.") : QCoreApplication::translate("PlaceBackup", "Backup imported. Restart to load restored map resources."));
}
