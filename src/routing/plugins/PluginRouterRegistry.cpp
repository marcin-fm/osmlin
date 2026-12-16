#include <OsmAndCore/QtExtensions.h>

#include "PluginRouterRegistry.h"
#include "routing/RouteProvider.h"

#include <generalRouter.h>

#include <QMap>
#include <QMutex>
#include <QSet>
#include <QXmlStreamReader>

namespace {

using PluginRouterRegistry::PluginRouter;

QMutex pluginRoutersMutex;

QMap<QString, QMap<QString, PluginRouter>> pluginRouters;
quint64 pluginGeneration = 0;
const auto pluginRouterPrefix = QStringLiteral("plugin:");

QMap<QString, PluginRouter> readPluginRouters(const QMap<QString, QByteArray> &files)
{
    static const QSet<QString> ruleTags{
        QStringLiteral("select"), QStringLiteral("if"), QStringLiteral("ifnot"), QStringLiteral("gt"),
        QStringLiteral("ge"), QStringLiteral("lt"), QStringLiteral("le"), QStringLiteral("eq"),
        QStringLiteral("min"), QStringLiteral("max")};
    QMap<QString, PluginRouter> result;
    for (auto file = files.cbegin(); file != files.cend(); ++file) {
        QXmlStreamReader reader(file.value());
        QStringList stack;
        bool hasProfile = false;
        while (!reader.atEnd()) {
            reader.readNext();
            if (reader.isDTD())
                return {};
            if (reader.isEndElement()) {
                stack.removeLast();
                continue;
            }
            if (!reader.isStartElement())
                continue;
            if (stack.size() >= 32 || !reader.namespaceUri().isEmpty())
                return {};
            const auto tag = reader.name();
            const auto parent = stack.isEmpty() ? QString() : stack.constLast();
            if (parent.isEmpty()) {
                if (tag != u"osmand_routing_config")
                    return {};
            } else if (tag == u"routingProfile" && parent == u"osmand_routing_config") {
                const auto name = reader.attributes().value(u"name").toString();
                const auto key = file.key() + u'/' + name;
                if (name.isEmpty() || name.contains(u'/') || result.contains(key))
                    return {};
                result.insert(key, {file.key(), name, file.value()});
                hasProfile = true;
            } else if (tag == u"attribute" && (parent == u"osmand_routing_config" || parent == u"routingProfile")) {
                // Both the global configuration and a profile can have attributes.
            } else if (tag == u"parameter" && parent == u"routingProfile") {
                if (reader.attributes().value(u"id").isEmpty())
                    return {};
            } else if ((tag == u"way" || tag == u"point") && parent == u"routingProfile") {
                const auto attribute = reader.attributes().value(u"attribute").toString().toStdString();
                if (parseRouteDataObjectAttribute(attribute, RouteDataObjectAttribute::UNDEFINED)
                    == RouteDataObjectAttribute::UNDEFINED)
                    return {};
            } else if (!ruleTags.contains(tag.toString())
                       || (parent != u"way" && parent != u"point" && !ruleTags.contains(parent))) {
                return {};
            }
            stack.append(tag.toString());
        }
        if (reader.hasError() || !hasProfile)
            return {};
    }
    return result;
}

} // namespace

std::optional<PluginRouter> PluginRouterRegistry::findPluginRouter(const QString &id)
{
    if (!id.startsWith(pluginRouterPrefix))
        return {};
    const auto separator = id.indexOf(u'/', pluginRouterPrefix.size());
    if (separator < 0)
        return {};
    const auto owner = id.mid(pluginRouterPrefix.size(), separator - pluginRouterPrefix.size());
    const auto key = id.mid(separator + 1);
    const QMutexLocker lock(&pluginRoutersMutex);
    const auto group = pluginRouters.constFind(owner);
    if (group == pluginRouters.cend())
        return {};
    const auto router = group->constFind(key);
    return router == group->cend() ? std::nullopt : std::optional<PluginRouter>(*router);
}

bool RouteProvider::validatePluginRouters(const QMap<QString, QByteArray> &files)
{
    return files.isEmpty() || !readPluginRouters(files).isEmpty();
}

void RouteProvider::setPluginRouters(const QString &owner, const QMap<QString, QByteArray> &files)
{
    auto routers = readPluginRouters(files);
    const QMutexLocker lock(&pluginRoutersMutex);
    ++pluginGeneration;
    if (routers.isEmpty())
        pluginRouters.remove(owner);
    else
        pluginRouters.insert(owner, std::move(routers));
}

quint64 RouteProvider::pluginRouterGeneration()
{
    const QMutexLocker lock(&pluginRoutersMutex);
    return pluginGeneration;
}

QString RouteProvider::pluginRouterId(const QString &owner, const QString &reference)
{
    if (owner.isEmpty() || reference.isEmpty())
        return {};
    const auto id = pluginRouterPrefix + owner + u'/' + reference;
    return PluginRouterRegistry::findPluginRouter(id) ? id : QString();
}
