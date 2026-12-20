#pragma once

#include "routing/RouteProvider.h"

#include <routingConfiguration.h>

#include <optional>
#include <string>

namespace RouteProfileCatalog {

struct Profile {
    const char *id;
    const char *name;
    const char *router;
    const char *variant;
    double speed;
    int speedLimitProfile;
};

const Profile *find(const QString &id);
bool supports(const QString &id);
bool usesOfflineRouter(const QString &id);
bool supportsFastRouting(const QString &id);
bool hasRoutingParameters(const QString &id);
double speed(const QString &id);
int speedLimitProfile(const QString &id);
std::string routerKey(const QString &id);
std::string variant(const QString &id);
QVariantList publicProfiles();
QList<RouteProvider::Parameter> availableParameters(
    const QString &id, const std::shared_ptr<RoutingConfigurationBuilder> &builder);
MAP_STR_STR parameters(GeneralRouter &router, const std::string &variant,
                       const RouteProvider::Options &options);

} // namespace RouteProfileCatalog
