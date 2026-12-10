#include <OsmAndCore/QtExtensions.h>

#include "MapDownloads.h"
#include "NetworkConnection.h"
#include "places/LinkedGpxArchive.h"

#include <QDebug>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkReply>
#include <QPolygon>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStorageInfo>
#include <QTextDocument>
#include <QTimeZone>
#include <QtConcurrentRun>

#include <OsmAndCore/WorldRegion.h>
#include <OsmAndCore/WorldRegions.h>
#include <OsmAndCore/Utilities.h>

#include <algorithm>
#include <limits>
#include <utility>

namespace {
const auto mapFilter = QStringList{QStringLiteral("*.obf")};
const auto backupFolder = QStringLiteral("backup");
const auto liveFolder = QStringLiteral("live");
const auto monthlySuffix = QStringLiteral("_00.live.obf");

QString displayDescription(const QString &regionId, const QString &description)
{
    if (description.isEmpty() || !regionId.startsWith(QLatin1String("plugin:")))
        return description;

    // Android plugin descriptions contain HTML. The Linux labels show plain
    // text, and reading a description must not load its embedded resources.
    class DescriptionDocument final : public QTextDocument {
        QVariant loadResource(int, const QUrl &) override { return {}; }
    } document;
    document.setHtml(description);
    return document.toPlainText().remove(QChar::ObjectReplacementCharacter).trimmed();
}

QString existingStoragePath(const QString &path)
{
    auto directory = QDir::cleanPath(QDir(path).absolutePath());
    while (!QDir(directory).exists()) {
        const auto parent = QFileInfo(directory).absolutePath();
        if (parent == directory)
            break;
        directory = parent;
    }
    return directory;
}

QStringList localFiles(const QDir &directory)
{
    return directory.entryList(mapFilter, QDir::Files | QDir::Readable, QDir::Name);
}

QStringList localResources(const QDir &directory)
{
    return directory.entryList({QStringLiteral("*.obf"), QStringLiteral("*.stardb"), QStringLiteral("*.otf"),
                                QStringLiteral("*.sqlitedb"), QStringLiteral("*.tif"), QStringLiteral("*.tifsqlite"),
                                QStringLiteral("*_0.voice.zip")},
                               QDir::Files | QDir::Readable, QDir::Name);
}

QString liveSettingsKey(const QString &baseMap)
{
    const auto region = MapCatalog::liveRegion(baseMap).toCaseFolded();
    return region.isEmpty() ? QString() : QStringLiteral("liveUpdates/") + QString::fromLatin1(QUrl::toPercentEncoding(region));
}

}

MapDownloads::MapDownloads(QString directory, QUrl catalog, QUrl endpoint, QUrl liveIndex, QString packagedRegions)
    : m_directory(QDir(directory).absolutePath()), m_catalog(std::move(catalog)),
      m_endpoint(std::move(endpoint)), m_liveIndex(std::move(liveIndex))
{
    const auto configured = qEnvironmentVariable("OSMLIN_REGIONS_FILE");
    m_explicitRegionBoundariesPath = !configured.isEmpty();
    m_regionBoundariesPath = configured.isEmpty() ? QDir(m_directory).filePath(QStringLiteral("regions.ocbf")) : configured;
    m_packagedRegionsPath = packagedRegions.isEmpty()
        ? QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("../share/osmlin/regions.ocbf"))
        : std::move(packagedRegions);
    loadRegionBoundaries();
    m_network.setTransferTimeout(30000);
    connect(&m_installer, &QFutureWatcher<QString>::finished, this, [this] {
        auto error = m_installer.result();
        if (m_cancelled)
            error.clear();
        if (m_weatherReplacementPending) {
            m_finishWeatherReplacement(error.isEmpty() && !m_cancelled);
            m_weatherReplacementPending = false;
        }
        if (error.isEmpty() && !m_cancelled) {
            if (!m_installing.incremental) {
                rememberInstalledSource(m_installing);
                checkInstalledMaps();
                emit mapInstalled(QUrl::fromLocalFile(localPath(m_installing)));
            }
            refreshLiveMaps();
        }
        finishDownload(error);
    });
    m_liveTimer.setSingleShot(true);
    connect(&m_liveTimer, &QTimer::timeout, this, &MapDownloads::checkDueLiveUpdates);
    updateRows();
    refreshLiveMaps();
}

QVariantMap MapDownloads::storageSummary() const
{
    QFileInfo directory(m_directory);
    // On first use, the maps directory may not exist yet. Only use its data
    // directory, so an unavailable storage location cannot show another volume.
    if (!directory.exists() && !directory.isSymLink())
        directory.setFile(directory.absolutePath());
    if (!directory.isDir() || !directory.isReadable())
        return {};

    const QStorageInfo storage(directory.absoluteFilePath());
    const auto total = storage.bytesTotal();
    const auto available = storage.bytesAvailable();
    if (!storage.isValid() || !storage.isReady() || total <= 0 || available < 0 || available > total)
        return {};

    return {{QStringLiteral("freeSpace"), QLocale().formattedDataSize(available)},
            {QStringLiteral("usedFraction"), 1.0 - double(available) / double(total)}};
}

void MapDownloads::loadRegionBoundaries()
{
    QList<std::shared_ptr<const OsmAnd::WorldRegion>> regions;
    const auto load = [&regions](const QString &path) {
        regions.clear();
        return QFileInfo(path).isFile()
            && OsmAnd::WorldRegions(path).loadWorldRegions(&regions) && !regions.isEmpty();
    };
    m_regionBoundariesAvailable = load(m_regionBoundariesPath)
        || (!m_explicitRegionBoundariesPath && load(m_packagedRegionsPath));
    if (m_regionBoundariesAvailable) {
        m_regions.clear();
        m_regionBoundaries.clear();
        for (const auto &region : regions) {
            const auto title = region->localizedNames.value(QLocale().name(),
                region->localizedNames.value(QLocale().name().section(u'_', 0, 0), region->nativeName));
            m_regions.append({region->fullRegionName, region->parentRegionName,
                              title.isEmpty() ? region->regionName : title, region->downloadName});
            QList<QList<QPoint>> boundaries;
            const auto appendBoundary = [&boundaries](const auto &polygon) {
                if (polygon.size() < 3)
                    return;
                QList<QPoint> points;
                points.reserve(polygon.size());
                for (const auto &point : polygon)
                    points.append(QPoint(point.x, point.y));
                boundaries.append(std::move(points));
            };
            appendBoundary(region->polygon);
            for (const auto &polygon : region->additionalPolygons)
                appendBoundary(polygon);
            m_regions.last().boundaries = boundaries;
            if (region->regionMap && !region->downloadName.isEmpty())
                m_regionBoundaries[region->downloadName.toCaseFolded()].append(boundaries);
        }
    }
    m_officialRegions = m_regions;
}

void MapDownloads::downloadRegionBoundaries()
{
    if (m_regionReply)
        return;
    m_regionDownloadData.clear();
    m_regionDownloadError.clear();
    QNetworkRequest request(m_regionDownloadUrl);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    m_regionReply = m_network.get(request);
    auto *reply = m_regionReply;
    constexpr qsizetype maxSize = 32 * 1024 * 1024;
    connect(reply, &QIODevice::readyRead, this, [this, reply] {
        constexpr qsizetype limit = 32 * 1024 * 1024;
        if (reply->bytesAvailable() > limit - m_regionDownloadData.size()) {
            m_regionDownloadError = tr("Region data exceeds the download size limit.");
            reply->abort();
            return;
        }
        m_regionDownloadData += reply->readAll();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        if (m_regionDownloadError.isEmpty() && reply->error() != QNetworkReply::NoError)
            m_regionDownloadError = reply->errorString();
        if (m_regionDownloadError.isEmpty()) {
            const auto remaining = reply->readAll();
            if (remaining.size() > maxSize - m_regionDownloadData.size())
                m_regionDownloadError = tr("Region data exceeds the download size limit.");
            else
                m_regionDownloadData += remaining;
        }
        if (m_regionDownloadError.isEmpty()) {
            const auto directory = QFileInfo(m_regionBoundariesPath).absolutePath();
            QTemporaryFile staged(QDir(directory).filePath(".regions-XXXXXX"));
            if (!QDir().mkpath(directory) || !staged.open()
                || staged.write(m_regionDownloadData) != m_regionDownloadData.size() || !staged.flush()) {
                m_regionDownloadError = tr("Could not stage region data.");
            } else {
                QList<std::shared_ptr<const OsmAnd::WorldRegion>> regions;
                const bool parsed = OsmAnd::WorldRegions(staged.fileName()).loadWorldRegions(&regions);
                bool usable = false;
                for (const auto &region : regions) {
                    if (!region->regionMap || region->downloadName.trimmed().isEmpty())
                        continue;
                    if (region->polygon.size() >= 3) {
                        usable = true;
                        break;
                    }
                    for (const auto &polygon : region->additionalPolygons) {
                        if (polygon.size() >= 3) {
                            usable = true;
                            break;
                        }
                    }
                    if (usable)
                        break;
                }
                if (!parsed || !usable) {
                    m_regionDownloadError = tr("Downloaded region data is invalid.");
                } else {
                    QSaveFile output(m_regionBoundariesPath);
                    if (!output.open(QIODevice::WriteOnly)
                        || output.write(m_regionDownloadData) != m_regionDownloadData.size() || !output.commit())
                        m_regionDownloadError = tr("Could not install region data.");
                    else {
                        loadRegionBoundaries();
                        rebuildCatalog();
                        updateRows();
                        emit regionBoundariesChanged();
                        emit regionChanged();
                        emit downloadedRegionsChanged();
                    }
                }
            }
        }
        m_regionDownloadData.clear();
        m_regionReply = nullptr;
        reply->deleteLater();
        emit regionDownloadChanged();
    });
    emit regionDownloadChanged();
}

MapDownloads::~MapDownloads()
{
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
    }
    m_installer.waitForFinished();
}

int MapDownloads::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_rows.size();
}

QVariant MapDownloads::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid))
        return {};
    const auto &row = m_rows.at(index.row());
    const auto &entry = row.entry;
    switch (role) {
    case IsRegion: return !row.regionId.isEmpty();
    case RegionId: return row.regionId;
    case Title: return entry.title;
    case ArchiveName: return entry.catalogId();
    case LocalUrl: {
        if (!row.regionId.isEmpty() || entry.fileName.isEmpty())
            return QUrl();
        const auto path = localPath(entry);
        return !row.backedUp && QFileInfo::exists(path) ? QUrl::fromLocalFile(path) : QUrl();
    }
    case Size:
        return entry.downloadSize > 0 ? QLocale().formattedDataSize(entry.downloadSize) : QString();
    case LocalSize:
        return row.localSize >= 0 ? QLocale().formattedDataSize(row.localSize) : QString();
    case UpdateAvailable: return !row.backedUp && m_updates.contains(entry.fileName);
    case FileName: return entry.fileName;
    case BackedUp: return row.backedUp;
    case TypeLabel: return entry.type == MapCatalog::Type::Standard ? QString() : MapCatalog::typeLabel(entry.type);
    case SourceName: return entry.sourceName;
    case SubName: {
        QStringList names;
        if (!entry.firstSubName.isEmpty())
            names.append(entry.firstSubName);
        if (!entry.secondSubName.isEmpty())
            names.append(entry.secondSubName);
        return names.join(QStringLiteral(" • "));
    }
    case LocalGroup: {
        QString group;
        switch (entry.type) {
        case MapCatalog::Type::Standard: group = tr("Standard maps"); break;
        case MapCatalog::Type::Roads: group = tr("Roads only"); break;
        case MapCatalog::Type::Contours: group = tr("Terrain"); break;
        case MapCatalog::Type::Depth: group = tr("Nautical maps"); break;
        case MapCatalog::Type::DepthContour: group = tr("Nautical maps"); break;
        case MapCatalog::Type::Wikipedia:
        case MapCatalog::Type::Travel: group = tr("Wikipedia and travel maps"); break;
        case MapCatalog::Type::StarMap: group = tr("Star maps"); break;
        case MapCatalog::Type::Font: group = tr("Fonts"); break;
        case MapCatalog::Type::Hillshade:
        case MapCatalog::Type::Slope:
        case MapCatalog::Type::GeoTiff: group = tr("Terrain"); break;
        case MapCatalog::Type::Sqlite: group = tr("Online maps"); break;
        case MapCatalog::Type::Gpx: group = tr("GPX tracks"); break;
        case MapCatalog::Type::Weather: group = tr("Weather forecasts"); break;
        case MapCatalog::Type::Voice: group = tr("Recorded voices"); break;
        }
        return row.backedUp ? tr("Backed up · %1").arg(group) : tr("Installed · %1").arg(group);
    }
    case LiveAvailable: return m_view == LocalMaps && !row.backedUp && !MapCatalog::liveRegion(entry.fileName).isEmpty();
    default: return {};
    }
}

QHash<int, QByteArray> MapDownloads::roleNames() const
{
    return {{Title, "mapTitle"}, {ArchiveName, "archiveName"}, {LocalUrl, "localUrl"},
            {Size, "sizeLabel"}, {UpdateAvailable, "updateAvailable"}, {FileName, "fileName"},
            {BackedUp, "backedUp"}, {TypeLabel, "typeLabel"}, {LiveAvailable, "liveAvailable"},
            {IsRegion, "isRegion"}, {RegionId, "regionId"}, {SubName, "subName"}, {LocalSize, "localSizeLabel"},
            {LocalGroup, "localGroup"}, {SourceName, "sourceName"}};
}

QString MapDownloads::filter() const { return m_filter; }
QString MapDownloads::error() const
{
    const auto persistenceError = m_liveSchedulePending
        ? tr("Could not save the live update schedule.") : QString();
    if (m_error.isEmpty())
        return persistenceError;
    return persistenceError.isEmpty() ? m_error : m_error + QLatin1Char('\n') + persistenceError;
}
QString MapDownloads::activity() const { return m_activity; }
qreal MapDownloads::progress() const { return m_progress; }
bool MapDownloads::canCancel() const { return (m_reply || m_installControl) && !m_cancelled; }
MapDownloads::View MapDownloads::view() const { return m_view; }
int MapDownloads::catalogType() const { return int(m_catalogType); }
int MapDownloads::updateCount() const { return m_updates.size(); }
int MapDownloads::drawerUpdateCount() const { return m_drawerUpdateCount; }
QString MapDownloads::regionTitle() const
{
    if (m_regionPath.isEmpty() || m_catalogType == MapCatalog::Type::StarMap || m_catalogType == MapCatalog::Type::Font
        || m_catalogType == MapCatalog::Type::Gpx)
        return {};
    for (const auto &region : m_regions)
        if (region.id == m_regionPath.constLast())
            return region.title;
    return {};
}
QString MapDownloads::regionDescription() const
{
    if (m_regionPath.isEmpty() || m_catalogType == MapCatalog::Type::StarMap || m_catalogType == MapCatalog::Type::Font
        || m_catalogType == MapCatalog::Type::Gpx)
        return {};
    for (const auto &region : m_regions)
        if (region.id == m_regionPath.constLast())
            return displayDescription(region.id, region.description);
    return {};
}
bool MapDownloads::canGoBack() const { return m_catalogType != MapCatalog::Type::StarMap && m_catalogType != MapCatalog::Type::Font && m_catalogType != MapCatalog::Type::Gpx && !m_regionPath.isEmpty(); }

void MapDownloads::setRegions(const QList<Region> &regions)
{
    m_officialRegions = regions;
    m_regionPath.clear();
    rebuildCatalog();
    updateRows();
    emit regionChanged();
}

void MapDownloads::setPluginCatalog(const QString &owner, PluginCatalog catalog)
{
    ++m_catalogRevision;
    if (catalog.entries.isEmpty()) {
        const auto prefix = QStringLiteral("plugin:") + owner + u'/';
        m_updateQueue.erase(std::remove_if(m_updateQueue.begin(), m_updateQueue.end(),
                                         [&prefix](const auto &entry) {
                                             return entry.regionId.startsWith(prefix);
                                         }), m_updateQueue.end());
        if (m_installing.regionId.startsWith(prefix) && (m_reply || m_installControl))
            cancel();
    }
    if (catalog.entries.isEmpty())
        m_pluginCatalogs.remove(owner);
    else
        m_pluginCatalogs.insert(owner, std::move(catalog));
    rebuildCatalog();
    for (const auto &entry : m_entries)
        if (entry.type != MapCatalog::Type::Gpx && !entry.sourceName.isEmpty()
            && (QFileInfo::exists(localPath(entry))
                || QFileInfo::exists(QDir(m_directory).filePath(backupFolder + u'/' + entry.fileName))))
            rememberInstalledSource(entry);
    while (!m_regionPath.isEmpty()
           && std::none_of(m_regions.cbegin(), m_regions.cend(), [this](const Region &region) {
               return region.id == m_regionPath.constLast();
           }))
        m_regionPath.removeLast();
    checkInstalledMaps();
    emit regionChanged();
}

void MapDownloads::rebuildCatalog()
{
    ++m_catalogRevision;
    m_regions = m_officialRegions;
    m_entries = m_officialEntries;
    QSet<QString> voices;
    for (const auto &entry : std::as_const(m_entries))
        if (entry.type == MapCatalog::Type::Voice)
            voices.insert(entry.fileName);
    auto owners = m_pluginCatalogs.keys();
    std::sort(owners.begin(), owners.end());
    for (const auto &owner : std::as_const(owners)) {
        const auto &catalog = m_pluginCatalogs[owner];
        m_regions.append(catalog.regions);
        for (const auto &entry : catalog.entries) {
            // Voice packages keep their plain file name, so the first owner keeps it and an
            // installed file is never offered for replacement by a different owner.
            if (entry.type == MapCatalog::Type::Voice && voices.contains(entry.fileName))
                continue;
            if (entry.type == MapCatalog::Type::Voice && QFileInfo::exists(localPath(entry))) {
                const auto key = QStringLiteral("downloads/installedSource/")
                    + QString::fromLatin1(QUrl::toPercentEncoding(entry.fileName));
                const auto owner = m_settings ? m_settings->value(key).toMap().value(QStringLiteral("regionId")).toString()
                                              : QString();
                if (owner != entry.regionId)
                    continue;
            }
            if (entry.type == MapCatalog::Type::Voice)
                voices.insert(entry.fileName);
            m_entries.append(entry);
        }
    }
}

void MapDownloads::enterRegion(const QString &id)
{
    if (m_view != AllMaps || !m_filter.simplified().isEmpty())
        return;
    for (const auto &row : m_rows) {
        if (!id.isEmpty() && row.regionId == id) {
            m_regionPath.append(id);
            saveBrowsePath();
            updateRows();
            emit regionChanged();
            return;
        }
    }
}

void MapDownloads::backRegion()
{
    if (m_regionPath.isEmpty())
        return;
    m_regionPath.removeLast();
    saveBrowsePath();
    updateRows();
    emit regionChanged();
}

bool MapDownloads::restoreBrowsePath(const QStringList &path)
{
    if (m_view != AllMaps || m_wikipediaSelection || !m_filter.simplified().isEmpty())
        return false;
    QString current;
    for (const auto &id : path) {
        const auto rows = regionRows(current);
        if (id.isEmpty() || std::none_of(rows.cbegin(), rows.cend(), [&id](const Row &row) {
            return row.regionId == id;
        }))
            return false;
        current = id;
    }
    if (m_regionPath != path) {
        m_regionPath = path;
        updateRows();
        emit regionChanged();
    }
    return true;
}

bool MapDownloads::isStandardBrowse() const
{
    return m_view == AllMaps && m_catalogType == MapCatalog::Type::Standard
        && !m_wikipediaSelection && m_filter.simplified().isEmpty();
}

void MapDownloads::saveBrowsePath()
{
    if (m_settings && m_rememberBrowsePath && isStandardBrowse())
        m_settings->setValue(QStringLiteral("downloads/browsePath"), m_regionPath);
}

void MapDownloads::restoreSavedBrowsePath()
{
    if (!m_settings || !m_catalogLoaded || !m_rememberBrowsePath || !isStandardBrowse())
        return;
    auto path = m_settings->value(QStringLiteral("downloads/browsePath")).toStringList();
    const auto saved = path;
    while (!restoreBrowsePath(path))
        path.removeLast();
    if (path != saved)
        saveBrowsePath();
}

void MapDownloads::openBrowser()
{
    if (m_wikipediaSelection || (!m_rememberBrowsePath && m_catalogType != MapCatalog::Type::Standard))
        browseStandardMaps();
    m_rememberBrowsePath = true;
    restoreSavedBrowsePath();
}

QString MapDownloads::recoverableDownload() const
{
    return recoverableDownloads().value(0);
}

QStringList MapDownloads::recoverableDownloads() const
{
    if (!m_settings)
        return {};
    auto ids = m_settings->value(QStringLiteral("downloads/recoverableCatalogIds")).toStringList();
    const auto legacy = m_settings->value(QStringLiteral("downloads/recoverableCatalogId")).toString();
    if (!legacy.isEmpty() && !ids.contains(legacy))
        ids.prepend(legacy);
    ids.removeAll(QString());
    ids.removeDuplicates();
    return ids;
}

void MapDownloads::saveRecoverableDownloads(const QStringList &ids)
{
    m_settings->setValue(QStringLiteral("downloads/recoverableCatalogIds"), ids);
    m_settings->remove(QStringLiteral("downloads/recoverableCatalogId"));
    m_settings->sync();
}

bool MapDownloads::retryRecoverableDownload()
{
    const auto id = recoverableDownload();
    if (id.isEmpty() || !m_activity.isEmpty())
        return false;
    if (std::none_of(m_entries.cbegin(), m_entries.cend(), [&id](const auto &entry) {
            return entry.catalogId() == id && !entry.deprecated;
        })) {
        m_error = tr("This map is unavailable in the current catalog. Refresh the catalog and try again.");
        emit stateChanged();
        return false;
    }
    download(id);
    return m_recoverableActive || m_pendingLowSpaceDownload == id || m_duplicatePendingId == id;
}

void MapDownloads::discardRecoverableDownload()
{
    if (!m_settings || m_recoverableActive)
        return;
    auto ids = recoverableDownloads();
    if (!ids.isEmpty())
        ids.removeFirst();
    saveRecoverableDownloads(ids);
    emit stateChanged();
}

QStringList MapDownloads::catalogTypes() const
{
    using MapCatalog::Type;
    return {MapCatalog::typeLabel(Type::Standard), MapCatalog::typeLabel(Type::Roads),
            MapCatalog::typeLabel(Type::Contours), MapCatalog::typeLabel(Type::Wikipedia),
            MapCatalog::typeLabel(Type::Depth), MapCatalog::typeLabel(Type::Travel),
            MapCatalog::typeLabel(Type::StarMap), MapCatalog::typeLabel(Type::Font),
            MapCatalog::typeLabel(Type::Hillshade), MapCatalog::typeLabel(Type::Slope),
            MapCatalog::typeLabel(Type::Sqlite), MapCatalog::typeLabel(Type::DepthContour),
            MapCatalog::typeLabel(Type::GeoTiff), MapCatalog::typeLabel(Type::Gpx),
            MapCatalog::typeLabel(Type::Weather), MapCatalog::typeLabel(Type::Voice)};
}

QVariantMap MapDownloads::itemDetails(const QString &archiveName) const
{
    const auto item = std::find_if(m_entries.cbegin(), m_entries.cend(), [&archiveName](const auto &entry) {
        return !archiveName.isEmpty() && entry.catalogId() == archiveName;
    });
    if (item == m_entries.cend()
        || std::any_of(std::next(item), m_entries.cend(), [&archiveName](const auto &entry) {
            return entry.catalogId() == archiveName;
        }))
        return {};
    const auto path = localPath(*item);
    return {{QStringLiteral("title"), item->title},
            {QStringLiteral("archiveName"), item->catalogId()},
            {QStringLiteral("fileName"), item->fileName},
            {QStringLiteral("type"), MapCatalog::typeLabel(item->type)},
            {QStringLiteral("description"), displayDescription(item->regionId, item->description)},
            {QStringLiteral("descriptionLinks"), item->descriptionLinks},
            {QStringLiteral("regionId"), item->regionId},
            {QStringLiteral("downloadActionLabel"), item->downloadActionLabel},
            {QStringLiteral("sourceName"), item->sourceName},
            {QStringLiteral("deprecated"), item->deprecated},
            {QStringLiteral("firstSubName"), item->firstSubName},
            {QStringLiteral("secondSubName"), item->secondSubName},
            {QStringLiteral("downloadSize"), item->downloadSize > 0 ? QLocale().formattedDataSize(item->downloadSize) : QString()},
            {QStringLiteral("installedSize"), item->installedSize > 0 ? QLocale().formattedDataSize(item->installedSize) : QString()},
            {QStringLiteral("timestamp"), item->timestamp > 0 ? QDateTime::fromMSecsSinceEpoch(item->timestamp) : QDateTime()},
            {QStringLiteral("installed"), QFileInfo::exists(path)},
            {QStringLiteral("updateAvailable"), m_updates.contains(item->fileName)},
            {QStringLiteral("localUrl"), QFileInfo::exists(path) ? QUrl::fromLocalFile(path) : QUrl()}};
}

bool MapDownloads::isStandardMap(const QUrl &file) const
{
    const auto name = file.fileName();
    return file.isLocalFile() && name.endsWith(QLatin1String(".obf"), Qt::CaseInsensitive)
        && MapCatalog::fileType(name) == MapCatalog::Type::Standard;
}

QList<QUrl> MapDownloads::installedMaps() const
{
    QList<QUrl> maps;
    const QDir directory(m_directory);
    for (const auto &name : localFiles(directory))
        if (name.endsWith(QLatin1String(".obf"), Qt::CaseInsensitive)
            && MapCatalog::fileType(name) != MapCatalog::Type::Travel)
            maps.append(QUrl::fromLocalFile(directory.absoluteFilePath(name)));
    auto patches = m_liveMaps.keys();
    std::sort(patches.begin(), patches.end());
    maps.append(patches);
    return maps;
}

QVariantList MapDownloads::installedRasterSources() const
{
    QVariantList sources;
    const QDir directory(m_directory);
    for (const auto &name : directory.entryList({QStringLiteral("*.sqlitedb")},
                                                  QDir::Files | QDir::Readable | QDir::NoSymLinks, QDir::Name))
        sources.append(QVariantMap{{QStringLiteral("title"), MapCatalog::fileTitle(name)},
                                   {QStringLiteral("url"), QUrl::fromLocalFile(directory.absoluteFilePath(name))}});
    return sources;
}

QList<QUrl> MapDownloads::installedElevationFiles() const
{
    QList<QUrl> files;
    const QDir directory(m_directory);
    for (const auto &name : directory.entryList({QStringLiteral("*.tif")},
                                                  QDir::Files | QDir::Readable | QDir::NoSymLinks, QDir::Name)) {
        const auto path = directory.absoluteFilePath(name);
        if (MapCatalog::validElevationFile(path))
            files.append(QUrl::fromLocalFile(path));
    }
    return files;
}

QList<MapDownloads::DownloadedRegion> MapDownloads::downloadedRegions() const
{
    QList<DownloadedRegion> regions;
    if (m_regionBoundaries.isEmpty())
        return regions;

    QSet<QString> seen;
    const auto append = [&](const QString &fileName, DownloadedRegion::State state) {
        if (MapCatalog::fileType(fileName) != MapCatalog::Type::Standard)
            return;
        const auto key = MapCatalog::liveRegion(fileName).toCaseFolded();
        const auto boundaries = m_regionBoundaries.constFind(key);
        if (boundaries == m_regionBoundaries.cend() || boundaries->isEmpty() || seen.contains(key))
            return;
        seen.insert(key);
        regions.append(DownloadedRegion{state, *boundaries});
    };
    const QDir directory(m_directory);
    for (const auto &name : localFiles(directory))
        append(name, m_updates.contains(name) ? DownloadedRegion::UpdateAvailable : DownloadedRegion::Installed);
    for (const auto &name : localFiles(QDir(directory.filePath(backupFolder))))
        append(name, DownloadedRegion::BackedUp);
    return regions;
}

void MapDownloads::refreshLiveMaps()
{
    const QDir directory(m_directory);
    const QFileInfo liveDir(directory.filePath(liveFolder));
    QHash<QUrl, qint64> current;
    if (!liveDir.isSymLink() && liveDir.isDir()) {
        QHash<QString, qint64> baseDates;
        const QDir live(liveDir.absoluteFilePath());
        const auto patches = localFiles(live);
        QSet<QString> regions;
        for (const auto &patch : patches)
            regions.insert(MapCatalog::livePatchRegion(patch).toCaseFolded());
        for (const auto &name : localFiles(directory)) {
            const auto region = MapCatalog::liveRegion(name).toCaseFolded();
            if (region.isEmpty() || !regions.contains(region))
                continue;
            const auto timestamp = MapCatalog::installedTimestamp(directory.filePath(name));
            const auto previous = baseDates.value(region, std::numeric_limits<qint64>::max());
            if (timestamp > 0)
                baseDates.insert(region, std::min(previous, timestamp));
        }

        QHash<QString, qint64> monthDates;
        for (const auto &patch : patches) {
            const auto region = MapCatalog::livePatchRegion(patch).toCaseFolded();
            const auto base = baseDates.value(region);
            const auto path = live.absoluteFilePath(patch);
            if (base <= 0 || QFileInfo(path).isSymLink())
                continue;
            const auto timestamp = MapCatalog::liveTimestamp(path);
            if (timestamp <= base)
                continue;
            if (patch.endsWith(monthlySuffix, Qt::CaseInsensitive))
                monthDates.insert(patch.chopped(monthlySuffix.size()).toCaseFolded(), timestamp);
            current.insert(QUrl::fromLocalFile(path), timestamp);
        }
        for (auto it = current.begin(); it != current.end();) {
            const auto name = QFileInfo(it.key().toLocalFile()).fileName();
            if (!name.endsWith(monthlySuffix, Qt::CaseInsensitive)
                && monthDates.value(name.chopped(monthlySuffix.size()).toCaseFolded()) >= it.value())
                it = current.erase(it);
            else
                ++it;
        }
    }

    const auto previous = std::exchange(m_liveMaps, std::move(current));
    for (auto it = previous.cbegin(); it != previous.cend(); ++it) {
        if (!m_liveMaps.contains(it.key()))
            emit mapRemoved(it.key());
    }
    for (auto it = m_liveMaps.cbegin(); it != m_liveMaps.cend(); ++it) {
        if (previous.value(it.key()) != it.value())
            emit mapInstalled(it.key());
    }
}

void MapDownloads::setFilter(const QString &filter)
{
    m_wikipediaSelection = false;
    if (m_filter == filter)
        return;
    m_filter = filter;
    updateRows();
    emit filterChanged();
}

void MapDownloads::setView(View view)
{
    if (view != AllMaps)
        m_wikipediaSelection = false;
    if (m_view == view)
        return;
    m_view = view;
    updateRows();
    emit viewChanged();
}

void MapDownloads::setLocalSort(LocalSort sort)
{
    if ((sort != Name && sort != LargestFirst && sort != NameDescending) || m_localSort == sort)
        return;
    m_localSort = sort;
    if (m_settings)
        m_settings->setValue(QStringLiteral("downloads/localSort"), int(sort));
    updateRows();
    emit localSortChanged();
}

void MapDownloads::setCatalogType(int type)
{
    if (type != int(MapCatalog::Type::Wikipedia))
        m_wikipediaSelection = false;
    if (type < int(MapCatalog::Type::Standard) || type > int(MapCatalog::Type::Voice)
        || type == int(m_catalogType))
        return;
    m_catalogType = MapCatalog::Type(type);
    updateRows();
    emit catalogTypeChanged();
    emit regionChanged();
}

void MapDownloads::selectWikipedia()
{
    m_wikipediaSelection = false;
    setCatalogType(int(MapCatalog::Type::Wikipedia));
    updateRows();
}

void MapDownloads::selectWikipediaAt(const QPointF &location, const QString &search)
{
    selectMapAt(location, search, MapCatalog::Type::Wikipedia);
}

void MapDownloads::selectStandardMapAt(const QPointF &location, const QString &search)
{
    selectMapAt(location, search, MapCatalog::Type::Standard);
}

bool MapDownloads::selectNearbyStandardMaps(const QPointF &location)
{
    selectMapAt(location, {}, MapCatalog::Type::Standard);
    if (m_wikipediaRegions.isEmpty()) {
        browseStandardMaps();
        return false;
    }
    return true;
}

void MapDownloads::browseStandardMaps()
{
    m_rememberBrowsePath = false;
    setView(AllMaps);
    setFilter({});
    setCatalogType(int(MapCatalog::Type::Standard));
    m_wikipediaSelection = false;
    m_regionPath.clear();
    updateRows();
    emit regionChanged();
}

QVariantMap MapDownloads::neededTravelMaps(const QVariantList &articles) const
{
    QVariantList needed;
    if (std::none_of(m_regions.cbegin(), m_regions.cend(), [](const Region &region) {
            return !region.boundaries.isEmpty();
        }))
        return {{QStringLiteral("status"), QStringLiteral("regions")}, {QStringLiteral("items"), needed}};
    if (m_entries.isEmpty())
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
        const auto location = locationValue.toPointF();
        if (!qIsFinite(location.x()) || !qIsFinite(location.y()) || qAbs(location.x()) > 180
            || qAbs(location.y()) > 85.05112878) {
            ++unresolved;
            continue;
        }
        const auto point = OsmAnd::Utilities::convertLatLonTo31({location.y(), location.x()});
        QSet<QString> names;
        for (const auto &region : m_regions) {
            for (const auto &boundary : region.boundaries) {
                if (!QPolygon(boundary).containsPoint(QPoint(point.x, point.y), Qt::OddEvenFill))
                    continue;
                auto id = region.id;
                QSet<QString> visited;
                while (!id.isEmpty() && !visited.contains(id)) {
                    visited.insert(id);
                    const auto it = std::find_if(m_regions.cbegin(), m_regions.cend(), [&id](const Region &r) {
                        return r.id == id;
                    });
                    if (it == m_regions.cend())
                        break;
                    if (!it->downloadName.isEmpty())
                        names.insert(it->downloadName.toCaseFolded());
                    id = it->parent;
                }
                break;
            }
        }
        bool incomplete = names.isEmpty();
        for (const auto type : {MapCatalog::Type::Standard, MapCatalog::Type::Wikipedia}) {
            const MapCatalog::Entry *best = nullptr;
            for (const auto &entry : m_entries) {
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

void MapDownloads::selectMapAt(const QPointF &location, const QString &search, MapCatalog::Type type)
{
    m_rememberBrowsePath = false;
    m_wikipediaRegions.clear();
    m_wikipediaSearch = search.simplified();
    if (qIsFinite(location.x()) && qIsFinite(location.y()) && qAbs(location.x()) <= 180
        && qAbs(location.y()) <= 85.05112878) {
        const auto point = OsmAnd::Utilities::convertLatLonTo31({location.y(), location.x()});
        for (const auto &region : m_regions) {
            for (const auto &boundary : region.boundaries) {
                if (QPolygon(boundary).containsPoint(QPoint(point.x, point.y), Qt::OddEvenFill)) {
                    auto id = region.id;
                    QSet<QString> visited;
                    while (!id.isEmpty() && !visited.contains(id)) {
                        visited.insert(id);
                        const auto it = std::find_if(m_regions.cbegin(), m_regions.cend(), [&id](const Region &r) {
                            return r.id == id;
                        });
                        if (it == m_regions.cend())
                            break;
                        if (!it->downloadName.isEmpty())
                            m_wikipediaRegions.append(it->downloadName.toCaseFolded());
                        id = it->parent;
                    }
                    break;
                }
            }
        }
    }
    setView(AllMaps);
    setFilter({});
    setCatalogType(int(type));
    m_regionPath.clear();
    m_selectionType = type;
    m_wikipediaSelection = true;
    updateRows();
    emit regionChanged();
}

QVariantMap MapDownloads::weatherRegionAt(const QPointF &location) const
{
    if (!qIsFinite(location.x()) || !qIsFinite(location.y()) || qAbs(location.x()) > 180
        || qAbs(location.y()) > 85.05112878)
        return {};

    const auto point = OsmAnd::Utilities::convertLatLonTo31({location.y(), location.x()});
    const QPoint position(point.x, point.y);
    const Region *selected = nullptr;
    qint64 smallest = std::numeric_limits<qint64>::max();
    for (const auto &region : m_regions) {
        for (const auto &boundary : region.boundaries) {
            const QPolygon polygon(boundary);
            const auto rectangle = polygon.boundingRect();
            const auto area = qint64(rectangle.width()) * rectangle.height();
            if (area < smallest && polygon.containsPoint(position, Qt::OddEvenFill)) {
                selected = &region;
                smallest = area;
            }
        }
    }
    if (!selected)
        return {};

    const auto regionRect = [](const Region &region) {
        QRect rect;
        for (const auto &boundary : region.boundaries) {
            const auto part = QPolygon(boundary).boundingRect();
            if (!part.isEmpty())
                rect = rect.isEmpty() ? part : rect.united(part);
        }
        return rect;
    };
    const auto parentRect = regionRect(*selected);
    QList<QRect> rectangles;
    if (!parentRect.isEmpty())
        rectangles.append(parentRect);
    for (const auto &region : m_regions) {
        if (region.id == selected->id)
            continue;
        auto parent = region.parent;
        QSet<QString> visited;
        while (!parent.isEmpty() && parent != selected->id && !visited.contains(parent)) {
            visited.insert(parent);
            const auto ancestor = std::find_if(m_regions.cbegin(), m_regions.cend(), [&parent](const Region &r) {
                return r.id == parent;
            });
            parent = ancestor == m_regions.cend() ? QString() : ancestor->parent;
        }
        if (parent != selected->id)
            continue;
        const auto childRect = regionRect(region);
        if (!childRect.isEmpty() && (parentRect.isEmpty() || !parentRect.contains(childRect)))
            rectangles.append(childRect);
    }
    QVariantList bounds;
    for (const auto &rect : rectangles) {
        const auto topLeft = OsmAnd::Utilities::convert31ToLatLon({rect.left(), rect.top()});
        const auto bottomRight = OsmAnd::Utilities::convert31ToLatLon({rect.right(), rect.bottom()});
        bounds.append(QRectF(QPointF(topLeft.longitude, bottomRight.latitude),
                             QPointF(bottomRight.longitude, topLeft.latitude)));
    }
    return {{QStringLiteral("id"), selected->id},
            {QStringLiteral("title"), selected->title},
            {QStringLiteral("bounds"), bounds}};
}

QString MapDownloads::localPath(const MapCatalog::Entry &entry) const
{
    const QDir directory(m_directory);
    if (entry.type == MapCatalog::Type::Gpx)
        return QDir(directory.filePath(QStringLiteral("../tracks"))).filePath(
            entry.subfolder.isEmpty() ? entry.fileName : entry.subfolder + u'/' + entry.fileName);
    return directory.filePath(entry.incremental ? liveFolder + u'/' + entry.fileName : entry.fileName);
}

void MapDownloads::rememberInstalledSource(const MapCatalog::Entry &entry)
{
    if (!m_settings || entry.fileName.isEmpty())
        return;
    const auto key = QStringLiteral("downloads/installedSource/")
        + QString::fromLatin1(QUrl::toPercentEncoding(entry.fileName));
    QVariantMap metadata = m_settings->value(key).toMap();
    const auto retain = [&metadata](const QString &key, const QVariant &value) {
        if (!value.toString().isEmpty())
            metadata.insert(key, value);
    };
    retain(QStringLiteral("name"), entry.title);
    retain(QStringLiteral("source"), entry.sourceName);
    retain(QStringLiteral("firstSubName"), entry.firstSubName);
    retain(QStringLiteral("secondSubName"), entry.secondSubName);
    retain(QStringLiteral("regionId"), entry.regionId);
    retain(QStringLiteral("sourceUrl"), entry.sourceUrl);
    retain(QStringLiteral("description"), entry.description);
    retain(QStringLiteral("downloadActionLabel"), entry.downloadActionLabel);
    if (entry.type == MapCatalog::Type::Gpx) {
        retain(QStringLiteral("catalogId"), entry.catalogId());
    }
    if (entry.type == MapCatalog::Type::Hillshade || entry.type == MapCatalog::Type::Slope
        || entry.type == MapCatalog::Type::Sqlite || entry.type == MapCatalog::Type::DepthContour)
        metadata.insert(QStringLiteral("resourceType"), int(entry.type));
    m_settings->setValue(key, metadata);
    m_settings->sync();
}

void MapDownloads::restoreInstalledSource(MapCatalog::Entry &entry) const
{
    if (!m_settings || entry.fileName.isEmpty())
        return;
    const auto key = QStringLiteral("downloads/installedSource/")
        + QString::fromLatin1(QUrl::toPercentEncoding(entry.fileName));
    const auto metadata = m_settings->value(key).toMap();
    const auto type = metadata.value(QStringLiteral("resourceType"), int(entry.type)).toInt();
    if (entry.type == MapCatalog::Type::Sqlite
        && (type == int(MapCatalog::Type::Hillshade) || type == int(MapCatalog::Type::Slope)
            || type == int(MapCatalog::Type::Sqlite)))
        entry.type = MapCatalog::Type(type);
    if (entry.type == MapCatalog::Type::Standard && type == int(MapCatalog::Type::DepthContour))
        entry.type = MapCatalog::Type::DepthContour;
    const auto title = metadata.value(QStringLiteral("name")).toString();
    if (!title.isEmpty())
        entry.title = title;
    entry.sourceName = metadata.value(QStringLiteral("source")).toString();
    entry.firstSubName = metadata.value(QStringLiteral("firstSubName")).toString();
    entry.secondSubName = metadata.value(QStringLiteral("secondSubName")).toString();
    entry.regionId = metadata.value(QStringLiteral("regionId")).toString();
    entry.sourceUrl = metadata.value(QStringLiteral("sourceUrl")).toUrl();
    entry.description = metadata.value(QStringLiteral("description")).toString();
    entry.downloadActionLabel = metadata.value(QStringLiteral("downloadActionLabel")).toString();
}

void MapDownloads::updateRows()
{
    beginResetModel();
    m_rows.clear();
    QSet<QString> catalogFiles;
    if (m_wikipediaSelection && m_view == AllMaps && m_catalogType == m_selectionType) {
        QList<Row> candidates;
        const auto matchesRegion = [this](const QString &name) {
            return m_wikipediaRegions.contains(name.toCaseFolded());
        };
        for (const auto &entry : m_entries) {
            catalogFiles.insert(entry.fileName);
            if (entry.type == m_selectionType
                && matchesRegion(entry.archiveName.section(QStringLiteral("_2."), 0, 0)))
                candidates.append({entry});
        }
        for (const auto &name : localFiles(QDir(m_directory))) {
            const auto suffix = m_selectionType == MapCatalog::Type::Wikipedia
                ? QStringLiteral(".wiki.obf") : QStringLiteral(".obf");
            if (!catalogFiles.contains(name) && MapCatalog::fileType(name) == m_selectionType
                && matchesRegion(name.left(name.size() - suffix.size())))
                candidates.append(Row{{MapCatalog::fileTitle(name), {}, name, 0, 0, 0, m_selectionType}});
        }
        // Android's article lookup prefers an installed index, otherwise the
        // smallest matching index. Unknown sizes sort after known sizes.
        std::stable_sort(candidates.begin(), candidates.end(), [this](const Row &a, const Row &b) {
            const bool aInstalled = QFileInfo::exists(localPath(a.entry));
            const bool bInstalled = QFileInfo::exists(localPath(b.entry));
            if (aInstalled != bInstalled)
                return aInstalled;
            const auto aSize = a.entry.installedSize;
            const auto bSize = b.entry.installedSize;
            if ((aSize > 0) != (bSize > 0))
                return aSize > 0;
            return aSize > 0 && aSize < bSize;
        });
        if (candidates.isEmpty() && !m_wikipediaSearch.isEmpty()) {
            for (const auto &entry : m_entries)
                if (entry.type == m_selectionType
                    && entry.title.contains(m_wikipediaSearch, Qt::CaseInsensitive))
                    candidates.append({entry});
            for (const auto &name : localFiles(QDir(m_directory)))
                if (!catalogFiles.contains(name) && MapCatalog::fileType(name) == m_selectionType
                    && MapCatalog::fileTitle(name).contains(m_wikipediaSearch, Qt::CaseInsensitive))
                    candidates.append(Row{{MapCatalog::fileTitle(name), {}, name, 0, 0, 0, m_selectionType}});
        }
        // An empty destination selection must stay empty: falling through to
        // the general catalog presents unrelated regions as matches.
        m_rows = candidates;
        endResetModel();
        return;
    }
    const auto filter = m_filter.simplified();
    if (m_view == AllMaps && m_catalogType != MapCatalog::Type::StarMap && m_catalogType != MapCatalog::Type::Font && m_catalogType != MapCatalog::Type::Gpx
        && filter.isEmpty() && !m_regions.isEmpty()) {
        const auto current = m_regionPath.isEmpty() ? QString() : m_regionPath.constLast();
        m_rows = regionRows(current);
        for (const auto &entry : m_entries)
            catalogFiles.insert(entry.fileName);
    } else if (m_view != LocalMaps) {
        for (const auto &entry : m_entries) {
            catalogFiles.insert(entry.fileName);
            if ((m_view == AllMaps ? entry.type == m_catalogType && !entry.deprecated
                                   : m_updates.contains(entry.fileName))
                && entry.title.contains(filter, Qt::CaseInsensitive))
                m_rows.append({entry});
        }
    }
    const auto appendLocal = [&](const QDir &directory, bool backedUp) {
        if (m_view == AllMaps && m_catalogType != MapCatalog::Type::StarMap && m_catalogType != MapCatalog::Type::Font && m_catalogType != MapCatalog::Type::Gpx
            && filter.isEmpty() && !m_regionPath.isEmpty() && !m_regions.isEmpty())
            return;
        for (const auto &name : localResources(directory)) {
            const auto type = MapCatalog::fileType(name);
            if (catalogFiles.contains(name))
                continue;
            auto entry = MapCatalog::Entry{MapCatalog::fileTitle(name), {}, name, 0, 0, 0, type};
            restoreInstalledSource(entry);
            if (m_view == AllMaps && entry.type != m_catalogType)
                continue;
            if (m_view == LocalMaps) {
                for (const auto &candidate : m_entries) {
                    if (candidate.fileName == name) {
                        auto current = candidate;
                        if (current.sourceName.isEmpty()) current.sourceName = entry.sourceName;
                        if (current.firstSubName.isEmpty()) current.firstSubName = entry.firstSubName;
                        if (current.secondSubName.isEmpty()) current.secondSubName = entry.secondSubName;
                        if (current.description.isEmpty()) current.description = entry.description;
                        if (current.sourceUrl.isEmpty()) current.sourceUrl = entry.sourceUrl;
                        entry = std::move(current);
                        break;
                    }
                }
            }
            if (entry.title.contains(filter, Qt::CaseInsensitive))
                m_rows.append({entry, backedUp});
        }
    };
    if (m_view != Updates) {
        const QDir directory(m_directory);
        appendLocal(directory, false);
        if (m_view == LocalMaps)
            appendLocal(QDir(directory.filePath(backupFolder)), true);
        const QDir tracks(directory.filePath(QStringLiteral("../tracks")));
        const auto appendTracks = [&](const QDir &folder, bool backedUp) {
            for (const auto &name : folder.entryList({QStringLiteral("*.gpx")},
                        QDir::Files | QDir::Readable | QDir::NoSymLinks, QDir::Name)) {
                if (m_view == AllMaps && (m_catalogType != MapCatalog::Type::Gpx || catalogFiles.contains(name)))
                    continue;
                auto entry = MapCatalog::Entry{MapCatalog::fileTitle(name), {}, name, 0, 0, 0, MapCatalog::Type::Gpx};
                restoreInstalledSource(entry);
                for (const auto &candidate : m_entries)
                    if (candidate.type == MapCatalog::Type::Gpx && candidate.fileName == name) {
                        entry = candidate;
                        break;
                    }
                if (entry.title.contains(filter, Qt::CaseInsensitive))
                    m_rows.append({entry, backedUp});
            }
        };
        appendTracks(tracks, false);
        if (m_view == LocalMaps)
            appendTracks(QDir(directory.filePath(backupFolder)), true);
    }
    if (m_view == LocalMaps) {
        const auto groupOrder = [](MapCatalog::Type type) {
            switch (type) {
            case MapCatalog::Type::Standard: return 0;
            case MapCatalog::Type::Roads: return 1;
            case MapCatalog::Type::Contours: return 2;
            case MapCatalog::Type::Depth: return 3;
            case MapCatalog::Type::DepthContour: return 3;
            case MapCatalog::Type::Wikipedia:
            case MapCatalog::Type::Travel: return 4;
            case MapCatalog::Type::StarMap: return 5;
            case MapCatalog::Type::Font: return 6;
            case MapCatalog::Type::Hillshade:
            case MapCatalog::Type::Slope:
            case MapCatalog::Type::GeoTiff: return 2;
            case MapCatalog::Type::Sqlite: return 7;
            case MapCatalog::Type::Gpx: return 8;
            case MapCatalog::Type::Weather: return 9;
            case MapCatalog::Type::Voice: return 10;
            }
            return 5;
        };
        for (auto &row : m_rows) {
            const auto path = row.backedUp ? QDir(m_directory).filePath(backupFolder + u'/' + row.entry.fileName)
                                           : localPath(row.entry);
            const QFileInfo file(path);
            row.localSize = file.isFile() ? file.size() : -1;
        }
        std::stable_sort(m_rows.begin(), m_rows.end(), [&](const Row &a, const Row &b) {
            if (a.backedUp != b.backedUp)
                return !a.backedUp;
            const auto left = groupOrder(a.entry.type), right = groupOrder(b.entry.type);
            if (left != right)
                return left < right;
            if (m_localSort == LargestFirst && a.localSize != b.localSize)
                return a.localSize > b.localSize;
            const auto comparison = a.entry.title.compare(b.entry.title, Qt::CaseInsensitive);
            return m_localSort == NameDescending ? comparison > 0 : comparison < 0;
        });
    }
    endResetModel();
}

QList<MapDownloads::Row> MapDownloads::regionRows(const QString &current) const
{
    QHash<QString, Region> byId;
    QHash<QString, QString> byDownload;
    for (const auto &region : m_regions) {
        if (region.id.isEmpty())
            continue;
        byId.insert(region.id, region);
        if (!region.downloadName.isEmpty())
            byDownload.insert(region.downloadName.toCaseFolded(), region.id);
    }

    QList<Row> maps;
    QSet<QString> groups;
    for (const auto &entry : m_entries) {
        if (entry.type != m_catalogType || entry.deprecated)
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

void MapDownloads::changeLocalMap(const QString &name, bool backedUp, LocalOperation operation)
{
    if (!m_activity.isEmpty() || downloadConfirmationPending() || !validLocalOperation(name, backedUp, operation))
        return;

    m_error = applyLocalOperation(name, backedUp, operation);
    if (m_error.isEmpty()) {
        QList<QUrl> changedActiveMaps;
        if (operation == Restore || !backedUp)
            changedActiveMaps.append(QUrl::fromLocalFile(localPath({{}, {}, name, 0, 0, 0, MapCatalog::fileType(name)})));
        publishLocalOperations(changedActiveMaps, operation, MapCatalog::fileType(name) == MapCatalog::Type::Gpx);
    }
    emit stateChanged();
}

bool MapDownloads::validLocalOperation(const QString &name, bool backedUp, LocalOperation operation)
{
    return QFileInfo(name).fileName() == name
        && (name.endsWith(QLatin1String(".obf"), Qt::CaseInsensitive)
            || name.endsWith(QLatin1String(".stardb"), Qt::CaseInsensitive)
             || name.endsWith(QLatin1String(".otf"), Qt::CaseInsensitive)
             || name.endsWith(QLatin1String(".tif"), Qt::CaseInsensitive)
             || name.endsWith(QLatin1String(".gpx"), Qt::CaseInsensitive)
              || name.endsWith(QLatin1String(".tifsqlite"), Qt::CaseInsensitive)
              || name.endsWith(QLatin1String("_0.voice.zip"), Qt::CaseInsensitive)
            || name.endsWith(QLatin1String(".sqlitedb"), Qt::CaseInsensitive))
        && (operation == Delete || operation == (backedUp ? Restore : Backup));
}

QString MapDownloads::applyLocalOperation(const QString &name, bool backedUp, LocalOperation operation)
{
    const QDir directory(m_directory);
    if (MapCatalog::fileType(name) == MapCatalog::Type::Gpx
        && (QFileInfo::exists(directory.filePath(QStringLiteral("../markers.json.gpx-journal")))
            || QFileInfo(directory.filePath(QStringLiteral("../markers.json.gpx-journal"))).isSymLink()))
        return tr("Could not recover linked map markers; the track was not changed.");
    if (!backedUp && m_localOperationGuard) {
        const auto path = localPath({{}, {}, name, 0, 0, 0, MapCatalog::fileType(name)});
        const auto error = m_localOperationGuard(QUrl::fromLocalFile(path));
        if (!error.isEmpty())
            return error;
    }
    if (!backedUp && operation == Delete && MapCatalog::fileType(name) == MapCatalog::Type::Gpx) {
        QFile markers(directory.filePath(QStringLiteral("../markers.json")));
        if (markers.exists()) {
            if (!markers.open(QIODevice::ReadOnly))
                return tr("Could not check linked map markers; the track was not changed.");
            QJsonParseError parseError;
            const auto document = QJsonDocument::fromJson(markers.readAll(), &parseError);
            if (parseError.error != QJsonParseError::NoError || (!document.isObject() && !document.isArray()))
                return tr("Could not check linked map markers; the track was not changed.");
            const auto root = document.object();
            if (document.isObject() && (!root.value(QStringLiteral("markers")).isArray()
                || (root.contains(QStringLiteral("trackGroups"))
                    && !root.value(QStringLiteral("trackGroups")).isObject())))
                return tr("Could not check linked map markers; the track was not changed.");
            if (root.value(QStringLiteral("trackGroups")).toObject().contains(name))
                return tr("Disable linked waypoint markers before moving or deleting this track.");
            const auto entries = document.isArray() ? document.array() : root.value(QStringLiteral("markers")).toArray();
            for (const auto &entry : entries)
                if (entry.toObject().value(QStringLiteral("trackFile")).toString() == name)
                    return tr("Disable linked waypoint markers before moving or deleting this track.");
        }
    }
    const QFileInfo backupDir(directory.filePath(backupFolder));
    const auto activePath = localPath({{}, {}, name, 0, 0, 0, MapCatalog::fileType(name)});
    const auto backupPath = QDir(backupDir.absoluteFilePath()).filePath(name);
    QFile file(backedUp ? backupPath : activePath);
    const auto destination = backedUp ? activePath : backupPath;
    if (MapCatalog::fileType(name) == MapCatalog::Type::Gpx
        && QFileInfo(QFileInfo(activePath).absolutePath()).isSymLink())
        return tr("The tracks folder must not be a symbolic link.");
    if (backupDir.isSymLink() && (backedUp || operation == Backup))
        return tr("The map backup folder must not be a symbolic link.");
    if (operation == Backup && !directory.mkpath(backupFolder))
        return tr("Could not create the map backup folder.");
    if (operation == Restore && !QDir().mkpath(QFileInfo(activePath).absolutePath()))
        return tr("Could not create the resource directory.");
    if (MapCatalog::fileType(name) == MapCatalog::Type::Gpx
        && (operation != Delete || backedUp)) {
        if (QFileInfo::exists(directory.filePath(QStringLiteral("../markers.json.history-journal"))))
            return tr("Could not check linked map markers; the track was not changed.");
        QString error;
        const auto store = directory.filePath(QStringLiteral("../markers.json"));
        if (!LinkedGpxArchive::operate(store, name, file.fileName(),
                                       operation == Delete ? QString() : destination,
                                       operation == Backup ? 0 : operation == Restore ? 1 : 2, &error)) {
            if (QFileInfo::exists(store + QStringLiteral(".gpx-journal"))
                && !QFileInfo::exists(file.fileName())) {
                if (!LinkedGpxArchive::recover(store)) {
                    emit gpxMetadataChanged();
                    return error;
                }
                emit localOperationsRefreshing();
                if (operation == Restore)
                    emit mapInstalled(QUrl::fromLocalFile(activePath));
                else if (!backedUp)
                    emit mapRemoved(QUrl::fromLocalFile(activePath));
                emit gpxMetadataChanged();
            }
            return error;
        }
        return {};
    }
    if (!(operation == Delete ? file.remove() : file.rename(destination)))
        return file.errorString();
    return {};
}

void MapDownloads::setLocalOperationGuard(std::function<QString(const QUrl &)> guard)
{
    m_localOperationGuard = std::move(guard);
}

void MapDownloads::setWeatherReplacementHooks(std::function<StagedValidator(const QUrl &)> begin,
                                               std::function<void(bool)> finish)
{
    m_beginWeatherReplacement = std::move(begin);
    m_finishWeatherReplacement = std::move(finish);
}

void MapDownloads::publishLocalOperations(const QList<QUrl> &changedActiveMaps, LocalOperation operation, bool gpxChanged)
{
    checkInstalledMaps();
    if (gpxChanged)
        emit localOperationsRefreshing();
    for (const auto &url : changedActiveMaps) {
        if (operation == Restore)
            emit mapInstalled(url);
        else
            emit mapRemoved(url);
    }
    if (gpxChanged)
        emit gpxMetadataChanged();
    refreshLiveMaps();
}

QVariantMap MapDownloads::changeLocalMaps(const QVariantList &items, LocalOperation operation)
{
    QVariantList failures;
    QVariantList succeeded;
    QList<QUrl> changedActiveMaps;
    bool gpxChanged = false;
    const QDir directory(m_directory);
    for (const auto &item : items) {
        const auto map = item.toMap();
        const auto name = map.value(QStringLiteral("name")).toString();
        const auto backedUp = map.value(QStringLiteral("backedUp")).toBool();
        QString error;
        if (!m_activity.isEmpty() || downloadConfirmationPending())
            error = tr("Another map operation is in progress.");
        else if (!validLocalOperation(name, backedUp, operation))
            error = tr("Invalid map or operation.");
        else
            error = applyLocalOperation(name, backedUp, operation);
        if (error.isEmpty()) {
            gpxChanged |= MapCatalog::fileType(name) == MapCatalog::Type::Gpx;
            succeeded.append(item);
            if (operation == Restore || !backedUp)
                changedActiveMaps.append(QUrl::fromLocalFile(localPath({{}, {}, name, 0, 0, 0, MapCatalog::fileType(name)})));
        } else {
            failures.append(QVariantMap{{QStringLiteral("name"), name},
                                        {QStringLiteral("backedUp"), backedUp},
                                        {QStringLiteral("error"), error}});
        }
    }
    if (!succeeded.isEmpty()) {
        m_error.clear();
        publishLocalOperations(changedActiveMaps, operation, gpxChanged);
        emit stateChanged();
    }
    return {{QStringLiteral("succeeded"), succeeded}, {QStringLiteral("failures"), failures}};
}

void MapDownloads::checkInstalledMaps()
{
    const auto previousCount = m_updates.size();
    QSet<QString> activeUpdates;
    m_updates.clear();
    for (const auto &entry : m_entries) {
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
        const QFileInfo backupFile(QDir(m_directory).filePath(backupFolder + u'/' + entry.fileName));
        const auto backup = backupFile.isFile() ? backupFile.lastModified().toMSecsSinceEpoch() : 0;
        // Android compares both active and backup index dates at UTC-minute
        // precision. A matching backup already has this catalog version.
        if ((installed > 0 || backup > 0) && installed / 60000 != entry.timestamp / 60000
            && (backup <= 0 || backup / 60000 != entry.timestamp / 60000)) {
            m_updates.insert(entry.fileName);
            // Plugin catalog entries carry a direct download URL. The drawer
            // counts active updates only from the primary network catalog.
            if (m_catalogFromNetwork && installed > 0 && entry.sourceUrl.isEmpty())
                activeUpdates.insert(entry.fileName);
        }
    }
    updateRows();
    if (m_updates.size() != previousCount)
        emit updateCountChanged();
    setDrawerUpdateCount(activeUpdates.size());
    if (!m_regionBoundaries.isEmpty())
        emit downloadedRegionsChanged();
}

void MapDownloads::setDrawerUpdateCount(int count)
{
    if (m_drawerUpdateCount == count)
        return;
    m_drawerUpdateCount = count;
    emit drawerUpdateCountChanged();
}

void MapDownloads::refresh()
{
    fetchIndex(m_catalog, tr("Loading map catalog…"));
}

void MapDownloads::setSettings(QSettings &settings)
{
    m_settings = &settings;
    bool validSort = false;
    const auto savedSort = settings.value(QStringLiteral("downloads/localSort"), int(Name)).toInt(&validSort);
    const auto localSort = validSort && (savedSort == int(LargestFirst) || savedSort == int(NameDescending))
        ? static_cast<LocalSort>(savedSort) : Name;
    const bool localSortChangedOnLoad = m_localSort != localSort;
    m_localSort = localSort;
    emit automaticLiveUpdatesChanged();
    for (const auto &entry : m_entries)
        if (entry.type != MapCatalog::Type::Gpx && !entry.sourceName.isEmpty()
            && (QFileInfo::exists(localPath(entry))
                || QFileInfo::exists(QDir(m_directory).filePath(backupFolder + u'/' + entry.fileName))))
            rememberInstalledSource(entry);
    updateRows();
    if (localSortChangedOnLoad)
        emit localSortChanged();
    m_liveTimer.start(0);
}

bool MapDownloads::automaticLiveUpdates() const
{
    return !m_settings || m_settings->value(QStringLiteral("liveUpdates/enabled"), true).toBool();
}

void MapDownloads::setAutomaticLiveUpdates(bool enabled)
{
    if (!m_settings || automaticLiveUpdates() == enabled)
        return;
    m_settings->setValue(QStringLiteral("liveUpdates/enabled"), enabled);
    emit automaticLiveUpdatesChanged();
    if (enabled)
        m_liveTimer.start(0);
}

void MapDownloads::runDueLiveUpdatesOnce()
{
    if (m_liveOneShot)
        return;
    m_liveOneShotFailed = false;
    m_liveOneShot = true;
    m_liveTimer.start(0);
}

void MapDownloads::setAvailableSpaceProvider(std::function<qint64(const QString &)> provider)
{
    m_availableSpace = std::move(provider);
}

void MapDownloads::setWifiConnectionProvider(std::function<bool()> provider)
{
    m_wifiConnected = std::move(provider);
}

void MapDownloads::setMeteredConnectionProvider(std::function<bool()> provider)
{
    m_meteredConnection = std::move(provider);
}

bool MapDownloads::rejectChangedBatch(quint64 revision, const QSet<QString> &updates)
{
    if (revision == m_catalogRevision && updates == m_updates)
        return false;
    m_error = tr("The available updates changed. Review them and try Update all again.");
    emit stateChanged();
    return true;
}

bool MapDownloads::rejectChangedManualCatalog(quint64 revision)
{
    if (!revision || revision == m_catalogRevision)
        return false;
    m_duplicateApprovedId.clear();
    m_error = tr("The catalog changed. Select the map again.");
    emit stateChanged();
    return true;
}

bool MapDownloads::deferMeteredDownload(std::function<void()> resume, quint64 catalogRevision)
{
    if (m_pendingMeteredDownload)
        return true;
    if (m_meteredDownloadConfirmed)
        return false;
    const bool metered = m_meteredConnection ? m_meteredConnection()
        : (!m_endpoint.isLocalFile() && m_endpoint.host() != QLatin1String("127.0.0.1")
           && NetworkConnection::meteredOrCellular());
    if (rejectChangedManualCatalog(catalogRevision))
        return true;
    if (!metered)
        return false;
    m_pendingMeteredDownload = std::move(resume);
    m_pendingMeteredRevision = catalogRevision;
    emit meteredDownloadConfirmationRequested();
    return true;
}

void MapDownloads::confirmMeteredDownload(bool accepted)
{
    auto resume = std::exchange(m_pendingMeteredDownload, {});
    const auto revision = std::exchange(m_pendingMeteredRevision, 0);
    if (accepted && resume && !rejectChangedManualCatalog(revision)) {
        m_meteredDownloadConfirmed = true;
        resume();
    } else if (resume) {
        m_duplicateApprovedId.clear();
    }
    if (resume && m_liveOneShot && m_activity.isEmpty())
        m_liveTimer.start(0);
}

bool MapDownloads::downloadConfirmationPending() const
{
    return !m_pendingLowSpaceDownload.isEmpty() || m_pendingLowSpaceBatch || !m_duplicatePendingId.isEmpty();
}

void MapDownloads::confirmLowSpaceDownload(bool accepted)
{
    const auto id = std::exchange(m_pendingLowSpaceDownload, {});
    const auto revision = std::exchange(m_pendingLowSpaceRevision, 0);
    const bool batch = std::exchange(m_pendingLowSpaceBatch, false);
    const auto batchRevision = std::exchange(m_pendingBatchCatalogRevision, 0);
    const auto batchUpdates = std::exchange(m_pendingBatchUpdates, {});
    if (accepted && !id.isEmpty() && !rejectChangedManualCatalog(revision)) {
        m_approvedLowSpaceDownload = id;
        download(id);
        m_approvedLowSpaceDownload.clear();
    } else if (accepted && batch && !rejectChangedBatch(batchRevision, batchUpdates)) {
        m_approvedLowSpaceBatch = true;
        updateAll();
        m_approvedLowSpaceBatch = false;
    } else if (!id.isEmpty()) {
        m_duplicateApprovedId.clear();
    }
    if ((!id.isEmpty() || batch) && m_liveOneShot && m_activity.isEmpty())
        m_liveTimer.start(0);
}

bool MapDownloads::hasDuplicateMap(const MapCatalog::Entry &entry) const
{
    if (entry.incremental || !entry.sourceUrl.isEmpty()
        || (entry.type != MapCatalog::Type::Standard && entry.type != MapCatalog::Type::Roads)
        || QFileInfo::exists(localPath(entry)))
        return false;
    const auto region = MapCatalog::liveRegion(entry.fileName);
    if (region.isEmpty())
        return false;
    const auto suffix = entry.type == MapCatalog::Type::Standard ? QStringLiteral(".road.obf")
                                                                : QStringLiteral(".obf");
    return QFileInfo(QDir(m_directory).filePath(region + suffix)).isFile();
}

void MapDownloads::confirmDuplicateMap(bool accepted)
{
    const auto id = std::exchange(m_duplicatePendingId, {});
    const auto revision = std::exchange(m_duplicatePendingRevision, 0);
    if (id.isEmpty())
        return;
    if (accepted && revision != m_catalogRevision) {
        m_duplicateApprovedId.clear();
        m_error = tr("The catalog changed. Select the map again.");
        emit stateChanged();
        if (m_liveOneShot && m_activity.isEmpty())
            m_liveTimer.start(0);
        return;
    }
    if (accepted && m_activity.isEmpty() && !downloadConfirmationPending() && !m_pendingMeteredDownload) {
        m_duplicateApprovedId = id;
        download(id);
    }
    if (m_liveOneShot && m_activity.isEmpty())
        m_liveTimer.start(0);
}

LiveUpdateSchedule::Preferences MapDownloads::livePreferences(const QString &key) const
{
    if (!m_settings || key.isEmpty())
        return {};
    return LiveUpdateSchedule::readPreferences(m_settings->value(key + u"/frequency").toInt(),
        m_settings->value(key + u"/timeOfDay", LiveUpdateSchedule::Night).toInt(),
        m_settings->value(key + u"/wifiOnly").toBool());
}

QVariantMap MapDownloads::liveUpdatePreferences(const QString &baseMap) const
{
    const auto key = liveSettingsKey(baseMap);
    const auto preferences = livePreferences(key);
    const auto lastSuccessful = m_settings && !key.isEmpty()
        ? m_settings->value(key + u"/lastSuccessful").toDateTime() : QDateTime();
    const auto nextCheck = preferences.frequency != LiveUpdateSchedule::Off
        ? LiveUpdateSchedule::nextAttempt(readLiveSchedule(key)) : QDateTime();
    const auto region = MapCatalog::liveRegion(baseMap);
    const auto timestamp = region.isEmpty() ? 0 : liveDataTimestamp(baseMap, region);
    return {{QStringLiteral("frequency"), int(preferences.frequency)},
        {QStringLiteral("timeOfDay"), int(preferences.timeOfDay)},
        {QStringLiteral("wifiOnly"), preferences.wifiOnly},
        {QStringLiteral("lastSuccessful"), lastSuccessful},
        {QStringLiteral("nextCheck"), nextCheck},
        {QStringLiteral("dataThrough"), timestamp > 0
             ? QDateTime::fromMSecsSinceEpoch(timestamp, QTimeZone::UTC) : QDateTime()}};
}

void MapDownloads::setLiveUpdatePreferences(const QString &baseMap, int frequency, int timeOfDay, bool wifiOnly)
{
    const auto key = liveSettingsKey(baseMap);
    if (!m_settings || key.isEmpty() || !QFileInfo(QDir(m_directory).filePath(baseMap)).isFile())
        return;
    const auto preferences = LiveUpdateSchedule::readPreferences(frequency, timeOfDay, wifiOnly);
    const auto previous = livePreferences(key);
    if (preferences.frequency == previous.frequency && preferences.timeOfDay == previous.timeOfDay
        && preferences.wifiOnly == previous.wifiOnly)
        return;

    m_settings->setValue(key + u"/frequency", int(preferences.frequency));
    m_settings->setValue(key + u"/timeOfDay", int(preferences.timeOfDay));
    m_settings->setValue(key + u"/wifiOnly", preferences.wifiOnly);
    if (preferences.frequency != previous.frequency || preferences.timeOfDay != previous.timeOfDay) {
        const auto now = QDateTime::currentDateTime();
        const auto oldSchedule = readLiveSchedule(key);
        const bool pendingInitial = oldSchedule.retry.isValid() && oldSchedule.retries == 0;
        const bool immediate = preferences.frequency != LiveUpdateSchedule::Off
            && (previous.frequency == LiveUpdateSchedule::Off || pendingInitial);
        writeLiveSchedule(key, LiveUpdateSchedule::initialCheck(now, preferences, immediate));
    } else {
        // A network restriction change does not alter the schedule, but it
        // still needs the same checked persistence and retry as schedule edits.
        syncLiveSchedule();
    }
    m_liveTimer.start(0);
}

LiveUpdateSchedule::Check MapDownloads::readLiveSchedule(const QString &key) const
{
    return {m_settings->value(key + u"/next").toDateTime(), m_settings->value(key + u"/retry").toDateTime(),
            std::clamp(m_settings->value(key + u"/retries").toInt(), 0, 2),
            m_settings->value(key + u"/weeklyScheduleGeneration").toInt() == 1,
            m_settings->value(key + u"/dailyScheduleGeneration").toInt() == 1};
}

void MapDownloads::writeLiveSchedule(const QString &key, const LiveUpdateSchedule::Check &schedule)
{
    m_settings->setValue(key + u"/next", schedule.next);
    m_settings->setValue(key + u"/retry", schedule.retry);
    m_settings->setValue(key + u"/retries", schedule.retries);
    if (schedule.fixedWeekly)
        m_settings->setValue(key + u"/weeklyScheduleGeneration", 1);
    else
        m_settings->remove(key + u"/weeklyScheduleGeneration");
    if (schedule.fixedDaily)
        m_settings->setValue(key + u"/dailyScheduleGeneration", 1);
    else
        m_settings->remove(key + u"/dailyScheduleGeneration");
    syncLiveSchedule();
    emit liveUpdateScheduleChanged();
}

void MapDownloads::syncLiveSchedule()
{
    if (!m_settings)
        return;
    // QSettings::status() is sticky. A fresh instance shares the pending
    // file-backed keys while giving this sync attempt an independent status.
    QSettings attempt(m_settings->fileName(), m_settings->format());
    attempt.setFallbacksEnabled(m_settings->fallbacksEnabled());
    attempt.setAtomicSyncRequired(m_settings->isAtomicSyncRequired());
    attempt.sync();
    const bool pending = attempt.status() != QSettings::NoError;
    if (pending == m_liveSchedulePending)
        return;
    m_liveSchedulePending = pending;
    if (!m_liveScheduleNotifyQueued) {
        m_liveScheduleNotifyQueued = true;
        QMetaObject::invokeMethod(this, [this] {
            m_liveScheduleNotifyQueued = false;
            emit stateChanged();
        }, Qt::QueuedConnection);
    }
}

void MapDownloads::checkDueLiveUpdates()
{
    if (!m_liveOneShot)
        m_liveTimer.start(60000);
    if (m_liveSchedulePending)
        syncLiveSchedule();
    if (!m_activity.isEmpty() || m_pendingMeteredDownload || downloadConfirmationPending())
        return;
    const auto now = QDateTime::currentDateTime();
    const auto files = automaticLiveUpdates() ? localFiles(QDir(m_directory)) : QStringList();
    for (const auto &file : files) {
        const auto key = liveSettingsKey(file);
        const auto preferences = livePreferences(key);
        if (preferences.frequency == LiveUpdateSchedule::Off)
            continue;
        const auto due = LiveUpdateSchedule::nextAttempt(readLiveSchedule(key));
        if (due.isValid() && due > now)
            continue;
        if (preferences.wifiOnly && !(m_wifiConnected ? m_wifiConnected() : NetworkConnection::connectedByWifi())) {
            writeLiveSchedule(key, LiveUpdateSchedule::afterAttempt(now, preferences, readLiveSchedule(key), false));
            continue;
        }
        m_liveScheduled = true;
        updateLive(file);
        return;
    }
    if (m_liveOneShot) {
        m_liveOneShot = false;
        if (m_settings)
            m_settings->sync();
        emit dueLiveUpdatesFinished();
    }
}

qint64 MapDownloads::liveDataTimestamp(const QString &baseMap, const QString &region) const
{
    auto timestamp = MapCatalog::installedTimestamp(QDir(m_directory).filePath(baseMap));
    if (timestamp <= 0)
        return timestamp;
    for (auto it = m_liveMaps.cbegin(); it != m_liveMaps.cend(); ++it) {
        const auto patch = MapCatalog::livePatchRegion(QFileInfo(it.key().toLocalFile()).fileName());
        if (patch.compare(region, Qt::CaseInsensitive) == 0)
            timestamp = std::max(timestamp, it.value());
    }
    return timestamp;
}

void MapDownloads::updateLive(const QString &baseMap)
{
    if (!m_activity.isEmpty() || downloadConfirmationPending())
        return;
    const auto region = MapCatalog::liveRegion(baseMap);
    if (region.isEmpty())
        return;
    if (!m_liveScheduled && deferMeteredDownload([this, baseMap] { updateLive(baseMap); }))
        return;
    m_cancelled = false;
    m_liveCheck = liveSettingsKey(baseMap);
    const auto since = liveDataTimestamp(baseMap, region);
    if (since <= 0) {
        finish(tr("Install the base map before checking for live updates."));
        return;
    }
    fetchIndex(MapCatalog::liveIndexUrl(m_liveIndex, region, since), tr("Checking for live updates…"), region, since);
}

void MapDownloads::fetchIndex(const QUrl &url, const QString &activity, const QString &region, qint64 since)
{
    if (!m_activity.isEmpty() || downloadConfirmationPending())
        return;
    m_error.clear();
    m_downloadError.clear();
    m_indexBytes.clear();
    m_cancelled = false;
    m_activity = activity;
    m_reply = m_network.get(QNetworkRequest(url));
    const auto consume = [this] {
        m_indexBytes += m_reply->readAll();
        if (m_indexBytes.size() > 8 * 1024 * 1024) {
            m_downloadError = tr("The map catalog is too large.");
            m_reply->abort();
        }
    };
    connect(m_reply, &QNetworkReply::readyRead, this, consume);
    connect(m_reply, &QNetworkReply::finished, this, [this, region, since] {
        if (m_cancelled) {
            finish();
            return;
        }
        const bool live = !region.isEmpty();
        const auto failIndex = [this, live](const QString &error) {
            if (!live) {
                m_catalogFromNetwork = false;
                setDrawerUpdateCount(0);
            }
            finish(error);
        };
        if (m_reply->error() != QNetworkReply::NoError) {
            failIndex(m_downloadError.isEmpty() ? m_reply->errorString() : m_downloadError);
            return;
        }
        m_indexBytes += m_reply->readAll();
        if (m_indexBytes.size() > 8 * 1024 * 1024) {
            failIndex(tr("The map catalog is too large."));
            return;
        }
        auto index = live ? MapCatalog::readLiveIndex(m_indexBytes, region, since) : MapCatalog::readIndex(m_indexBytes);
        m_indexBytes.clear();
        if (!index.error.isEmpty()) {
            failIndex(index.error);
            return;
        }
        if (!live) {
            const auto scheme = m_reply->url().scheme();
            m_catalogFromNetwork = scheme == QLatin1String("http") || scheme == QLatin1String("https");
            m_officialEntries = std::move(index.entries);
            m_catalogLoaded = true;
            rebuildCatalog();
            checkInstalledMaps();
            restoreSavedBrowsePath();
        } else if (!index.entries.isEmpty()) {
            // Android limits the aggregate expanded live series to 40% of
            // available space. Keep the per-file staging check as well.
            qint64 total = 0;
            const auto max = std::numeric_limits<qint64>::max();
            for (const auto &entry : std::as_const(index.entries)) {
                const auto size = std::max<qint64>(0, entry.installedSize);
                total = size > max - total ? max : total + size;
            }
            const auto available = m_availableSpace ? m_availableSpace(m_directory)
                                                     : QStorageInfo(m_directory).bytesAvailable();
            if (available > 0 && total > (available / 5 * 2 + available % 5 * 2 / 5)) {
                finish(tr("Not enough space for live updates."));
                return;
            }
            m_reply->deleteLater();
            m_reply = nullptr;
            m_updateQueue = std::move(index.entries);
            startDownload(m_updateQueue.takeFirst());
            return;
        }
        finish();
    });
    emit stateChanged();
}

void MapDownloads::download(const QString &archiveName)
{
    if (!m_activity.isEmpty() || downloadConfirmationPending() || m_pendingMeteredDownload)
        return;
    const auto entry = std::find_if(m_entries.cbegin(), m_entries.cend(), [&archiveName](const auto &candidate) {
        return candidate.catalogId() == archiveName;
    });
    if (entry == m_entries.cend() || entry->deprecated) {
        if (m_duplicateApprovedId == archiveName)
            m_duplicateApprovedId.clear();
        return;
    }
    if (std::any_of(std::next(entry), m_entries.cend(), [&archiveName](const auto &candidate) {
            return candidate.catalogId() == archiveName;
        })) {
        if (m_duplicateApprovedId == archiveName)
            m_duplicateApprovedId.clear();
        m_error = tr("This download matches multiple catalog items. Refresh the catalog and select it again.");
        emit stateChanged();
        return;
    }
    if (m_duplicateApprovedId != archiveName && hasDuplicateMap(*entry)) {
        m_duplicatePendingId = archiveName;
        m_duplicatePendingRevision = m_catalogRevision;
        emit duplicateMapConfirmationRequested();
        return;
    }
    const auto selectedEntry = *entry;
    const auto revision = m_catalogRevision;
    if (deferMeteredDownload([this, archiveName] { download(archiveName); }, revision))
        return;
    const auto compressed = std::max<qint64>(0, selectedEntry.downloadSize);
    const auto expanded = std::max<qint64>(0, selectedEntry.installedSize);
    const auto max = std::numeric_limits<qint64>::max();
    const auto required = compressed > max - expanded ? max : compressed + expanded;
    const auto directory = QFileInfo(localPath(selectedEntry)).absolutePath();
    const auto spacePath = existingStoragePath(directory);
    const auto available = m_availableSpace ? m_availableSpace(spacePath) : QStorageInfo(spacePath).bytesAvailable();
    if (rejectChangedManualCatalog(revision))
        return;
    constexpr qint64 reserve = 10 * 1024 * 1024;
    if (available >= required && available - required < reserve && (compressed || expanded)
        && m_approvedLowSpaceDownload != archiveName) {
        m_pendingLowSpaceDownload = archiveName;
        m_pendingLowSpaceRevision = revision;
        emit lowSpaceDownloadConfirmationRequested();
        return;
    }
    if (m_settings) {
        auto ids = recoverableDownloads();
        if (!ids.contains(archiveName))
            ids.append(archiveName);
        saveRecoverableDownloads(ids);
        if (m_settings->status() != QSettings::NoError) {
            m_duplicateApprovedId.clear();
            m_error = tr("Could not save download recovery state.");
            emit stateChanged();
            return;
        }
        m_recoverableActive = true;
        m_activeRecoveryId = archiveName;
    }
    const bool keepBoth = std::exchange(m_duplicateApprovedId, {}) == archiveName;
    startDownload(selectedEntry, keepBoth, revision);
}

void MapDownloads::updateAll()
{
    if (!m_activity.isEmpty() || downloadConfirmationPending() || m_pendingMeteredDownload)
        return;
    const auto revision = m_catalogRevision;
    const auto updates = m_updates;
    QList<MapCatalog::Entry> queue;
    for (const auto &entry : m_entries) {
        if (m_updates.contains(entry.fileName))
            queue.append(entry);
    }
    if (queue.isEmpty())
        return;
    if (deferMeteredDownload([this, revision, updates] {
            if (rejectChangedBatch(revision, updates)) {
                m_meteredDownloadConfirmed = false;
                return;
            }
            updateAll();
        }))
        return;
    if (rejectChangedBatch(revision, updates))
        return;

    // Files are installed serially. Account for the previous replacements
    // still occupying disk while the next archive and extraction are staged.
    // Unknown sizes cannot safely be credited as space freed.
    long double growth = 0;
    long double peak = 0;
    for (const auto &entry : std::as_const(queue)) {
        const auto compressed = std::max<qint64>(0, entry.downloadSize);
        const auto expanded = std::max<qint64>(0, entry.installedSize);
        peak = std::max(peak, growth + static_cast<long double>(compressed) + expanded);
        if (entry.installedSize > 0) {
            const auto existing = std::max<qint64>(0, QFileInfo(localPath(entry)).size());
            growth = std::max<long double>(0, growth + static_cast<long double>(expanded) - existing);
        }
    }
    const auto available = m_availableSpace ? m_availableSpace(m_directory)
                                             : QStorageInfo(m_directory).bytesAvailable();
    if (rejectChangedBatch(revision, updates))
        return;
    if (available >= 0 && peak > available) {
        m_error = tr("Not enough space for all updates.");
        emit stateChanged();
        return;
    }
    constexpr qint64 reserve = 10 * 1024 * 1024;
    if (available >= 0 && peak > 0 && static_cast<long double>(available) - peak < reserve
        && !m_approvedLowSpaceBatch) {
        m_pendingLowSpaceBatch = true;
        m_pendingBatchCatalogRevision = revision;
        m_pendingBatchUpdates = updates;
        emit lowSpaceDownloadConfirmationRequested();
        return;
    }
    m_updateQueue = std::move(queue);
    startDownload(m_updateQueue.takeFirst(), false, revision);
}

void MapDownloads::startDownload(const MapCatalog::Entry &entry, bool keepBoth, quint64 catalogRevision)
{
    m_cancelled = false;
    // Queued updates and a delayed start may see a counterpart that was not
    // present when the download was requested. Stop rather than install
    // without the explicit keep-both confirmation.
    if (!keepBoth && hasDuplicateMap(entry)) {
        m_installing = entry;
        m_updateQueue.clear();
        finishDownload(tr("A counterpart map is installed. Download this map individually to confirm keeping both."));
        return;
    }
    if (entry.type == MapCatalog::Type::Gpx
        && QFileInfo::exists(QDir(m_directory).filePath(QStringLiteral("../markers.json.gpx-journal")))) {
        m_installing = entry;
        finishDownload(tr("A linked track operation needs recovery before downloading."));
        return;
    }
    if (entry.type == MapCatalog::Type::Gpx && QFileInfo::exists(localPath(entry))) {
        m_installing = entry;
        finishDownload(tr("A track already has this name. Move or rename it before downloading."));
        return;
    }
    // The connection can change while the live index or a preceding patch is
    // downloading. Manual checks deliberately bypass the Wi-Fi preference.
    if (entry.incremental && m_liveScheduled && m_settings
        && livePreferences(m_liveCheck).wifiOnly
        && !(m_wifiConnected ? m_wifiConnected() : NetworkConnection::connectedByWifi())) {
        m_installing = entry;
        finishDownload(tr("Live updates require a Wi-Fi connection."));
        return;
    }
    auto directory = QFileInfo(localPath(entry)).absolutePath();
    // Tracks with a subfolder stage in the tracks root; the installer creates and opens the subfolder
    // by directory handle so no file is created through a swappable path.
    if (entry.type == MapCatalog::Type::Gpx && !entry.subfolder.isEmpty())
        directory.chop(entry.subfolder.size() + 1);
    const bool linkedSubfolder = false;
    if (linkedSubfolder || ((entry.incremental || entry.type == MapCatalog::Type::Gpx) && QFileInfo(directory).isSymLink()) || !QDir().mkpath(directory)) {
        m_installing = entry;
        finishDownload(tr("Could not create the offline maps directory."));
        return;
    }
    // The existing map remains in place until the staged extraction is renamed over it.
    // Unknown catalog sizes contribute no estimate, rather than blocking downloads.
    const auto compressed = std::max<qint64>(0, entry.downloadSize);
    const auto expanded = std::max<qint64>(0, entry.installedSize);
    const auto max = std::numeric_limits<qint64>::max();
    const auto required = compressed > max - expanded ? max : compressed + expanded;
    const auto available = m_availableSpace ? m_availableSpace(directory) : QStorageInfo(directory).bytesAvailable();
    if (catalogRevision && catalogRevision != m_catalogRevision) {
        m_updateQueue.clear();
        m_installing = entry;
        finishDownload(tr("The catalog changed. Select the map again."));
        return;
    }
    if (available >= 0 && required > available) {
        m_installing = entry;
        const auto existing = std::max<qint64>(0, QFileInfo(localPath(entry)).size());
        const double mb = 1024.0 * 1024.0;
        finishDownload(tr("Not enough space!\n%1 MB is needed temporarily, %2 MB permanently.\n"
                          "(Only %3 MB available.)")
                           .arg(required / mb, 0, 'f', 2)
                           .arg((expanded - existing) / mb, 0, 'f', 2)
                           .arg(available / mb, 0, 'f', 2));
        return;
    }
    m_archive = std::make_unique<QTemporaryFile>(QDir(directory).filePath(QStringLiteral(".map-XXXXXX")));
    if (!m_archive->open()) {
        m_installing = entry;
        finishDownload(m_archive->errorString());
        return;
    }
    m_installing = entry;
    m_downloadError.clear();
    m_error.clear();
    m_progress = -1;
    m_activity = tr("Downloading %1…").arg(entry.title);
    m_reply = m_network.get(QNetworkRequest(MapCatalog::downloadUrl(m_endpoint, entry)));
    connect(m_reply, &QNetworkReply::readyRead, this, &MapDownloads::consumeDownload);
    connect(m_reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        if (!m_reply)
            return;
        m_progress = total > 0 ? qreal(received) / total : -1;
        emit stateChanged();
    });
    connect(m_reply, &QNetworkReply::finished, this, [this, directory] {
        if (!m_cancelled && m_downloadError.isEmpty() && m_reply->error() == QNetworkReply::NoError)
            consumeDownload();
        if (m_cancelled || m_reply->error() != QNetworkReply::NoError || !m_downloadError.isEmpty()) {
            finishDownload(m_cancelled ? QString() :
                (m_downloadError.isEmpty() ? m_reply->errorString() : m_downloadError));
            return;
        }
        if (m_installing.incremental && m_archive->size() != m_installing.downloadSize) {
            finishDownload(tr("The live update download is incomplete."));
            return;
        }
        if (!m_archive->flush()) {
            finishDownload(m_archive->errorString());
            return;
        }
        m_reply->deleteLater();
        m_reply = nullptr;
        m_archive->close();
        m_progress = -1;
        m_activity = tr("Installing %1…").arg(m_installing.title);
        m_installControl = std::make_shared<MapCatalog::InstallControl>();
        m_installControl->protectTrack = m_installing.type == MapCatalog::Type::Gpx;
        if (m_installing.type == MapCatalog::Type::Weather && m_beginWeatherReplacement && m_finishWeatherReplacement) {
            m_installControl->validateStaged = m_beginWeatherReplacement(QUrl::fromLocalFile(localPath(m_installing)));
            m_weatherReplacementPending = bool(m_installControl->validateStaged);
        }
        m_installer.setFuture(QtConcurrent::run(MapCatalog::installArchive,
            m_archive->fileName(), m_installing, directory, m_installControl));
        emit stateChanged();
    });
    emit stateChanged();
}

void MapDownloads::consumeDownload()
{
    if (m_cancelled || !m_downloadError.isEmpty())
        return;
    const auto bytes = m_reply->readAll();
    if (m_installing.downloadSize > 0 && bytes.size() > m_installing.downloadSize - m_archive->size())
        m_downloadError = tr("The download is larger than advertised.");
    else if (m_archive->write(bytes) != bytes.size())
        m_downloadError = m_archive->errorString();
    if (!m_downloadError.isEmpty() && !m_reply->isFinished())
        m_reply->abort();
}

void MapDownloads::cancel()
{
    if (m_reply) {
        m_cancelled = true;
        m_updateQueue.clear();
        m_reply->abort();
    } else if (m_installControl && m_installControl->cancel()) {
        m_cancelled = true;
        m_updateQueue.clear();
        emit stateChanged();
    }
}

void MapDownloads::finishDownload(QString error)
{
    m_installControl.reset();
    if (!error.isEmpty()) {
        m_updateErrors.append(tr("%1: %2").arg(m_installing.title, error));
        if (m_installing.incremental)
            m_updateQueue.clear();
    }
    if (m_reply) {
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    m_archive.reset();
    if (!m_updateQueue.isEmpty()) {
        startDownload(m_updateQueue.takeFirst());
        return;
    }
    finish({}, true);
}

void MapDownloads::finish(QString error, bool transfer)
{
    if (m_reply) {
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    m_archive.reset();
    if (!error.isEmpty())
        m_updateErrors.append(std::move(error));
    m_error = m_updateErrors.join(QLatin1Char('\n'));
    m_updateErrors.clear();
    if (m_liveOneShot && m_liveScheduled && (!m_error.isEmpty() || m_cancelled)) {
        m_liveOneShotFailed = true;
        qWarning().noquote() << tr("Scheduled live update failed: %1").arg(m_error);
    }
    if (m_recoverableActive) {
        m_recoverableActive = false;
        if (m_settings && (m_cancelled || m_error.isEmpty())) {
            auto ids = recoverableDownloads();
            ids.removeAll(m_activeRecoveryId);
            saveRecoverableDownloads(ids);
        }
        m_activeRecoveryId.clear();
    }
    m_activity.clear();
    m_progress = -1;
    const auto check = std::exchange(m_liveCheck, {});
    m_liveScheduled = false;
    if (m_settings && !check.isEmpty()) {
        const auto preferences = livePreferences(check);
        const auto now = QDateTime::currentDateTime();
        const auto successful = m_error.isEmpty() && !m_cancelled;
        if (successful)
            m_settings->setValue(check + u"/lastSuccessful", now);
        const auto next = LiveUpdateSchedule::afterAttempt(now, preferences, readLiveSchedule(check), successful);
        writeLiveSchedule(check, next);
    }
    if (transfer && !m_cancelled && !m_liveOneShot)
        emit transferFinished(m_error);
    emit stateChanged();
    if (m_liveOneShot)
        m_liveTimer.start(0);
}
