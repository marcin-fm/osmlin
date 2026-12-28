#include <OsmAndCore/QtExtensions.h>

#include "PluginPackages.h"
#include "PluginPackageInternal.h"
#include "backup/OsfArchive.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>

namespace {
bool validPluginId(const QString &id)
{
    static const QRegularExpression pluginId(QStringLiteral(R"(\A[A-Za-z0-9_][A-Za-z0-9_.-]{0,127}\z)"));
    return pluginId.match(id).hasMatch();
}

constexpr qsizetype maxPlugins = 64;
using PluginPackageInternal::localized;
using PluginPackageInternal::maxPackageBytes;
}

QHash<QString, qsizetype> PluginPackages::readDeclarations(const QJsonArray &items, Package &package)
{
    QHash<QString, qsizetype> pluginIndices;
    for (const auto &value : items) {
        const auto item = value.toObject();
        if (item.value(QStringLiteral("type")).toString() != QStringLiteral("PLUGIN"))
            continue;
        const auto id = item.value(QStringLiteral("pluginId")).toString();
        if (!validPluginId(id) || pluginIndices.contains(id) || package.plugins.size() >= maxPlugins)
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
    return pluginIndices;
}

static bool validPackageDirectory(const QString &path)
{
    // Keep an original settings package. No archive entry is written to the filesystem.
    auto reader = OsfArchive::openZip(path);
    if (!reader)
        return false;
    QSet<QString> entries;
    qsizetype count = 0;
    archive_entry *header = nullptr;
    int status;
    while ((status = archive_read_next_header(reader.get(), &header)) == ARCHIVE_OK) {
        if (++count > OsfArchive::maxEntries)
            return false;
        if (archive_entry_filetype(header) == AE_IFDIR)
            continue;
        const auto name = OsfArchive::zipEntryPath(header);
        if (name.isEmpty() || !OsfArchive::regularFile(header) || entries.contains(name))
            return false;
        entries.insert(name);
    }
    return status == ARCHIVE_EOF && entries.contains(OsfArchive::manifestName);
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
    const auto pluginIndices = readDeclarations(items, package);
    if (pluginIndices.isEmpty())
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
            if (!validPluginId(id))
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

    return validPackageDirectory(path) ? package : Package{};
}
