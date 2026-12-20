#include "OsmAndCore/QtExtensions.h"

#include "RouteProfileCatalog.h"

#include "routing/plugins/PluginRouterRegistry.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace RouteProfileCatalog {
namespace {

using PluginRouterRegistry::findPluginRouter;

const Profile profiles[] = {
    {"car", QT_TRANSLATE_NOOP("RouteProvider", "Car"), "car", "default", 12.5, RouteTypeRule::PROFILE_CAR},
    {"bicycle", QT_TRANSLATE_NOOP("RouteProvider", "Bicycle"), "bicycle", "default", 2.77, RouteTypeRule::PROFILE_NONE},
    {"pedestrian", QT_TRANSLATE_NOOP("RouteProvider", "Walking"), "pedestrian", "default", 1.11, RouteTypeRule::PROFILE_NONE},
    {"public_transport", QT_TRANSLATE_NOOP("RouteProvider", "Public transport"), nullptr, "default", 10, RouteTypeRule::PROFILE_NONE},
    {"truck", QT_TRANSLATE_NOOP("RouteProvider", "Truck"), "car", "truck", 12.5, RouteTypeRule::PROFILE_TRUCK},
    {"motorcycle", QT_TRANSLATE_NOOP("RouteProvider", "Motorcycle"), "car", "motorcycle", 12.5, RouteTypeRule::PROFILE_CAR},
    {"moped", QT_TRANSLATE_NOOP("RouteProvider", "Moped"), "moped", "default", 2.77, RouteTypeRule::PROFILE_NONE},
    {"train", QT_TRANSLATE_NOOP("RouteProvider", "Train"), "train", "default", 10, RouteTypeRule::PROFILE_NONE},
    {"boat", QT_TRANSLATE_NOOP("RouteProvider", "Boat"), "boat", "default", 1.38, RouteTypeRule::PROFILE_NONE},
    {"aircraft", QT_TRANSLATE_NOOP("RouteProvider", "Aircraft"), nullptr, "default", 200, RouteTypeRule::PROFILE_NONE},
    {"ski", QT_TRANSLATE_NOOP("RouteProvider", "Skiing"), "ski", "default", 1.38, RouteTypeRule::PROFILE_NONE},
    {"horse", QT_TRANSLATE_NOOP("RouteProvider", "Horseback riding"), "horsebackriding", "default", 1.66, RouteTypeRule::PROFILE_NONE},
};

bool isDimension(const RoutingParameter &parameter)
{
    return parameter.type == RoutingParameterType::NUMERIC
        && (parameter.id == "width" || parameter.id == "height" || parameter.id == "length"
            || parameter.id == "weight");
}

} // namespace

const Profile *find(const QString &id)
{
    const auto entry = std::find_if(std::begin(profiles), std::end(profiles),
        [&id](const auto &profile) { return id == QLatin1String(profile.id); });
    return entry == std::end(profiles) ? nullptr : entry;
}

bool supports(const QString &id)
{
    return find(id) || findPluginRouter(id).has_value();
}

bool usesOfflineRouter(const QString &id)
{
    const auto profile = find(id);
    return (profile && profile->router) || findPluginRouter(id).has_value();
}

bool supportsFastRouting(const QString &id)
{
    const auto profile = find(id);
    if (!profile || !profile->router)
        return false;
    const QLatin1String router(profile->router);
    return router == QLatin1String("car") || router == QLatin1String("bicycle");
}

bool hasRoutingParameters(const QString &id)
{
    const auto profile = find(id);
    return findPluginRouter(id).has_value()
        || (profile && profile->router)
        || id == RouteProvider::transitProfile;
}

double speed(const QString &id)
{
    const auto profile = find(id);
    return profile ? profile->speed : 1.11;
}

int speedLimitProfile(const QString &id)
{
    const auto profile = find(id);
    return profile ? profile->speedLimitProfile : RouteTypeRule::PROFILE_NONE;
}

std::string routerKey(const QString &id)
{
    if (const auto plugin = findPluginRouter(id))
        return plugin->nativeKey();
    const auto profile = find(id);
    return profile && profile->router ? std::string(profile->router) : std::string();
}

std::string variant(const QString &id)
{
    const auto profile = find(id);
    return profile ? std::string(profile->variant) : std::string("default");
}

QVariantList publicProfiles()
{
    QVariantList result;
    for (const auto &profile : profiles) {
        result.append(QVariantMap{
            {QStringLiteral("id"), QString::fromLatin1(profile.id)},
            {QStringLiteral("name"), QCoreApplication::translate("RouteProvider", profile.name)},
            {QStringLiteral("offlineRouter"), profile.router != nullptr}
        });
    }
    return result;
}

QList<RouteProvider::Parameter> availableParameters(
    const QString &id, const std::shared_ptr<RoutingConfigurationBuilder> &builder)
{
    const auto profile = find(id);
    const auto plugin = findPluginRouter(id);
    if (!plugin && (!profile || (!profile->router && id != RouteProvider::transitProfile)))
        return {};
    if (!builder)
        return {};
    const auto key = plugin ? plugin->nativeKey()
        : profile->router ? std::string(profile->router) : std::string("public_transport");
    const auto router = builder->routers.find(key);
    if (router == builder->routers.end())
        return {};

    QList<RouteProvider::Parameter> result;
    for (const auto &parameter : router->second->getParametersList(plugin ? "default" : profile->variant)) {
        RouteProvider::Parameter option;
        option.id = QString::fromStdString(parameter.id);
        option.name = QString::fromStdString(parameter.name);
        if (parameter.type == RoutingParameterType::BOOLEAN) {
            option.group = QString::fromStdString(parameter.group);
            option.enabledByDefault = parameter.defaultBoolean;
        } else if (isDimension(parameter)) {
            option.dimensionDefault = parameter.defaultNumeric;
        } else if (parameter.type == RoutingParameterType::NUMERIC && !parameter.possibleValues.empty()) {
            option.defaultChoice = QString::fromStdString(parameter.getDefaultString());
            for (std::size_t i = 0; i < parameter.possibleValues.size(); ++i) {
                const auto value = QString::fromStdString(parameter.getNumericValueAsString(parameter.possibleValues[i]));
                auto label = i < parameter.possibleValueDescriptions.size()
                    ? QString::fromStdString(parameter.possibleValueDescriptions[i]) : value;
                if (label == QLatin1String("-"))
                    label = QCoreApplication::translate("RouteProvider", "Not selected");
                option.choices.append({value, label});
            }
        } else {
            continue;
        }
        result.append(std::move(option));
    }
    return result;
}

MAP_STR_STR parameters(GeneralRouter &router, const std::string &routerVariant,
                       const RouteProvider::Options &options)
{
    const auto definitions = router.getParametersList(routerVariant);
    QHash<QString, QString> choices;
    for (const auto &parameter : definitions) {
        if (parameter.type != RoutingParameterType::BOOLEAN || parameter.group.empty())
            continue;
        const auto group = QString::fromStdString(parameter.group);
        const auto id = QString::fromStdString(parameter.id);
        if (options.groups.value(group) == id)
            choices.insert(group, id);
    }

    MAP_STR_STR result;
    for (const auto &parameter : definitions) {
        const auto id = QString::fromStdString(parameter.id);
        if (parameter.type == RoutingParameterType::BOOLEAN) {
            const auto group = QString::fromStdString(parameter.group);
            const auto choice = choices.value(group);
            const auto enabled = choice.isEmpty() ? options.switches.value(id, parameter.defaultBoolean) : choice == id;
            // Android omits false booleans: rules test for the key's presence.
            if (enabled)
                result[parameter.id] = "true";
        } else if (isDimension(parameter)) {
            const auto value = options.dimensions.value(id, parameter.defaultNumeric);
            result[parameter.id] = std::isfinite(value) && value >= 0
                ? QString::number(value, 'f', 6).toStdString() : parameter.getDefaultString();
        } else {
            const auto selected = options.numericChoices.value(id).toStdString();
            const bool valid = parameter.type == RoutingParameterType::NUMERIC
                && !selected.empty() && std::any_of(parameter.possibleValues.begin(), parameter.possibleValues.end(),
                    [&parameter, &selected](double value) { return parameter.getNumericValueAsString(value) == selected; });
            result[parameter.id] = valid ? selected : parameter.getDefaultString();
        }
    }
    if (routerVariant != "default")
        result["profile_" + routerVariant] = "true";
    return result;
}

} // namespace RouteProfileCatalog
