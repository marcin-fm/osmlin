#include "routing/RoutePlanner.h"
#include "OnlineRoutingConfiguration.h"
#include "routing/calculation/RouteCalculationRequest.h"

RouteProvider::Options RoutePlanner::optionsForProfile(const QString &profile) const
{
    return RouteCalculationRequest::optionsForProfile(m_routingOptions, m_avoidedRoads, m_settings, profile);
}

QString RoutePlanner::routingProvider() const
{
    return OnlineRoutingConfiguration(m_settings, m_profileTransaction.router()).provider();
}

QStringList RoutePlanner::onlineRoutingInstances() const
{
    return OnlineRoutingConfiguration(m_settings, m_profileTransaction.router()).instances();
}

QString RoutePlanner::onlineRoutingInstance() const
{
    return OnlineRoutingConfiguration(m_settings, m_profileTransaction.router()).instance();
}

QString RoutePlanner::onlineRoutingNameForInstance(const QString &id) const
{
    return OnlineRoutingConfiguration(m_settings, m_profileTransaction.router()).instanceName(id);
}

QString RoutePlanner::onlineRoutingInstanceName() const
{
    return onlineRoutingNameForInstance(onlineRoutingInstance());
}

void RoutePlanner::setOnlineRoutingInstance(const QString &id)
{
    if (m_calculationLifecycle.live().guiding() || m_calculationLifecycle.live().paused() || !OnlineRoutingConfiguration(m_settings, m_profileTransaction.router()).selectInstance(id))
        return;
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

void RoutePlanner::addOnlineRoutingInstance()
{
    if (m_calculationLifecycle.live().guiding() || m_calculationLifecycle.live().paused() || !OnlineRoutingConfiguration(m_settings, m_profileTransaction.router()).addInstance())
        return;
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

void RoutePlanner::removeOnlineRoutingInstance()
{
    if (m_calculationLifecycle.live().guiding() || m_calculationLifecycle.live().paused() || !OnlineRoutingConfiguration(m_settings, m_profileTransaction.router()).removeInstance())
        return;
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

void RoutePlanner::setOnlineRoutingInstanceName(const QString &name)
{
    if (m_calculationLifecycle.live().guiding() || m_calculationLifecycle.live().paused() || !OnlineRoutingConfiguration(m_settings, m_profileTransaction.router()).setInstanceName(name))
        return;
    emit routingOptionsChanged();
}

void RoutePlanner::setRoutingProvider(const QString &provider)
{
    if (m_calculationLifecycle.live().guiding() || m_calculationLifecycle.live().paused() || !OnlineRoutingConfiguration(m_settings, m_profileTransaction.router()).setProvider(provider))
        return;
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

QString RoutePlanner::onlineRoutingUrl() const
{
    return OnlineRoutingConfiguration(m_settings, m_profileTransaction.router()).value(routingProvider(), QStringLiteral("Url"));
}

void RoutePlanner::setOnlineRoutingUrl(const QString &url)
{
    if (m_calculationLifecycle.live().guiding() || m_calculationLifecycle.live().paused() || !OnlineRoutingConfiguration(m_settings, m_profileTransaction.router()).setValue(routingProvider(), QStringLiteral("Url"), url))
        return;
    emit routingOptionsChanged();
    if (routingProvider() != QLatin1String("offline") && (m_state == Ready || m_state == Calculating || m_state == Failed))
        calculate();
}

QString RoutePlanner::onlineRoutingVehicle() const
{
    return OnlineRoutingConfiguration(m_settings, m_profileTransaction.router()).value(routingProvider(), QStringLiteral("Vehicle"));
}

void RoutePlanner::setOnlineRoutingVehicle(const QString &vehicle)
{
    const auto provider = routingProvider();
    if (m_calculationLifecycle.live().guiding() || m_calculationLifecycle.live().paused() || !OnlineRoutingConfiguration(m_settings, m_profileTransaction.router()).setValue(provider, QStringLiteral("Vehicle"), vehicle))
        return;
    emit routingOptionsChanged();
    if (provider != QLatin1String("offline") && (m_state == Ready || m_state == Calculating || m_state == Failed))
        calculate();
}

QString RoutePlanner::onlineRoutingApiKey() const
{
    return OnlineRoutingConfiguration(m_settings, m_profileTransaction.router()).value(routingProvider(), QStringLiteral("ApiKey"));
}

void RoutePlanner::setOnlineRoutingApiKey(const QString &key)
{
    if (m_calculationLifecycle.live().guiding() || m_calculationLifecycle.live().paused() || !OnlineRoutingConfiguration(m_settings, m_profileTransaction.router()).setValue(routingProvider(), QStringLiteral("ApiKey"), key))
        return;
    emit routingOptionsChanged();
    if (routingProvider() != QLatin1String("offline") && (m_state == Ready || m_state == Calculating || m_state == Failed))
        calculate();
}

#define GPX_SETTING(Name, Field) \
bool RoutePlanner::onlineGpx##Name() const { \
    return OnlineRoutingConfiguration(m_settings, m_profileTransaction.router()).flag(QStringLiteral(Field)); \
} \
void RoutePlanner::setOnlineGpx##Name(bool value) { \
    if (m_calculationLifecycle.live().guiding() || m_calculationLifecycle.live().paused() || !OnlineRoutingConfiguration(m_settings, m_profileTransaction.router()).setFlag(QStringLiteral(Field), value)) return; \
    emit routingOptionsChanged(); \
    if (routingProvider() == QLatin1String("gpx") && (m_state == Ready || m_state == Calculating || m_state == Failed)) calculate(); \
}
GPX_SETTING(Approximate, "Approximate")
GPX_SETTING(Timestamps, "Timestamps")
GPX_SETTING(Fallback, "Fallback")
#undef GPX_SETTING

QString RoutePlanner::onlineGpxApproximationProfile() const
{
    return OnlineRoutingConfiguration(m_settings, m_profileTransaction.router()).value(QStringLiteral("gpx"), QStringLiteral("ApproximationProfile"));
}

void RoutePlanner::setOnlineGpxApproximationProfile(const QString &value)
{
    if (m_calculationLifecycle.live().guiding() || m_calculationLifecycle.live().paused() || !OnlineRoutingConfiguration(m_settings, m_profileTransaction.router()).setValue(QStringLiteral("gpx"), QStringLiteral("ApproximationProfile"), value))
        return;
    emit routingOptionsChanged();
    if (routingProvider() == QLatin1String("gpx") && (m_state == Ready || m_state == Calculating || m_state == Failed))
        calculate();
}
