#include <OsmAndCore/QtExtensions.h>

#include "PluginPackages.h"
#include "PluginFeedNumber.h"
#include "search/MapSearch.h"

#include "settings/ApplicationProfiles.h"
#include "offline-maps/MapDownloads.h"
#include "map/MapView.h"
#include "map/OnlineRasterSources.h"
#include "map/LocalRasterSource.h"
#include "backup/OsfArchive.h"
#include "routing/RouteProvider.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QTemporaryFile>
#include <QUuid>

#include <optional>
#include <memory>
#include <vector>

namespace {
constexpr qint64 maxPackageBytes = 1024 * 1024 * 1024;
constexpr qsizetype maxPlugins = 64;
constexpr qsizetype maxPluginStyleBytes = 24 * 1024 * 1024;
constexpr qsizetype maxFeedBytes = 2 * 1024 * 1024;
constexpr qsizetype maxFeedItems = 4096;
const auto enabledStylesKey = QStringLiteral("plugins/customRendering");

QString localized(const QJsonValue &value)
{
    const auto names = value.toObject();
    const auto language = QLocale().name().section(u'_', 0, 0);
    const auto translation = names.value(language).toString();
    return translation.isEmpty() ? names.value(QString()).toString() : translation;
}

qint64 androidLong(const QJsonValue &value)
{
    return pluginFeedLong(value);
}

bool androidBoolean(const QJsonValue &value)
{
    return value.isBool() ? value.toBool()
        : value.isString() && value.toString().compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
}

bool copyFile(QFile &source, QIODevice &destination)
{
    const auto expected = source.size();
    if (expected <= 0 || expected > maxPackageBytes)
        return false;
    char buffer[64 * 1024];
    qint64 total = 0;
    qint64 size;
    while ((size = source.read(buffer, sizeof(buffer))) != 0) {
        if (size < 0 || size > expected - total || destination.write(buffer, size) != size)
            return false;
        total += size;
    }
    return total == expected;
}

QString quickActionType(const QJsonObject &item)
{
    struct ActionType {
        QLatin1StringView android;
        int legacy;
        QLatin1StringView local;
    };
    using namespace Qt::Literals::StringLiterals;
    static constexpr ActionType types[] = {
        {"favorites.showhide"_L1, 4, "favorites.showhide"_L1},
        {"gpx.showhide"_L1, 28, "gpx.showhide"_L1},
        {"nav.startstop"_L1, 25, "navigationStartStop"_L1},
        {"nav.resumepause"_L1, 26, "navigationPauseResume"_L1},
        {"nav.voice"_L1, 11, "nav.voice"_L1},
        {"nav.directions"_L1, 19, "nav.directions"_L1},
        {"nav.destination.add"_L1, 20, "nav.destination.add"_L1},
        {"nav.destination.replace"_L1, 21, "nav.destination.replace"_L1},
        {"nav.intermediate.add"_L1, 22, "nav.intermediate.add"_L1},
        {"nav.autozoom"_L1, 23, "nav.autozoom"_L1},
        {"nav.destination.remove"_L1, 34, "nav.destination.remove"_L1},
        {"location.simulation"_L1, 45, "location.simulation"_L1},
        {"map.zoom.in"_L1, 50, "zoomIn"_L1},
        {"map.zoom.out"_L1, 51, "zoomOut"_L1},
        {"map.move.my_location"_L1, 52, "myLocation"_L1},
        {"change.map.orientation"_L1, 68, "orientation"_L1},
        {"search.view.showhide"_L1, 70, "search"_L1},
    };
    const auto type = item.value(QStringLiteral("actionType"));
    const auto legacy = item.value(QStringLiteral("type")).toInt(-1);
    for (const auto &candidate : types) {
        if (type.isUndefined() ? legacy == candidate.legacy : type.toString() == candidate.android)
            return QString(candidate.local);
    }
    return {};
}

bool isWebUrl(const QUrl &url)
{
    return url.isValid() && !url.host().isEmpty() && url.userInfo().isEmpty()
        && (url.scheme() == QStringLiteral("http") || url.scheme() == QStringLiteral("https"));
}

QUrl downloadFeedUrl(const QJsonObject &feed)
{
    const QUrl url(feed.value(QStringLiteral("url")).toString(), QUrl::StrictMode);
    if (!isWebUrl(url) || feed.value(QStringLiteral("format")).toString().compare(u"json", Qt::CaseInsensitive) != 0
        || feed.value(QStringLiteral("items-path")).toString().isEmpty()
        || feed.value(QStringLiteral("mapping")).toObject().isEmpty())
        return {};
    return url;
}

bool validFeedMapping(const QJsonValue &mapping, int depth = 0)
{
    if (depth > 8)
        return false;
    if (mapping.isObject()) {
        const auto fields = mapping.toObject();
        return std::all_of(fields.begin(), fields.end(),
                           [depth](const auto &field) { return validFeedMapping(field, depth + 1); });
    }
    if (mapping.isArray()) {
        const auto values = mapping.toArray();
        return std::all_of(values.begin(), values.end(),
                           [depth](const auto &value) { return validFeedMapping(value, depth + 1); });
    }
    return true;
}

QJsonValue mapFeedValue(const QJsonValue &mapping, const QJsonObject &item)
{
    if (mapping.isString()) {
        const auto key = mapping.toString();
        return item.value(key.mid(key.indexOf(u'@') + 1));
    }
    if (mapping.isObject()) {
        const auto fields = mapping.toObject();
        QJsonObject result;
        for (auto it = fields.begin(); it != fields.end(); ++it)
            result.insert(it.key(), mapFeedValue(it.value(), item));
        return result;
    }
    if (mapping.isArray()) {
        QJsonArray result;
        for (const auto &value : mapping.toArray())
            result.append(mapFeedValue(value, item));
        return result;
    }
    return mapping;
}

std::optional<MapDownloads::PluginCatalog> readDownloadRegions(const QString &owner, const QString &sourceName,
                                                              const QJsonArray &regions)
{
    const auto prefix = QStringLiteral("plugin:") + owner + u'/';
    const QRegularExpression regionPath(QStringLiteral(R"(\A[A-Za-z0-9_.-]+(?:/[A-Za-z0-9_.-]+)*\z)"));
    const QRegularExpression archiveName(QStringLiteral(R"(\A[A-Za-z0-9_][A-Za-z0-9_.-]{0,180}(?:_0\.voice\.zip|\.obf\.zip|\.sqlitedb|\.gpx|\.tif|\.stardb\.gz|\.tifsqlite\.zip|\.otf\.zip)\z)"));
    const QHash<QString, MapCatalog::Type> types{
        {QStringLiteral("map"), MapCatalog::Type::Standard},
        {QStringLiteral("deleted_map"), MapCatalog::Type::Standard},
        {QStringLiteral("road_map"), MapCatalog::Type::Roads},
        {QStringLiteral("srtm_map"), MapCatalog::Type::Contours},
        {QStringLiteral("wikimap"), MapCatalog::Type::Wikipedia},
        {QStringLiteral("depth"), MapCatalog::Type::Depth},
        {QStringLiteral("depthmap"), MapCatalog::Type::Depth},
        {QStringLiteral("travel"), MapCatalog::Type::Travel},
        {QStringLiteral("hillshade"), MapCatalog::Type::Hillshade},
        {QStringLiteral("slope"), MapCatalog::Type::Slope},
        {QStringLiteral("sqlite"), MapCatalog::Type::Sqlite},
        {QStringLiteral("gpx"), MapCatalog::Type::Gpx},
        {QStringLiteral("geotiff"), MapCatalog::Type::GeoTiff},
        {QStringLiteral("starmap"), MapCatalog::Type::StarMap},
        {QStringLiteral("weather"), MapCatalog::Type::Weather},
        {QStringLiteral("fonts"), MapCatalog::Type::Font},
        {QStringLiteral("voice"), MapCatalog::Type::Voice},
    };
    MapDownloads::PluginCatalog result;
    QSet<QString> regionIds;
    QSet<QString> filenames;
    for (const auto &value : regions) {
        const auto region = value.toObject();
        const auto path = region.value(QStringLiteral("path")).toString();
        const auto parts = path.split(u'/');
        if (path.size() > 256 || !regionPath.match(path).hasMatch()
            || parts.contains(QStringLiteral(".")) || parts.contains(QStringLiteral("..")))
            return std::nullopt;
        const auto id = prefix + path;
        if (regionIds.contains(id))
            return std::nullopt;
        regionIds.insert(id);
        const auto parent = path.lastIndexOf(u'/');
        const auto title = localized(region.value(QStringLiteral("name")));
        result.regions.append({id, parent >= 0 ? prefix + path.left(parent) : QString(),
                               title.isEmpty() ? parts.constLast() : title, {}, {},
                               localized(region.value(QStringLiteral("description")).toObject()
                                             .value(QStringLiteral("text")))});
        const auto subfolder = region.value(QStringLiteral("subfolder")).toString();
        const auto subfolderParts = subfolder.split(u'/');
        const bool validSubfolder = subfolder.isEmpty()
            || (subfolder.size() <= 128 && regionPath.match(subfolder).hasMatch()
                && !subfolderParts.contains(QStringLiteral(".")) && !subfolderParts.contains(QStringLiteral("..")));
        for (const auto &key : {QStringLiteral("items"), QStringLiteral("dynamic-items")}) {
            for (const auto &entryValue : region.value(key).toArray()) {
                const auto item = entryValue.toObject();
                if (androidBoolean(item.value(QStringLiteral("isHidden"))))
                    continue;
                const auto typeName = item.value(QStringLiteral("type")).toString(
                    region.value(QStringLiteral("type")).toString());
                const auto type = types.constFind(typeName);
                if (type == types.cend())
                    continue;
                const auto name = item.value(QStringLiteral("filename")).toString();
                const QUrl url(item.value(QStringLiteral("downloadurl")).toString(), QUrl::StrictMode);
                // Only tracks honor the subfolder; other types keep their flat install names.
                if (*type == MapCatalog::Type::Gpx && !validSubfolder)
                    continue;
                const bool raster = *type == MapCatalog::Type::Hillshade || *type == MapCatalog::Type::Slope
                    || *type == MapCatalog::Type::Sqlite;
                const bool direct = raster || *type == MapCatalog::Type::Gpx || *type == MapCatalog::Type::GeoTiff;
                const bool voice = *type == MapCatalog::Type::Voice;
                const auto member = direct || voice ? name : name.chopped(*type == MapCatalog::Type::StarMap ? 3 : 4);
                const bool validSuffix = raster ? name.endsWith(QStringLiteral(".sqlitedb"))
                    : *type == MapCatalog::Type::Gpx ? name.endsWith(QStringLiteral(".gpx"))
                    : *type == MapCatalog::Type::GeoTiff ? name.endsWith(QStringLiteral(".tif"))
                    : *type == MapCatalog::Type::StarMap ? name.endsWith(QStringLiteral(".stardb.gz"))
                    : *type == MapCatalog::Type::Weather ? name.endsWith(QStringLiteral(".tifsqlite.zip"))
                    : *type == MapCatalog::Type::Font ? name.endsWith(QStringLiteral(".otf.zip"))
                    : voice ? name.endsWith(QStringLiteral("_0.voice.zip"))
                    : name.endsWith(QStringLiteral(".obf.zip"));
                if (!archiveName.match(name).hasMatch()
                    || !validSuffix
                    || (direct ? MapCatalog::fileType(member) != (raster ? MapCatalog::Type::Sqlite : *type)
                               : MapCatalog::fileType(member) != *type)
                    || !isWebUrl(url))
                    return std::nullopt;
                const auto digest = QCryptographicHash::hash((id + u'/' + name).toUtf8(),
                                                             QCryptographicHash::Sha256).toHex().left(24);
                MapCatalog::Entry entry;
                entry.archiveName = name;
                entry.fileName = voice ? name : QStringLiteral("plugin-%1-%2").arg(QString::fromLatin1(digest), member);
                if (filenames.contains(entry.fileName))
                    return std::nullopt;
                filenames.insert(entry.fileName);
                entry.title = localized(item.value(QStringLiteral("name")));
                if (entry.title.isEmpty())
                    entry.title = MapCatalog::fileTitle(member);
                entry.downloadSize = androidLong(item.value(QStringLiteral("containerSize")));
                entry.installedSize = androidLong(item.value(QStringLiteral("contentSize")));
                const auto seconds = androidLong(item.value(QStringLiteral("timestamp")));
                if (entry.downloadSize < 0 || entry.installedSize < 0 || seconds < 0 || seconds > 253402300799)
                    return std::nullopt;
                entry.timestamp = seconds * 1000;
                entry.type = *type;
                entry.deprecated = typeName == QLatin1String("deleted_map");
                const auto description = item.value(QStringLiteral("description")).toObject();
                entry.description = localized(description.value(QStringLiteral("text")));
                const auto buttons = description.value(QStringLiteral("button")).toArray();
                for (const auto &value : buttons) {
                    const auto button = value.toObject();
                    const auto label = localized(button).trimmed();
                    if (label.isEmpty())
                        continue;
                    if (button.contains(QStringLiteral("url"))) {
                        const QUrl destination(button.value(QStringLiteral("url")).toString(), QUrl::StrictMode);
                        if (isWebUrl(destination))
                            entry.descriptionLinks.append(QVariantMap{
                                {QStringLiteral("label"), label},
                                {QStringLiteral("url"), destination.toString(QUrl::FullyEncoded)}});
                        continue;
                    }
                    const auto action = button.value(QStringLiteral("action")).toString();
                    if (entry.downloadActionLabel.isEmpty()
                        && action.compare(QLatin1String("download"), Qt::CaseInsensitive) == 0)
                        entry.downloadActionLabel = label;
                }
                entry.firstSubName = localized(item.value(QStringLiteral("firstsubname")));
                entry.secondSubName = localized(item.value(QStringLiteral("secondsubname")));
                entry.regionId = id;
                if (*type == MapCatalog::Type::Gpx)
                    entry.subfolder = subfolder;
                entry.sourceUrl = url;
                entry.sourceName = sourceName;
                result.entries.append(std::move(entry));
            }
        }
    }
    for (const auto &region : result.regions)
        if (!region.parent.isEmpty() && !regionIds.contains(region.parent))
            return std::nullopt;
    return result;
}
}

PluginPackages::PluginPackages(const QString &directory)
    : m_directory(directory)
{
    m_network.setTransferTimeout(30000);
    for (const auto &file : m_directory.entryList({QStringLiteral("*.osf")}, QDir::Files | QDir::NoSymLinks)) {
        auto package = inspect(m_directory.filePath(file));
        if (!package.plugins.isEmpty() && !hasConflictingIds(package))
            m_packages.append(std::move(package));
    }
}

PluginPackages::~PluginPackages()
{
    for (const auto &package : m_packages) {
        for (const auto &plugin : package.plugins) {
            stopDownloadFeeds(plugin.id);
            if (plugin.enabled && !plugin.routingPaths.isEmpty())
                RouteProvider::setPluginRouters(plugin.id, {});
            for (const auto &path : plugin.activeTileFiles)
                QFile::remove(path);
        }
    }
}

PluginPackages::Package PluginPackages::inspect(const QString &path)
{
    const auto size = QFileInfo(path).size();
    if (size <= 0 || size > maxPackageBytes)
        return {};
    const auto manifest = OsfArchive::readManifest(path);
    const int version = manifest.value(QStringLiteral("version")).toInt(-1);
    if (manifest.contains(QStringLiteral("version")) && (version < 1 || version > OsfArchive::manifestVersion))
        return {};

    Package package;
    package.key = QFileInfo(path).fileName();
    const auto items = manifest.value(QStringLiteral("items")).toArray();
    if (items.isEmpty() || items.size() > OsfArchive::maxEntries)
        return {};
    static const QRegularExpression pluginId(QStringLiteral(R"(\A[A-Za-z0-9_][A-Za-z0-9_.-]{0,127}\z)"));
    QHash<QString, qsizetype> pluginIndices;
    for (const auto &value : items) {
        const auto item = value.toObject();
        if (item.value(QStringLiteral("type")).toString() != QStringLiteral("PLUGIN"))
            continue;
        const auto id = item.value(QStringLiteral("pluginId")).toString();
        if (!pluginId.match(id).hasMatch() || pluginIndices.contains(id) || package.plugins.size() >= maxPlugins)
            return {};
        pluginIndices.insert(id, package.plugins.size());
        const auto name = localized(item.value(QStringLiteral("name")));
        Plugin plugin;
        plugin.id = id;
        plugin.name = name.isEmpty() ? id : name;
        plugin.description = localized(item.value(QStringLiteral("description")));
        if (item.contains(QStringLiteral("regionsJson"))) {
            if (!item.value(QStringLiteral("regionsJson")).isArray())
                return {};
            plugin.downloadRegions = item.value(QStringLiteral("regionsJson")).toArray();
        }
        package.plugins.append(std::move(plugin));
    }
    if (package.plugins.isEmpty())
        return {};

    for (const auto &value : items) {
        const auto item = value.toObject();
        const auto owner = pluginIndices.constFind(item.value(QStringLiteral("pluginId")).toString());
        if (owner == pluginIndices.cend())
            continue;
        auto &plugin = package.plugins[*owner];
        const auto type = item.value(QStringLiteral("type")).toString();
        if (type == QStringLiteral("DOWNLOADS")) {
            const auto regions = item.value(QStringLiteral("items"));
            // Android writes no items member for an empty downloads item.
            if (regions.isUndefined())
                continue;
            if (!regions.isArray())
                return {};
            for (const auto &region : regions.toArray())
                plugin.downloadRegions.append(region);
            continue;
        }
        if (type == QStringLiteral("PROFILE")) {
            plugin.hasProfiles = true;
            continue;
        }
        if (type == QStringLiteral("QUICK_ACTIONS")) {
            const auto state = item.value(QStringLiteral("buttonState")).toObject();
            if (!state.isEmpty() && !state.value(QStringLiteral("enabled")).toBool())
                continue;
            const auto id = state.value(QStringLiteral("id")).toString(QStringLiteral("quick_actions"));
            if (!pluginId.match(id).hasMatch())
                return {};
            for (const auto &button : plugin.actionButtons)
                if (button.id == id)
                    return {};
            Plugin::ActionButton button;
            button.id = id;
            if (item.contains(QStringLiteral("items"))) {
                if (!item.value(QStringLiteral("items")).isArray())
                    return {};
                button.items = item.value(QStringLiteral("items")).toArray();
            } else {
                button.path = OsfArchive::entryPath(item.value(QStringLiteral("file")).toString(
                    item.value(QStringLiteral("name")).toString(id + QStringLiteral(".json"))));
                if (!button.path.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
                    return {};
            }
            plugin.actionButtons.append(std::move(button));
            continue;
        }
        if (type == QStringLiteral("MAP_SOURCES") || type == QStringLiteral("POI_UI_FILTERS")) {
            const bool raster = type == QStringLiteral("MAP_SOURCES");
            auto &inlineItems = raster ? plugin.rasterItems : plugin.poiItems;
            auto &paths = raster ? plugin.rasterPaths : plugin.poiPaths;
            if (item.contains(QStringLiteral("items"))) {
                if (!item.value(QStringLiteral("items")).isArray())
                    return {};
                for (const auto &entry : item.value(QStringLiteral("items")).toArray())
                    inlineItems.append(entry);
            } else {
                const auto defaultFile = raster ? QStringLiteral("map_sources.json") : QStringLiteral("poi_ui_filters.json");
                const auto file = item.value(QStringLiteral("file")).toString(
                    item.value(QStringLiteral("name")).toString(defaultFile));
                const auto asset = OsfArchive::entryPath(file);
                if (!asset.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
                    return {};
                paths.append(asset);
            }
            continue;
        }
        if (type != QStringLiteral("FILE"))
            continue;
        const auto subtype = item.value(QStringLiteral("subtype")).toString();
        const auto file = item.value(QStringLiteral("file")).toString(
            item.value(QStringLiteral("name")).toString());
        const auto path = OsfArchive::entryPath(file);
        if (subtype == QStringLiteral("tiles_map") && path.startsWith(QStringLiteral("tiles/"))
            && path.endsWith(QStringLiteral(".sqlitedb"), Qt::CaseInsensitive)) {
            if (path.mid(6).contains(u'/') || plugin.tileDatabasePaths.contains(path))
                return {};
            plugin.tileDatabasePaths.append(path);
            continue;
        }
        if (subtype == QStringLiteral("rendering_style")
            || (subtype.isEmpty() && path.startsWith(QStringLiteral("rendering/"))
                && file.endsWith(QStringLiteral(".render.xml"), Qt::CaseInsensitive))) {
            if (!path.endsWith(QStringLiteral(".render.xml"), Qt::CaseInsensitive))
                return {};
            plugin.renderingPaths.append(path);
        } else if (subtype == QStringLiteral("routing_config")
                   || (subtype.isEmpty() && path.startsWith(QStringLiteral("routing/")))) {
            if (!path.endsWith(QStringLiteral(".xml"), Qt::CaseInsensitive))
                return {};
            plugin.routingPaths.append(path);
        }
    }

    // Keep an original settings package. No archive entry is written to the filesystem.
    auto reader = OsfArchive::openZip(path);
    if (!reader)
        return {};
    QSet<QString> entries;
    qsizetype count = 0;
    archive_entry *header = nullptr;
    int status;
    while ((status = archive_read_next_header(reader.get(), &header)) == ARCHIVE_OK) {
        if (++count > OsfArchive::maxEntries)
            return {};
        if (archive_entry_filetype(header) == AE_IFDIR)
            continue;
        const auto name = OsfArchive::zipEntryPath(header);
        if (name.isEmpty() || !OsfArchive::regularFile(header) || entries.contains(name))
            return {};
        entries.insert(name);
    }
    return status == ARCHIVE_EOF && entries.contains(OsfArchive::manifestName) ? package : Package{};
}

bool PluginPackages::readAssets(const QString &path, const QStringList &paths, QMap<QString, QByteArray> &assets,
                                bool *found)
{
    if (found)
        *found = false;
    if (paths.isEmpty())
        return true;
    auto reader = OsfArchive::openZip(path);
    if (!reader)
        return false;
    const QSet<QString> expected(paths.cbegin(), paths.cend());
    if (expected.size() != paths.size())
        return false;
    auto remaining = expected;
    qint64 budget = maxPluginStyleBytes;
    qsizetype count = 0;
    archive_entry *header = nullptr;
    int status;
    while ((status = archive_read_next_header(reader.get(), &header)) == ARCHIVE_OK) {
        if (++count > OsfArchive::maxEntries)
            return false;
        const auto name = OsfArchive::zipEntryPath(header);
        if (!expected.contains(name))
            continue;
        if (found)
            *found = true;
        if (!remaining.remove(name) || !OsfArchive::regularFile(header))
            return false;
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        if (!OsfArchive::extract(reader.get(), buffer, qMin<qint64>(MapStyles::maxStyleBytes, budget)))
            return false;
        budget -= data.size();
        assets.insert(name, std::move(data));
    }
    return status == ARCHIVE_EOF && remaining.isEmpty();
}

QVariantList PluginPackages::packages() const
{
    QVariantList result;
    for (const auto &package : m_packages) {
        QStringList names;
        QStringList descriptions;
        QVariantList plugins;
        for (const auto &plugin : package.plugins) {
            names.append(plugin.name);
            if (!plugin.description.isEmpty())
                descriptions.append(plugin.description);
            if (plugin.hasSupportedResources()) {
                plugins.append(QVariantMap{
                    {QStringLiteral("id"), plugin.id},
                    {QStringLiteral("name"), plugin.name},
                    {QStringLiteral("enabled"), plugin.enabled},
                    {QStringLiteral("hasRasterSources"), !plugin.rasterPaths.isEmpty() || !plugin.rasterItems.isEmpty()},
                    {QStringLiteral("hasProfiles"), plugin.hasProfiles},
                    {QStringLiteral("hasRouting"), !plugin.routingPaths.isEmpty()},
                    {QStringLiteral("hasPoiFilters"), !plugin.poiPaths.isEmpty() || !plugin.poiItems.isEmpty()},
                    {QStringLiteral("hasQuickActions"), !plugin.actionButtons.isEmpty()},
                    {QStringLiteral("hasDownloads"), !plugin.downloadRegions.isEmpty()},
                    {QStringLiteral("hasStyles"), !plugin.renderingPaths.isEmpty()},
                });
            }
        }
        result.append(QVariantMap{
            {QStringLiteral("key"), package.key},
            {QStringLiteral("name"), names.join(QStringLiteral(", "))},
            {QStringLiteral("description"), descriptions.join(u'\n').trimmed()},
            {QStringLiteral("stylePlugins"), plugins},
        });
    }
    return result;
}

QVariantList PluginPackages::quickActions() const
{
    QVariantList result;
    for (const auto &package : m_packages)
        for (const auto &plugin : package.plugins)
            result.append(plugin.quickActions);
    return result;
}

bool PluginPackages::hasConflictingIds(const Package &package) const
{
    for (const auto &installed : m_packages)
        for (const auto &previous : installed.plugins)
            for (const auto &plugin : package.plugins)
                if (previous.id == plugin.id)
                    return true;
    return false;
}

void PluginPackages::restoreEnabledStyles(MapView &map, QSettings &settings, OnlineRasterSources *rasterSources,
                                         ApplicationProfiles *profiles, MapDownloads *downloads)
{
    m_map = &map;
    m_settings = &settings;
    m_rasterSources = rasterSources;
    m_profiles = profiles;
    m_downloads = downloads;
    const auto enabled = settings.value(enabledStylesKey).toStringList();
    QStringList failures;
    for (auto &package : m_packages) {
        for (auto &plugin : package.plugins) {
            if (!plugin.hasSupportedResources() || !enabled.contains(plugin.id))
                continue;
            QString error;
            if (!applyStyles(package, plugin, true, error)) {
                failures.append(tr("%1: %2").arg(plugin.name, error));
            }
        }
    }
    emit packagesChanged();
    finish(failures.join(u'\n'));
}

bool PluginPackages::applyStyles(const Package &package, Plugin &plugin, bool enabled, QString &error, bool validateOnly)
{
    if (!m_map) {
        error = tr("The map is not ready.");
        return false;
    }
    if (plugin.enabled == enabled)
        return true;
    QMap<QString, QByteArray> styles;
    QMap<QString, QByteArray> routing;
    QList<OnlineRasterSources::Source> rasterSources;
    QList<ProfileArchive::Profile> profiles;
    QMap<QString, MapSearch::CustomFilter> filters;
    QVariantList quickActions;
    MapDownloads::PluginCatalog downloads;
    QVariantList tileSources;
    std::vector<std::unique_ptr<QTemporaryFile>> tileStages;
    if (enabled) {
        if (!plugin.downloadRegions.isEmpty()) {
            auto imported = readDownloadRegions(plugin.id, plugin.name, plugin.downloadRegions);
            const auto &regions = plugin.downloadRegions;
            const bool hasFeeds = std::any_of(regions.cbegin(), regions.cend(), [](const QJsonValue &region) {
                const auto object = region.toObject();
                return !object.value(QStringLiteral("dynamic-items")).isArray()
                    && !downloadFeedUrl(object.value(QStringLiteral("items-url")).toObject()).isEmpty();
            });
            if (!m_downloads || !imported || (imported->entries.isEmpty() && !hasFeeds)) {
                error = tr("This plugin contains unsupported offline map downloads.");
                return false;
            }
            downloads = std::move(*imported);
        }
        if (plugin.hasProfiles) {
            auto imported = ProfileArchive::read(m_directory.filePath(package.key), plugin.id);
            if (!m_profiles || !imported || imported->isEmpty()) {
                error = tr("Could not read the app profiles in this plugin.");
                return false;
            }
            profiles = std::move(*imported);
        }
        QMap<QString, QByteArray> assets;
        auto paths = plugin.renderingPaths + plugin.routingPaths;
        for (const auto &button : plugin.actionButtons)
            if (!button.path.isEmpty())
                paths.append(button.path);
        if (!readAssets(m_directory.filePath(package.key), paths, assets)) {
            error = tr("Could not read all resources in this plugin.");
            return false;
        }
        // Optional lists are independent: a missing list must not hide valid
        // styles, filters or sources elsewhere in the package.
        for (const auto &path : plugin.rasterPaths + plugin.poiPaths) {
            QMap<QString, QByteArray> optionalAsset;
            bool found = false;
            if (readAssets(m_directory.filePath(package.key), {path}, optionalAsset, &found)) {
                if (validateOnly) {
                    QJsonParseError parseError;
                    const auto document = QJsonDocument::fromJson(optionalAsset.value(path), &parseError);
                    if (parseError.error != QJsonParseError::NoError || !document.isObject()
                        || !document.object().value(QStringLiteral("items")).isArray()) {
                        error = tr("This plugin contains an invalid resource list.");
                        return false;
                    }
                }
                assets.insert(path, optionalAsset.value(path));
            } else if (validateOnly && found) {
                error = tr("Could not read a resource list in this plugin.");
                return false;
            }
        }
        for (const auto &button : plugin.actionButtons) {
            auto items = button.items;
            if (!button.path.isEmpty()) {
                const auto entries = QJsonDocument::fromJson(assets.take(button.path)).object().value(QStringLiteral("items"));
                if (!entries.isArray()) {
                    error = tr("Could not read the quick actions in this plugin.");
                    return false;
                }
                items = entries.toArray();
            }
            for (qsizetype index = 0; index < items.size(); ++index) {
                const auto item = items.at(index).toObject();
                const auto type = quickActionType(item);
                const auto params = item.value(QStringLiteral("params"));
                if (type.isEmpty())
                    continue;
                if (type == QStringLiteral("orientation") && !params.isUndefined()
                    && !params.isNull() && params.toString() != QStringLiteral("{}"))
                    continue;
                const auto parameters = params.isObject() ? params.toObject()
                    : QJsonDocument::fromJson(params.toString().toUtf8()).object();
                const auto dialog = parameters.value(QStringLiteral("dialog"));
                const auto manual = parameters.value(QStringLiteral("select_location_manually"));
                const auto selectedGpx = parameters.value(QStringLiteral("use_selected_gpx_file"));
                const auto speedup = parameters.value(QStringLiteral("simulation_speedup"));
                const auto cutoff = parameters.value(QStringLiteral("simulation_cutoff"));
                quickActions.append(QVariantMap{
                    {QStringLiteral("key"), QStringLiteral("plugin:%1/%2/%3").arg(plugin.id, button.id).arg(index)},
                    {QStringLiteral("type"), type},
                    {QStringLiteral("name"), item.value(QStringLiteral("name")).toString()},
                    {QStringLiteral("confirmStop"), dialog.toBool() || dialog.toString() == QStringLiteral("true")},
                    {QStringLiteral("manualLocation"), manual.isUndefined() || manual.toBool()
                        || manual.toString() == QStringLiteral("true")},
                    {QStringLiteral("simulation"), QVariantMap{
                        {QStringLiteral("selected"), selectedGpx.toBool() || selectedGpx.toString() == QStringLiteral("true")},
                        {QStringLiteral("file"), parameters.value(QStringLiteral("gpx_file_path")).toString()},
                        {QStringLiteral("speedup"), speedup.isUndefined() ? 1.0 : speedup.toVariant().toDouble()},
                        {QStringLiteral("cutoff"), cutoff.toVariant().toInt()}}},
                });
            }
        }
        for (const auto &path : plugin.renderingPaths) {
            const auto fileName = path.section(u'/', -1);
            if (styles.contains(fileName)) {
                error = tr("This plugin contains duplicate map style names.");
                return false;
            }
            styles.insert(fileName, assets.take(path));
        }
        for (const auto &path : plugin.routingPaths) {
            const auto fileName = path.section(u'/', -1);
            if (routing.contains(fileName)) {
                error = tr("This plugin contains duplicate routing file names.");
                return false;
            }
            routing.insert(fileName, assets.take(path));
        }
        if (!RouteProvider::validatePluginRouters(routing)) {
            error = tr("This plugin contains an invalid routing configuration.");
            return false;
        }
        if (!plugin.poiPaths.isEmpty() || !plugin.poiItems.isEmpty()) {
            auto items = plugin.poiItems;
            for (const auto &path : plugin.poiPaths) {
                const auto entries = QJsonDocument::fromJson(assets.value(path)).object().value(QStringLiteral("items")).toArray();
                for (const auto &entry : entries)
                    items.append(entry);
            }
            auto imported = MapSearch::readPluginFilters(plugin.id, items);
            if (imported)
                filters = std::move(*imported);
        }
        if (!plugin.rasterPaths.isEmpty() || !plugin.rasterItems.isEmpty()) {
            auto items = plugin.rasterItems;
            for (const auto &path : plugin.rasterPaths) {
                const auto entries = QJsonDocument::fromJson(assets.take(path)).object().value(QStringLiteral("items")).toArray();
                for (const auto &entry : entries)
                    items.append(entry);
            }
            if (m_rasterSources)
                rasterSources = OnlineRasterSources::readPluginSources(plugin.id, items);
            for (const auto &path : plugin.tileDatabasePaths) {
                const auto filename = QFileInfo(path).fileName();
                const auto basename = filename.left(filename.size() - QStringLiteral(".sqlitedb").size());
                const bool associated = std::any_of(items.cbegin(), items.cend(), [&basename](const QJsonValue &value) {
                    const auto item = value.toObject();
                    return androidBoolean(item.value(QStringLiteral("sql")))
                        && item.value(QStringLiteral("name")).toString() == basename;
                });
                if (!associated)
                    continue;
                auto reader = OsfArchive::openZip(m_directory.filePath(package.key));
                if (!reader) {
                    error = tr("Could not read the plugin tile database.");
                    return false;
                }
                auto stage = std::make_unique<QTemporaryFile>(m_directory.filePath(QStringLiteral(".raster-XXXXXX.sqlitedb")));
                if (!stage->open()) {
                    error = tr("Could not stage the plugin tile database.");
                    return false;
                }
                bool found = false;
                archive_entry *header = nullptr;
                while (archive_read_next_header(reader.get(), &header) == ARCHIVE_OK) {
                    if (OsfArchive::zipEntryPath(header) != path)
                        continue;
                    found = OsfArchive::regularFile(header)
                        && OsfArchive::extract(reader.get(), *stage, maxPackageBytes);
                    break;
                }
                if (!found || !stage->flush() || !LocalRasterSource::open(stage->fileName())) {
                    error = tr("Could not read the plugin tile database.");
                    return false;
                }
                if (validateOnly) {
                    tileSources.append(QVariantMap{});
                    continue;
                }
                QUrl identity;
                identity.setScheme(QStringLiteral("plugin-raster"));
                identity.setPath(plugin.id + u'/' + basename);
                tileSources.append(QVariantMap{{QStringLiteral("title"), basename},
                    {QStringLiteral("url"), identity}, {QStringLiteral("path"), stage->fileName()}});
                tileStages.push_back(std::move(stage));
            }
        }
        if (styles.isEmpty() && routing.isEmpty() && profiles.isEmpty() && quickActions.isEmpty()
            && downloads.entries.isEmpty() && filters.isEmpty() && rasterSources.isEmpty() && tileSources.isEmpty()
            && plugin.downloadRegions.isEmpty()) {
            error = tr("This plugin contains no supported resources.");
            return false;
        }
    }
    if (validateOnly)
        return plugin.renderingPaths.isEmpty() || m_map->validatePluginMapStyles(plugin.id, styles, error);
    if (enabled && !plugin.renderingPaths.isEmpty()
        && !m_map->validatePluginMapStyles(plugin.id, styles, error))
        return false;
    if (!plugin.renderingPaths.isEmpty() && !m_map->setPluginMapStyles(plugin.id, styles, error))
        return false;
    if (!plugin.tileDatabasePaths.isEmpty()) {
        m_map->setPluginRasterSources(plugin.id, tileSources);
        for (const auto &path : plugin.activeTileFiles)
            QFile::remove(path);
        plugin.activeTileFiles.clear();
        for (auto &stage : tileStages) {
            plugin.activeTileFiles.append(stage->fileName());
            stage->setAutoRemove(false);
        }
    }
    if (enabled)
        m_map->discardMissingPluginRasterSources(plugin.id);
    if (m_rasterSources && (!plugin.rasterPaths.isEmpty() || !plugin.rasterItems.isEmpty())) {
        if (!enabled) {
            for (const auto role : {MapView::BaseRaster, MapView::OverlayRaster, MapView::UnderlayRaster}) {
                if (m_rasterSources->ownsSource(plugin.id, m_map->onlineRasterSource(role)))
                    m_map->setOnlineRasterSource(role, nullptr, {});
            }
        }
        m_rasterSources->setPluginSources(plugin.id, std::move(rasterSources));
    }
    if (!plugin.routingPaths.isEmpty())
        RouteProvider::setPluginRouters(plugin.id, routing);
    if (!plugin.poiPaths.isEmpty() || !plugin.poiItems.isEmpty())
        m_map->search()->setPluginFilters(plugin.id, std::move(filters));
    if (m_profiles && plugin.hasProfiles)
        m_profiles->setPluginProfiles(plugin.id, profiles);
    if (m_downloads && !plugin.downloadRegions.isEmpty())
        m_downloads->setPluginCatalog(plugin.id, std::move(downloads));
    plugin.quickActions = std::move(quickActions);
    plugin.enabled = enabled;
    if (enabled)
        startDownloadFeeds(plugin);
    else {
        stopDownloadFeeds(plugin.id);
        plugin.activeDownloadRegions = {};
    }
    return true;
}

void PluginPackages::startDownloadFeeds(Plugin &plugin, bool retry)
{
    if (!retry)
        plugin.activeDownloadRegions = plugin.downloadRegions;
    for (qsizetype index = 0; index < plugin.downloadRegions.size(); ++index) {
        const auto region = plugin.downloadRegions.at(index).toObject();
        const auto feed = region.value(QStringLiteral("items-url")).toObject();
        const auto url = downloadFeedUrl(feed);
        const auto feedKey = plugin.id + u'/' + QString::number(index);
        const auto pending = m_downloadFeeds.values(plugin.id);
        const bool inFlight = std::any_of(pending.cbegin(), pending.cend(), [&feedKey](QNetworkReply *reply) {
            return reply->property("pluginFeedKey").toString() == feedKey;
        });
        if (url.isEmpty() || region.value(QStringLiteral("dynamic-items")).isArray()
            || inFlight || (retry && !m_feedErrors.contains(feedKey)))
            continue;

        auto *reply = m_network.get(QNetworkRequest(url));
        reply->setProperty("pluginFeedKey", feedKey);
        reply->setReadBufferSize(maxFeedBytes + 1);
        m_downloadFeeds.insert(plugin.id, reply);
        connect(reply, &QNetworkReply::readyRead, this, [reply] {
            if (reply->bytesAvailable() > maxFeedBytes)
                reply->abort();
        });
        connect(reply, &QNetworkReply::finished, this, [this, owner = plugin.id, index, feed, reply] {
            m_downloadFeeds.remove(owner, reply);
            reply->deleteLater();
            const auto feedKey = owner + u'/' + QString::number(index);
            const auto failed = [this, &feedKey] {
                m_feedErrors.insert(feedKey, tr("Could not load a plugin download catalog. Existing entries remain available."));
                emit feedErrorChanged();
            };
            if (!m_downloads)
                return;
            if (reply->error() != QNetworkReply::NoError || reply->bytesAvailable() > maxFeedBytes) {
                failed();
                return;
            }
            const auto document = QJsonDocument::fromJson(reply->readAll());
            const auto items = document.object().value(feed.value(QStringLiteral("items-path")).toString());
            if (!items.isArray() || items.toArray().size() > maxFeedItems) {
                failed();
                return;
            }

            const auto mapping = feed.value(QStringLiteral("mapping"));
            if (!validFeedMapping(mapping)) {
                failed();
                return;
            }
            QJsonArray mapped;
            for (const auto &item : items.toArray()) {
                if (!item.isObject()) {
                    failed();
                    return;
                }
                mapped.append(mapFeedValue(mapping, item.toObject()));
            }
            for (auto &package : m_packages) {
                for (auto &active : package.plugins) {
                    if (active.id != owner || !active.enabled)
                        continue;
                    auto regions = active.activeDownloadRegions;
                    auto target = regions.at(index).toObject();
                    target.insert(QStringLiteral("dynamic-items"), mapped);
                    regions.replace(index, target);
                    if (auto catalog = readDownloadRegions(owner, active.name, regions)) {
                        active.activeDownloadRegions = std::move(regions);
                        m_downloads->setPluginCatalog(owner, std::move(*catalog));
                        if (m_feedErrors.remove(feedKey))
                            emit feedErrorChanged();
                    } else {
                        failed();
                    }
                    return;
                }
            }
        });
    }
}

void PluginPackages::retryDownloadFeeds()
{
    for (auto &package : m_packages)
        for (auto &plugin : package.plugins)
            if (plugin.enabled)
                startDownloadFeeds(plugin, true);
}

void PluginPackages::stopDownloadFeeds(const QString &owner)
{
    const auto replies = m_downloadFeeds.values(owner);
    m_downloadFeeds.remove(owner);
    for (auto *reply : replies) {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
    bool changed = false;
    for (auto it = m_feedErrors.begin(); it != m_feedErrors.end();) {
        if (it.key().startsWith(owner + u'/')) {
            it = m_feedErrors.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }
    if (changed)
        emit feedErrorChanged();
}

bool PluginPackages::setStylePluginEnabled(const QString &id, bool enabled)
{
    for (auto &package : m_packages) {
        for (auto &plugin : package.plugins) {
            if (plugin.id != id || !plugin.hasSupportedResources())
                continue;
            QString error;
            if (!applyStyles(package, plugin, enabled, error))
                return finish(error);
            if (m_settings) {
                auto saved = m_settings->value(enabledStylesKey).toStringList();
                saved.removeAll(id);
                if (enabled)
                    saved.append(id);
                m_settings->setValue(enabledStylesKey, saved);
            }
            emit packagesChanged();
            return finish();
        }
    }
    return finish(tr("This plugin does not contain supported resources."));
}

bool PluginPackages::importPackage(const QUrl &source)
{
    const auto readError = tr("Could not read the plugin package.");
    QFile input(source.toLocalFile());
    if (!source.isLocalFile() || !QFileInfo(input).isFile() || !input.open(QIODevice::ReadOnly))
        return finish(readError);
    if (!QDir().mkpath(m_directory.path()))
        return finish(tr("Could not create the plugin package directory."));

    QTemporaryFile staging(m_directory.filePath(QStringLiteral(".package.XXXXXX")));
    if (!staging.open() || !copyFile(input, staging) || !staging.flush())
        return finish(readError);
    auto package = inspect(staging.fileName());
    if (package.plugins.isEmpty())
        return finish(tr("This file is not a supported OsmAnd plugin package."));
    if (hasConflictingIds(package))
        return finish(tr("A package with one of these plugin IDs is already stored."));
    package.key = QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".osf");
    if (!staging.rename(m_directory.filePath(package.key)))
        return finish(tr("Could not store the plugin package."));
    staging.setAutoRemove(false);
    m_packages.append(std::move(package));
    emit packagesChanged();
    return finish();
}

bool PluginPackages::updatePackage(const QString &key, const QUrl &source)
{
    for (auto &installed : m_packages) {
        if (installed.key != key)
            continue;
        QSet<QString> installedIds;
        for (const auto &plugin : installed.plugins) {
            if (plugin.enabled)
                return finish(tr("Disable the package before updating it."));
            installedIds.insert(plugin.id);
        }
        QFile input(source.toLocalFile());
        if (!source.isLocalFile() || !QFileInfo(input).isFile() || !input.open(QIODevice::ReadOnly))
            return finish(tr("Could not read the plugin package."));
        QTemporaryFile staging(m_directory.filePath(QStringLiteral(".package.XXXXXX")));
        if (!staging.open() || !copyFile(input, staging) || !staging.flush())
            return finish(tr("Could not read the plugin package."));
        auto replacement = inspect(staging.fileName());
        QSet<QString> replacementIds;
        for (const auto &plugin : replacement.plugins)
            replacementIds.insert(plugin.id);
        if (replacementIds.isEmpty() || replacementIds != installedIds)
            return finish(tr("The updated package must contain the same plugin IDs."));
        for (const auto &previous : installed.plugins) {
            const auto next = std::find_if(replacement.plugins.cbegin(), replacement.plugins.cend(),
                [&previous](const Plugin &plugin) { return plugin.id == previous.id; });
            if (previous.hasSupportedResources() && !next->hasSupportedResources())
                return finish(tr("The updated plugin contains no supported resources."));
        }
        // Validate the staged archive using the same resource readers as enable,
        // without changing live models or starting feed requests. The installed
        // archive remains usable if any required replacement resource is broken.
        replacement.key = staging.fileName();
        for (auto &plugin : replacement.plugins) {
            if (!plugin.hasSupportedResources())
                continue;
            QString error;
            if (!applyStyles(replacement, plugin, true, error, true))
                return finish(error);
        }
        if (!staging.seek(0))
            return finish(tr("Could not store the plugin package."));
        QSaveFile output(m_directory.filePath(key));
        if (!output.open(QIODevice::WriteOnly) || !copyFile(staging, output) || !output.commit())
            return finish(tr("Could not store the plugin package."));
        replacement.key = key;
        installed = std::move(replacement);
        emit packagesChanged();
        return finish();
    }
    return finish(tr("Could not find the plugin package."));
}

bool PluginPackages::exportPackage(const QString &key, const QUrl &destination)
{
    for (const auto &package : m_packages) {
        if (package.key != key)
            continue;
        const auto outputPath = destination.toLocalFile();
        if (!destination.isLocalFile() || QFileInfo(outputPath).dir().canonicalPath() == m_directory.canonicalPath())
            break;
        QFile input(m_directory.filePath(package.key));
        QSaveFile output(outputPath);
        if (input.open(QIODevice::ReadOnly) && output.open(QIODevice::WriteOnly)
            && copyFile(input, output) && output.commit())
            return finish();
        break;
    }
    return finish(tr("Could not export the plugin package."));
}

bool PluginPackages::removePackage(const QString &key)
{
    for (auto it = m_packages.begin(); it != m_packages.end(); ++it) {
        if (it->key != key)
            continue;
        for (const auto &plugin : it->plugins)
            if (plugin.enabled)
                return finish(tr("Disable the package before removing it."));
        if (!QFile::remove(m_directory.filePath(it->key)))
            break;
        if (m_settings) {
            auto saved = m_settings->value(enabledStylesKey).toStringList();
            for (const auto &plugin : it->plugins)
                saved.removeAll(plugin.id);
            m_settings->setValue(enabledStylesKey, saved);
        }
        m_packages.erase(it);
        emit packagesChanged();
        return finish();
    }
    return finish(tr("Could not remove the plugin package."));
}

bool PluginPackages::finish(const QString &error)
{
    if (m_error != error) {
        m_error = error;
        emit errorChanged();
    }
    return error.isEmpty();
}
