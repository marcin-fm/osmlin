#include <OsmAndCore/QtExtensions.h>

#include "LocalBackupImport.h"
#include "BackupNaming.h"
#include "BackupMetadata.h"
#include "OsfArchive.h"
#include "ResourceRestore.h"
#include "settings/ApplicationProfiles.h"
#include "places/Favorites.h"
#include "map/MapStyles.h"
#include "offline-maps/MapCatalog.h"
#include "search/SearchHistory.h"
#include "routing/RoutePlanner.h"
#include "tracks/Tracks.h"
#include "tracks/filter/SmartTrackFolders.h"
#include "tracks/appearance/TrackAppearancePolicy.h"
#include "ProfileArchive.h"

#include <OsmAndCore/GpxDocument.h>
#include <archive.h>
#include <archive_entry.h>

#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <optional>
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

struct Categories {
    bool includeFavorites, includeTracks, includeSmartFolders, includeProfiles, includeSearchHistory;
    bool includeStyles, includeMaps, includeAvoidedRoads, includeNavigationHistory;
};
}

// Own the staged payload until completion, including failure callbacks. Selection
// and decoding validate the whole restore before any destination is modified.
struct LocalBackupImport::RestorePlan {
    QList<ProfileArchive::Profile> profiles;
    QList<BackupEntry> entries;
    QSet<QString> unsupported;
    QList<std::shared_ptr<const Gpx>> favorites;
    QList<BackupEntry> tracks;
    QList<BackupEntry> styles;
    QList<BackupEntry> maps;
    SmartTrackFolders::Folders smart;
    QJsonArray history;
    QJsonArray navigationHistory;
    QJsonArray roads;
    QJsonObject preservedGlobal;

    bool hasPersonalData() const
    {
        return !favorites.isEmpty() || !tracks.isEmpty() || !smart.isEmpty() || !profiles.isEmpty()
            || !history.isEmpty() || !navigationHistory.isEmpty();
    }

    bool hasResources() const { return !maps.isEmpty() || !styles.isEmpty(); }

    std::optional<QString> select(const QJsonArray &items, Categories categories, bool preserveMetadata);
    std::optional<QString> decode(const Dependencies &dependencies);
    std::optional<QString> validateResources(const Dependencies &dependencies, const QTemporaryDir &styleValidation) const;
};

std::optional<QString> LocalBackupImport::RestorePlan::select(const QJsonArray &items, Categories categories,
                                                             bool preserveMetadata)
{
    const auto [includeFavorites, includeTracks, includeSmartFolders, includeProfiles, includeSearchHistory,
                includeStyles, includeMaps, includeAvoidedRoads, includeNavigationHistory] = categories;
    QSet<QString> names;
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
            return QCoreApplication::translate("PlaceBackup", "The backup contains an invalid or repeated entry.");
        if (history && std::exchange(foundHistory, true))
            return QCoreApplication::translate("PlaceBackup", "The backup contains repeated search history.");
        if (navigationHistory && std::exchange(foundNavigationHistory, true))
            return QCoreApplication::translate("PlaceBackup", "The backup contains repeated navigation history.");
        if (roads && std::exchange(foundRoads, true))
            return QCoreApplication::translate("PlaceBackup", "The backup contains repeated avoided roads.");
        names.insert(name);
        if (track) {
            static const QSet<QString> supportedFields{QStringLiteral("type"), QStringLiteral("file"),
                QStringLiteral("subtype"), QStringLiteral("color"), QStringLiteral("width"),
                QStringLiteral("modifiedTime"), QStringLiteral("lastModifiedTime"),
                QStringLiteral("size"), QStringLiteral("pluginId")};
            for (auto field = data.begin(); field != data.end(); ++field) {
                if (!preserveMetadata && !supportedFields.contains(field.key()))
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
        return QCoreApplication::translate("PlaceBackup", "This backup has no supported items in the selected categories.");
    return std::nullopt;
}

std::optional<QString> LocalBackupImport::RestorePlan::decode(const Dependencies &dependencies)
{
    for (const auto &entry : std::as_const(entries)) {
        if (entry.kind == BackupEntry::GlobalSettings) {
            if (entry.stagedPath.isEmpty())
                continue;
            QFile settings(entry.stagedPath);
            if (!settings.open(QIODevice::ReadOnly))
                return QCoreApplication::translate("PlaceBackup", "Could not read the backup's settings.");
            const auto json = QJsonDocument::fromJson(settings.readAll());
            if (!json.isObject())
                return QCoreApplication::translate("PlaceBackup", "The backup contains invalid settings.");
            const auto settingsObject = json.object();
            preservedGlobal = settingsObject;
            preservedGlobal.remove(smartFolderPreference);
            if (!dependencies.metadataFile.isEmpty() && !preservedGlobal.isEmpty())
                unsupported.insert(QCoreApplication::translate("PlaceBackup", "preserved global settings (not applied)"));
            for (auto field = settingsObject.begin(); field != settingsObject.end(); ++field) {
                if (dependencies.metadataFile.isEmpty() && field.key() != smartFolderPreference)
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
                return QCoreApplication::translate("PlaceBackup", "The backup contains invalid smart folder settings.");
            smart = *decoded;
        } else if (entry.kind == BackupEntry::AvoidRoads) {
            QFile file(entry.stagedPath);
            if (!dependencies.routePlanner || !file.open(QIODevice::ReadOnly))
                return QCoreApplication::translate("PlaceBackup", "Avoided roads are not available.");
            const auto document = QJsonDocument::fromJson(file.readAll());
            if (!document.isObject() || (document.object().contains("items") && !document.object().value("items").isArray()))
                return QCoreApplication::translate("PlaceBackup", "The backup contains invalid avoided roads.");
            roads = document.object().value("items").toArray();
        } else if (entry.kind == BackupEntry::NavigationHistory || entry.kind == BackupEntry::SearchHistory) {
            const bool navigation = entry.kind == BackupEntry::NavigationHistory;
            auto *const &provider = navigation ? dependencies.navigationHistory : dependencies.searchHistory;
            auto &records = navigation ? navigationHistory : history;
            QFile file(entry.stagedPath);
            if (!provider || !provider->available() || !file.open(QIODevice::ReadOnly))
                return navigation ? QCoreApplication::translate("PlaceBackup", "Navigation history is not available.")
                                  : QCoreApplication::translate("PlaceBackup", "Search history is not available.");
            const auto document = QJsonDocument::fromJson(file.readAll());
            if (document.isObject() && (!document.object().contains("items") || document.object().value("items").isArray())) {
                records = document.object().value("items").toArray();
                if (provider->importBackup(records, true))
                    continue;
            }
            return navigation ? QCoreApplication::translate("PlaceBackup", "The backup contains invalid navigation history.")
                              : QCoreApplication::translate("PlaceBackup", "The backup contains invalid search history.");
        } else if (entry.kind == BackupEntry::Favorite) {
            auto document = Gpx::loadFrom(entry.stagedPath);
            if (!document || (document->points.isEmpty() && document->pointsGroups.isEmpty()))
                return QCoreApplication::translate("PlaceBackup", "Invalid favorites GPX: %1").arg(entry.path);
            favorites.append(std::move(document));
        } else if (entry.kind == BackupEntry::Style) {
            styles.append(entry);
        } else if (entry.kind == BackupEntry::Map) {
            if (!MapCatalog::validMapFile(entry.stagedPath))
                return QCoreApplication::translate("PlaceBackup", "Invalid offline map: %1").arg(entry.path);
            maps.append(entry);
        } else {
            if (!Tracks::canImportGpx(entry.stagedPath))
                return QCoreApplication::translate("PlaceBackup", "Invalid track GPX: %1").arg(entry.path);
            tracks.append(entry);
        }
    }
    return std::nullopt;
}

std::optional<QString> LocalBackupImport::RestorePlan::validateResources(
    const Dependencies &dependencies, const QTemporaryDir &styleValidation) const
{
    QSet<QString> mapNames;
    if (!maps.isEmpty() && QFileInfo(dependencies.mapDirectory).isSymLink())
        return QCoreApplication::translate("PlaceBackup", "The offline map directory must not be a symbolic link.");
    if (!maps.isEmpty()) {
        for (const auto &name : QDir(dependencies.mapDirectory).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))
            mapNames.insert(name.toCaseFolded());
    }
    for (const auto &entry : std::as_const(maps)) {
        const auto name = QFileInfo(entry.path).fileName();
        const auto key = name.toCaseFolded();
        if (dependencies.mapDirectory.isEmpty())
            return QCoreApplication::translate("PlaceBackup", "Offline maps are not available.");
        if (mapNames.contains(key) || QFileInfo::exists(QDir(dependencies.mapDirectory).filePath(name))
            || QFileInfo(QDir(dependencies.mapDirectory).filePath(name)).isSymLink())
            return QCoreApplication::translate("PlaceBackup", "Offline map already exists: %1").arg(name);
        mapNames.insert(key);
    }

    // Validate all styles against a private copy first; never replace an existing style.
    if (!styles.isEmpty()) {
        if (dependencies.styleDirectory.isEmpty() || QFileInfo(dependencies.styleDirectory).isSymLink() || !styleValidation.isValid())
            return QCoreApplication::translate("PlaceBackup", "Map styles are not available.");
        const QDir existing(dependencies.styleDirectory);
        for (const auto &name : existing.entryList({QStringLiteral("*.render.xml")}, QDir::Files | QDir::NoSymLinks)) {
            if (!QFile::copy(existing.filePath(name), styleValidation.filePath(name)))
                return QCoreApplication::translate("PlaceBackup", "Could not prepare map styles.");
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
                    return QCoreApplication::translate("PlaceBackup", "Map style already exists: %1").arg(name);
                if (!validator.importFile(QUrl::fromLocalFile(it->stagedPath), error).isEmpty()) {
                    it = pending.erase(it);
                    progress = true;
                } else {
                    ++it;
                }
            }
            if (!progress)
                return error;
        }
    }
    // Resource-only transactions can be recovered before the resource catalog is loaded.
    // Mixed restores also mutate other stores, so do not claim crash atomicity for them.
    if (hasResources() && (hasPersonalData() || !preservedGlobal.isEmpty()))
        return QCoreApplication::translate("PlaceBackup", "Restore map resources separately from other categories to protect existing data.");
    return std::nullopt;
}

// Capture provider identity before any store emits signals. A later replacement
// must neither receive the pending write nor have its state rolled back.
struct LocalBackupImport::HistoryRestore {
    explicit HistoryRestore(SearchHistory *source) : provider(source) {}

    QPointer<SearchHistory> provider;
    QList<SearchHistory::Entry> original;
    QByteArray written;
    bool restored = false;

    std::optional<QString> apply(SearchHistory *current, const QJsonArray &records, bool navigation)
    {
        if (records.isEmpty())
            return std::nullopt;
        QList<SearchHistory::Entry> planned;
        if (!provider || current != provider || !provider->planBackup(records, planned))
            return navigation ? QCoreApplication::translate("PlaceBackup", "Navigation history is not available.")
                              : QCoreApplication::translate("PlaceBackup", "Search history is not available.");
        original = provider->m_entries;
        written = SearchHistory::serialize(planned);
        if (!provider->save(std::move(planned)))
            return provider ? provider->error() : QString();
        restored = true;
        return std::nullopt;
    }

    bool rollback() const
    {
        if (!restored)
            return true;
        // Do not compensate over a newer model or file. This is a best-effort
        // check, not an atomic compare-and-swap against independent writers.
        if (!provider || SearchHistory::serialize(provider->m_entries) != written)
            return false;
        const QFileInfo target(provider->m_path);
        QFile file(provider->m_path);
        if (target.isSymLink() || !file.open(QIODevice::ReadOnly))
            return false;
        const auto contents = file.readAll();
        if (file.error() != QFileDevice::NoError || contents != written)
            return false;
        file.close();
        return provider->save(original);
    }
};

LocalBackupImport::LocalBackupImport(Dependencies dependencies, Completion completion)
    : m_dependencies(dependencies), m_completion(std::move(completion))
{
}

bool LocalBackupImport::finish(const QString &error, const QString &message)
{
    return m_completion({error, message});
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

    RestorePlan plan;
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
            plan.profiles = *decoded;
        }
    }

    const Categories categories{includeFavorites, includeTracks, includeSmartFolders, includeProfiles,
                                includeSearchHistory, includeStyles, includeMaps, includeAvoidedRoads,
                                includeNavigationHistory};
    if (const auto error = plan.select(items, categories, !m_dependencies.metadataFile.isEmpty()))
        return finish(*error);
    const QTemporaryDir staging;
    if (!plan.entries.isEmpty() && (!staging.isValid() || !stageEntries(path, staging, plan.entries)))
        return finish(QCoreApplication::translate("PlaceBackup", "Could not read the backup's files."));
    if (const auto error = plan.decode(m_dependencies))
        return finish(*error);
    return restore(plan);
}

bool LocalBackupImport::restore(RestorePlan &plan)
{
    if (!plan.hasPersonalData() && !plan.hasResources() && plan.roads.isEmpty()
        && (m_dependencies.metadataFile.isEmpty() || plan.preservedGlobal.isEmpty())) {
        // An explicitly selected, valid empty history or avoided-roads item is a successful no-op.
        // Do not touch any store or silently accept another empty category.
        if (plan.entries.size() == 1 && (plan.entries.first().kind == BackupEntry::SearchHistory
                                   || plan.entries.first().kind == BackupEntry::NavigationHistory
                                   || plan.entries.first().kind == BackupEntry::AvoidRoads)) {
            auto skipped = plan.unsupported.values();
            skipped.sort();
            return finish({}, skipped.isEmpty() ? QCoreApplication::translate("PlaceBackup", "Backup imported.") : QCoreApplication::translate("PlaceBackup", "Backup imported. Unsupported items were not restored: %1.").arg(skipped.join(QStringLiteral(", "))));
        }
        return finish(QCoreApplication::translate("PlaceBackup", "This backup has no supported items in the selected categories."));
    }
    if (!plan.roads.isEmpty()) {
        if (plan.hasPersonalData() || plan.hasResources() || !plan.preservedGlobal.isEmpty())
            return finish(QCoreApplication::translate("PlaceBackup", "Restore avoided roads separately from other categories to protect existing data."));
        QString error;
        QStringList skipped;
        if (!m_dependencies.routePlanner->restoreAvoidedRoads(plan.roads, skipped, error))
            return finish(error);
        for (const auto &item : std::as_const(plan.unsupported))
            skipped.append(item);
        skipped.removeDuplicates();
        skipped.sort();
        return finish({}, skipped.isEmpty() ? QCoreApplication::translate("PlaceBackup", "Backup imported.") : QCoreApplication::translate("PlaceBackup", "Backup imported. Unsupported items were not restored: %1.").arg(skipped.join(QStringLiteral(", "))));
    }

    QJsonObject metadata;
    if (!BackupMetadata::read(m_dependencies.metadataFile, metadata, true, maxManifestBytes))
        return finish(QCoreApplication::translate("PlaceBackup", "Could not read preserved backup metadata."));
    const auto originalMetadata = metadata;
    const bool metadataExisted = QFileInfo::exists(m_dependencies.metadataFile);
    bool metadataWritten = false;
    auto globalMetadata = metadata.value(QStringLiteral("global")).toObject();
    for (auto it = plan.preservedGlobal.begin(); it != plan.preservedGlobal.end(); ++it)
        globalMetadata.insert(it.key(), it.value());
    metadata.insert(QStringLiteral("global"), globalMetadata);
    auto trackMetadata = metadata.value(QStringLiteral("tracks")).toObject();

    const QTemporaryDir styleValidation;
    if (const auto error = plan.validateResources(m_dependencies, styleValidation))
        return finish(*error);
    auto *smartFolders = m_dependencies.tracks.smartFolders();
    const auto originalFolders = smartFolders->m_folders;
    HistoryRestore search(m_dependencies.searchHistory);
    HistoryRestore navigation(m_dependencies.navigationHistory);
    bool restoredSmartFolders = false;
    const int firstTrack = m_dependencies.tracks.rowCount();
    QStringList createdFolders;
    const auto rollback = [&] {
        bool removed = true;
        if (metadataWritten)
            removed = (metadataExisted ? BackupMetadata::write(m_dependencies.metadataFile, originalMetadata, maxManifestBytes)
                                       : QFile::remove(m_dependencies.metadataFile)) && removed;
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
        removed = search.rollback() && removed;
        removed = navigation.rollback() && removed;
        return removed;
    };
    if (plan.hasResources()) {
        const auto journal = m_dependencies.metadataFile.isEmpty() ? QString() : m_dependencies.metadataFile + QStringLiteral(".restore");
        ResourceRestore resourceRestore(journal, m_dependencies.mapDirectory, m_dependencies.styleDirectory);
        QList<ResourceRestore::Entry> styleEntries;
        QList<ResourceRestore::Entry> mapEntries;
        for (const auto &entry : std::as_const(plan.styles))
            styleEntries.append({entry.stagedPath, entry.path});
        for (const auto &entry : std::as_const(plan.maps))
            mapEntries.append({entry.stagedPath, entry.path});
        const auto error = resourceRestore.restore(styleEntries, mapEntries, rollback);
        if (!error.isEmpty())
            return finish(error);
    }
    for (const auto &entry : std::as_const(plan.tracks)) {
        const auto relative = entry.path.startsWith(tracksPrefix) ? entry.path.mid(tracksPrefix.size()) : QString();
        const auto separator = relative.lastIndexOf(u'/');
        const auto folder = separator < 0 ? QString() : relative.left(separator);
        if (!m_dependencies.tracks.ensureFolder(folder, createdFolders)
            || !m_dependencies.tracks.importGpx(QUrl::fromLocalFile(entry.stagedPath), folder)) {
            const auto error = m_dependencies.tracks.error();
            return finish(rollback() ? error : QCoreApplication::translate("PlaceBackup", "Import stopped. Some tracks could not be rolled back."));
        }
        const auto appearance = TrackAppearancePolicy::restoredAppearance(entry.color, entry.width);
        if (appearance.hasValue && !m_dependencies.tracks.setAppearance(
                m_dependencies.tracks.rowCount() - 1, appearance.color, appearance.width)) {
            const auto error = m_dependencies.tracks.error();
            return finish(rollback() ? error : QCoreApplication::translate("PlaceBackup", "Import stopped. Some tracks could not be rolled back."));
        }
        trackMetadata.insert(m_dependencies.tracks.fileName(m_dependencies.tracks.rowCount() - 1),
                             QJsonObject{{QStringLiteral("sha256"), BackupMetadata::fileDigest(entry.stagedPath)},
                                         {QStringLiteral("item"), entry.metadata}});
    }
    if (!m_dependencies.metadataFile.isEmpty() && (!plan.preservedGlobal.isEmpty() || !plan.tracks.isEmpty())) {
        metadata.insert(QStringLiteral("tracks"), trackMetadata);
        if (!BackupMetadata::write(m_dependencies.metadataFile, metadata, maxManifestBytes))
            return finish(rollback() ? QCoreApplication::translate("PlaceBackup", "Could not save preserved backup metadata.")
                                     : QCoreApplication::translate("PlaceBackup", "Import stopped. Some changes could not be rolled back."));
        metadataWritten = true;
    }
    if (!plan.smart.isEmpty()) {
        if (!smartFolders->importBackup(plan.smart)) {
            const auto error = smartFolders->error();
            return finish(rollback() ? error : QCoreApplication::translate("PlaceBackup", "Import stopped. Some changes could not be rolled back."));
        }
        restoredSmartFolders = true;
    }
    if (const auto error = search.apply(m_dependencies.searchHistory, plan.history, false))
        return finish(rollback() ? *error : QCoreApplication::translate("PlaceBackup", "Import stopped. Some changes could not be rolled back."));
    if (const auto error = navigation.apply(m_dependencies.navigationHistory, plan.navigationHistory, true))
        return finish(rollback() ? *error : QCoreApplication::translate("PlaceBackup", "Import stopped. Some changes could not be rolled back."));
    if (!plan.favorites.isEmpty() && !m_dependencies.favorites.importBackup(plan.favorites)) {
        const auto error = m_dependencies.favorites.error();
        return finish(rollback() ? error : QCoreApplication::translate("PlaceBackup", "Import stopped. Some changes could not be rolled back."));
    }
    if (!plan.profiles.isEmpty())
        m_dependencies.profiles->addProfiles(plan.profiles);
    if (!plan.unsupported.isEmpty()) {
        auto ignored = QStringList(plan.unsupported.cbegin(), plan.unsupported.cend());
        ignored.sort();
        const auto warning = QCoreApplication::translate("PlaceBackup", "Backup imported. Unsupported items or fields were not restored: %1.")
                                 .arg(ignored.join(QStringLiteral(", ")));
        return finish({}, !plan.hasResources() ? warning : warning + u' ' + QCoreApplication::translate("PlaceBackup", "Restart to load restored map resources."));
    }
    return finish({}, !plan.hasResources() ? QCoreApplication::translate("PlaceBackup", "Backup imported.") : QCoreApplication::translate("PlaceBackup", "Backup imported. Restart to load restored map resources."));
}
