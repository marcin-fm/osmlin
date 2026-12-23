#include "routing/RoutePlanner.h"
#include "OnlineRoutingConfiguration.h"

RouteProvider::Options RoutePlanner::optionsForProfile(const QString &profile) const
{
    auto options = m_routingOptions.options(profile);
    options.avoidedRoads = m_avoidedRoads.roads(profile);
    return OnlineRoutingConfiguration(m_settings, profile).apply(options);
}

QString RoutePlanner::routingProvider() const
{
    return OnlineRoutingConfiguration(m_settings, m_profile).provider();
}

QStringList RoutePlanner::onlineRoutingInstances() const
{
    return OnlineRoutingConfiguration(m_settings, m_profile).instances();
}

QString RoutePlanner::onlineRoutingInstance() const
{
    return OnlineRoutingConfiguration(m_settings, m_profile).instance();
}

QString RoutePlanner::onlineRoutingNameForInstance(const QString &id) const
{
    return OnlineRoutingConfiguration(m_settings, m_profile).instanceName(id);
}

QString RoutePlanner::onlineRoutingInstanceName() const
{
    return onlineRoutingNameForInstance(onlineRoutingInstance());
}

void RoutePlanner::setOnlineRoutingInstance(const QString &id)
{
    if (m_guiding || m_guidancePaused || !OnlineRoutingConfiguration(m_settings, m_profile).selectInstance(id))
        return;
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

void RoutePlanner::addOnlineRoutingInstance()
{
    if (m_guiding || m_guidancePaused || !OnlineRoutingConfiguration(m_settings, m_profile).addInstance())
        return;
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

void RoutePlanner::removeOnlineRoutingInstance()
{
    if (m_guiding || m_guidancePaused || !OnlineRoutingConfiguration(m_settings, m_profile).removeInstance())
        return;
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

void RoutePlanner::setOnlineRoutingInstanceName(const QString &name)
{
    if (m_guiding || m_guidancePaused || !OnlineRoutingConfiguration(m_settings, m_profile).setInstanceName(name))
        return;
    emit routingOptionsChanged();
}

void RoutePlanner::setRoutingProvider(const QString &provider)
{
    if (m_guiding || m_guidancePaused || !OnlineRoutingConfiguration(m_settings, m_profile).setProvider(provider))
        return;
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

QString RoutePlanner::onlineRoutingUrl() const
{
    return OnlineRoutingConfiguration(m_settings, m_profile).value(routingProvider(), QStringLiteral("Url"));
}

void RoutePlanner::setOnlineRoutingUrl(const QString &url)
{
    if (m_guiding || m_guidancePaused || !OnlineRoutingConfiguration(m_settings, m_profile).setValue(routingProvider(), QStringLiteral("Url"), url))
        return;
    emit routingOptionsChanged();
    if (routingProvider() != QLatin1String("offline") && (m_state == Ready || m_state == Calculating || m_state == Failed))
        calculate();
}

QString RoutePlanner::onlineRoutingVehicle() const
{
    return OnlineRoutingConfiguration(m_settings, m_profile).value(routingProvider(), QStringLiteral("Vehicle"));
}

void RoutePlanner::setOnlineRoutingVehicle(const QString &vehicle)
{
    const auto provider = routingProvider();
    if (m_guiding || m_guidancePaused || !OnlineRoutingConfiguration(m_settings, m_profile).setValue(provider, QStringLiteral("Vehicle"), vehicle))
        return;
    emit routingOptionsChanged();
    if (provider != QLatin1String("offline") && (m_state == Ready || m_state == Calculating || m_state == Failed))
        calculate();
}

QString RoutePlanner::onlineRoutingApiKey() const
{
    return OnlineRoutingConfiguration(m_settings, m_profile).value(routingProvider(), QStringLiteral("ApiKey"));
}

void RoutePlanner::setOnlineRoutingApiKey(const QString &key)
{
    if (m_guiding || m_guidancePaused || !OnlineRoutingConfiguration(m_settings, m_profile).setValue(routingProvider(), QStringLiteral("ApiKey"), key))
        return;
    emit routingOptionsChanged();
    if (routingProvider() != QLatin1String("offline") && (m_state == Ready || m_state == Calculating || m_state == Failed))
        calculate();
}

#define GPX_SETTING(Name, Field) \
bool RoutePlanner::onlineGpx##Name() const { \
    return OnlineRoutingConfiguration(m_settings, m_profile).flag(QStringLiteral(Field)); \
} \
void RoutePlanner::setOnlineGpx##Name(bool value) { \
    if (m_guiding || m_guidancePaused || !OnlineRoutingConfiguration(m_settings, m_profile).setFlag(QStringLiteral(Field), value)) return; \
    emit routingOptionsChanged(); \
    if (routingProvider() == QLatin1String("gpx") && (m_state == Ready || m_state == Calculating || m_state == Failed)) calculate(); \
}
GPX_SETTING(Approximate, "Approximate")
GPX_SETTING(Timestamps, "Timestamps")
GPX_SETTING(Fallback, "Fallback")
#undef GPX_SETTING

QString RoutePlanner::onlineGpxApproximationProfile() const
{
    return OnlineRoutingConfiguration(m_settings, m_profile).value(QStringLiteral("gpx"), QStringLiteral("ApproximationProfile"));
}

void RoutePlanner::setOnlineGpxApproximationProfile(const QString &value)
{
    if (m_guiding || m_guidancePaused || !OnlineRoutingConfiguration(m_settings, m_profile).setValue(QStringLiteral("gpx"), QStringLiteral("ApproximationProfile"), value))
        return;
    emit routingOptionsChanged();
    if (routingProvider() == QLatin1String("gpx") && (m_state == Ready || m_state == Calculating || m_state == Failed))
        calculate();
}
