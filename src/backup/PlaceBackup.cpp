#include <OsmAndCore/QtExtensions.h>

#include "PlaceBackup.h"

#include "settings/ApplicationProfiles.h"
#include "CloudGpx.h"
#include "LocalBackupExport.h"
#include "LocalBackupImport.h"
#include "BackupNaming.h"
#include "places/Favorites.h"
#include "map/MapStyles.h"
#include "offline-maps/MapCatalog.h"
#include "OsfArchive.h"
#include "ResourceRestore.h"
#include "search/SearchHistory.h"
#include "routing/RoutePlanner.h"
#include "tracks/Tracks.h"
#include "tracks/appearance/TrackAppearancePolicy.h"

#include <OsmAndCore/GpxDocument.h>

#include <QBuffer>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSet>
#include <QTemporaryDir>

#include <algorithm>
#include <utility>

namespace {
const auto favoritesType = QStringLiteral("FAVOURITES");
const auto tracksPrefix = QStringLiteral("tracks/");
using Gpx = OsmAnd::GpxDocument;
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
    return ResourceRestore::recover(journal, mapDirectory, styleDirectory);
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
    if (!history->importBackup(entries, true))
        return finish(tr("Could not import history."));
    QPointer<PlaceBackup> self(this);
    const bool imported = history->importBackup(entries);
    if (!self)
        return false;
    if (!imported)
        return finish(tr("Could not import history."));
    return finish({});
}

bool PlaceBackup::replaceCloudFavorites(const QByteArray &data, const QString &group,
                                        const std::function<bool()> &canContinue)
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
    QPointer<PlaceBackup> self(this);
    emit cloudFavoritesStaged();
    if (!self)
        return false;
    const bool authorized = !canContinue || canContinue();
    if (!self || !authorized)
        return false;
    const bool replaced = m_favorites.replaceCloudGroup(document, group);
    if (!self)
        return false;
    if (!replaced)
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
        item.name = BackupNaming::favoriteGroupFilename(key);
        for (const auto &other : m_favorites.groups()) {
            if (other != key && BackupNaming::favoriteGroupFilename(other) == item.name) {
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
    LocalBackupExport transaction({m_favorites, m_tracks, m_profiles, m_searchHistory, m_navigationHistory,
                                   m_routePlanner, m_styleDirectory, m_mapDirectory, m_metadataFile},
                                  [this](const LocalBackupExport::Result &result) { return finish(result.error, result.message); });
    return transaction.exportSelected(destination, favorites, tracks, smartFolders, profile, searchHistory, styles, maps, avoidedRoads, navigationHistory);
}

bool PlaceBackup::exportTracks(const QStringList &files, const QUrl &destination)
{
    LocalBackupExport transaction({m_favorites, m_tracks, m_profiles, m_searchHistory, m_navigationHistory,
                                   m_routePlanner, m_styleDirectory, m_mapDirectory, m_metadataFile},
                                  [this](const LocalBackupExport::Result &result) { return finish(result.error, result.message); });
    return transaction.exportTracks(files, destination);
}

bool PlaceBackup::importCloudGpx(const QString &path, bool favorites, const QString &folder,
                                 const CloudGpx::Appearance &appearance, bool &appearanceSaved,
                                 qint64 sourceTime, bool &timeSaved)
{
    QPointer<PlaceBackup> self(this);
    if (favorites) {
        const auto document = Gpx::loadFrom(path);
        if (!document || (document->points.isEmpty() && document->pointsGroups.isEmpty()))
            return finish(tr("The cloud file contains no valid favorites."));
        const bool imported = m_favorites.importBackup({document});
        if (!self)
            return false;
        if (!imported)
            return finish(m_favorites.error());
    } else {
        if (!Tracks::canImportGpx(path))
            return finish(tr("The cloud file contains no valid track geometry or waypoints."));
        QStringList created;
        QString importedFile;
        const bool folderReady = m_tracks.ensureFolder(folder, created);
        if (!self)
            return false;
        const bool imported = folderReady
            && m_tracks.importGpxWithSourceTime(QUrl::fromLocalFile(path), folder, sourceTime, timeSaved, &importedFile);
        if (!self)
            return false;
        if (!imported) {
            const auto error = m_tracks.error();
            for (auto it = created.crbegin(); it != created.crend(); ++it) {
                m_tracks.removeEmptyFolder(*it);
                if (!self)
                    return false;
            }
            return finish(error);
        }
        const bool wasImporting = std::exchange(m_importingCloudTrackSettings, true);
        const auto row = m_tracks.rowForFile(importedFile);
        const auto restoredAppearance = TrackAppearancePolicy::restoredAppearance(appearance.color, appearance.width);
        appearanceSaved = !restoredAppearance.hasValue
            || m_tracks.setAppearance(row, restoredAppearance.color, restoredAppearance.width);
        if (!self)
            return false;
        if (appearance.split) {
            const auto &split = *appearance.split;
            const bool splitSaved = m_tracks.setSplitOptions(row, split.type, split.interval);
            if (!self)
                return false;
            appearanceSaved = appearanceSaved && splitSaved;
        }
        m_importingCloudTrackSettings = wasImporting;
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
    LocalBackupImport transaction({m_favorites, m_tracks, m_profiles, m_searchHistory, m_navigationHistory,
                                   m_routePlanner, m_styleDirectory, m_mapDirectory, m_metadataFile},
                                   [this](const LocalBackupImport::Result &result) { return finish(result.error, result.message); });
    return transaction.importSelected(source, includeFavorites, includeTracks, includeSmartFolders, includeProfiles,
                                      includeSearchHistory, includeStyles, includeMaps, includeAvoidedRoads, includeNavigationHistory,
                                      &PlaceBackup::isImportFileName);
}

bool PlaceBackup::finish(const QString &error, const QString &result)
{
    m_error = error;
    m_result = result;
    emit resultChanged();
    return error.isEmpty();
}
