#include "routing/RoutePlanner.h"

#include <QSettings>
#include <QUuid>

namespace {
QString onlineDefaultUrl(const QString &provider)
{
    if (provider == QLatin1String("osrm")) return QStringLiteral("https://router.project-osrm.org/route/v1/");
    if (provider == QLatin1String("graphhopper")) return QStringLiteral("https://graphhopper.com/api/1/route");
    if (provider == QLatin1String("ors")) return QStringLiteral("https://api.openrouteservice.org/v2/directions/");
    return {};
}

QString onlineDefaultVehicle(const QString &provider)
{
    return provider == QLatin1String("ors") ? QStringLiteral("driving-car") : QStringLiteral("car");
}

QString onlineSetting(const QSettings *settings, const QString &provider, const QString &name, const QString &profile)
{
    const auto instance = settings ? settings->value(QStringLiteral("routing/onlineSelected/") + provider + u'/' + profile).toString() : QString();
    if (!instance.isEmpty())
        return QStringLiteral("routing/onlineInstances/") + instance + u'/' + name;
    if (provider == QLatin1String("osrm") && (name == QLatin1String("Url") || name == QLatin1String("Vehicle")))
        return QStringLiteral("routing/osrm") + name + u'/' + profile;
    return QStringLiteral("routing/online/") + provider + u'/' + name + u'/' + profile;
}
}

RouteProvider::Options RoutePlanner::optionsForProfile(const QString &profile) const
{
    auto options = m_routingOptions.value(profile);
    const auto provider = m_settings ? m_settings->value(QStringLiteral("routing/provider/") + profile).toString() : QString();
    if (provider == QLatin1String("osrm") || provider == QLatin1String("graphhopper")
        || provider == QLatin1String("ors") || provider == QLatin1String("gpx")) {
        options.onlineRouting = true;
        options.onlineProvider = provider;
        options.onlineUrl = m_settings->value(onlineSetting(m_settings, provider, QStringLiteral("Url"), profile), onlineDefaultUrl(provider)).toString();
        options.onlineVehicle = m_settings->value(onlineSetting(m_settings, provider, QStringLiteral("Vehicle"), profile), onlineDefaultVehicle(provider)).toString();
        options.onlineApiKey = m_settings->value(onlineSetting(m_settings, provider, QStringLiteral("ApiKey"), profile)).toString();
        options.onlineGpxApproximate = m_settings->value(onlineSetting(m_settings, provider, QStringLiteral("Approximate"), profile), false).toBool();
        options.onlineGpxApproximationProfile = m_settings->value(onlineSetting(m_settings, provider, QStringLiteral("ApproximationProfile"), profile)).toString();
        options.onlineGpxTimestamps = m_settings->value(onlineSetting(m_settings, provider, QStringLiteral("Timestamps"), profile), false).toBool();
        options.onlineGpxFallback = m_settings->value(onlineSetting(m_settings, provider, QStringLiteral("Fallback"), profile), false).toBool();
    }
    return options;
}

QString RoutePlanner::routingProvider() const
{
    return m_settings ? m_settings->value(QStringLiteral("routing/provider/") + m_profile,
                                          QStringLiteral("offline")).toString() : QStringLiteral("offline");
}

QStringList RoutePlanner::onlineRoutingInstances() const
{
    if (!m_settings || routingProvider() == QLatin1String("offline"))
        return {};
    return m_settings->value(QStringLiteral("routing/onlineIds/") + routingProvider()).toStringList();
}

QString RoutePlanner::onlineRoutingInstance() const
{
    return m_settings ? m_settings->value(QStringLiteral("routing/onlineSelected/") + routingProvider() + u'/' + m_profile).toString() : QString();
}

void RoutePlanner::setOnlineRoutingInstance(const QString &id)
{
    if (m_guiding || m_guidancePaused || !m_settings || (!id.isEmpty() && !onlineRoutingInstances().contains(id)) || id == onlineRoutingInstance())
        return;
    m_settings->setValue(QStringLiteral("routing/onlineSelected/") + routingProvider() + u'/' + m_profile, id);
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

void RoutePlanner::addOnlineRoutingInstance()
{
    if (m_guiding || m_guidancePaused || !m_settings || routingProvider() == QLatin1String("offline"))
        return;
    auto ids = onlineRoutingInstances();
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    ids.append(id);
    m_settings->setValue(QStringLiteral("routing/onlineIds/") + routingProvider(), ids);
    setOnlineRoutingInstance(id);
}

QString RoutePlanner::onlineRoutingInstanceName() const
{
    return onlineRoutingNameForInstance(onlineRoutingInstance());
}

QString RoutePlanner::onlineRoutingNameForInstance(const QString &id) const
{
    return m_settings && !id.isEmpty() ? m_settings->value(QStringLiteral("routing/onlineInstances/") + id + QStringLiteral("/Name"), id).toString() : QString();
}

void RoutePlanner::setOnlineRoutingInstanceName(const QString &name)
{
    const auto id = onlineRoutingInstance();
    if (m_guiding || m_guidancePaused || !m_settings || id.isEmpty() || name.trimmed().isEmpty())
        return;
    m_settings->setValue(QStringLiteral("routing/onlineInstances/") + id + QStringLiteral("/Name"), name.trimmed());
    emit routingOptionsChanged();
}

void RoutePlanner::removeOnlineRoutingInstance()
{
    const auto id = onlineRoutingInstance();
    if (m_guiding || m_guidancePaused || !m_settings || id.isEmpty())
        return;
    auto ids = onlineRoutingInstances();
    ids.removeAll(id);
    m_settings->setValue(QStringLiteral("routing/onlineIds/") + routingProvider(), ids);
    // Other profiles using this instance fall back to their preserved default.
    m_settings->beginGroup(QStringLiteral("routing/onlineSelected/") + routingProvider());
    for (const auto &profile : m_settings->childKeys())
        if (m_settings->value(profile).toString() == id)
            m_settings->remove(profile);
    m_settings->endGroup();
    m_settings->remove(QStringLiteral("routing/onlineInstances/") + id);
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

void RoutePlanner::setRoutingProvider(const QString &provider)
{
    if (m_guiding || m_guidancePaused || !m_settings || (provider != QStringLiteral("offline") && provider != QStringLiteral("osrm")
        && provider != QStringLiteral("graphhopper") && provider != QStringLiteral("ors") && provider != QStringLiteral("gpx"))
        || provider == routingProvider())
        return;
    m_settings->setValue(QStringLiteral("routing/provider/") + m_profile, provider);
    emit routingOptionsChanged();
    if (m_state == Ready || m_state == Calculating || m_state == Failed)
        calculate();
}

QString RoutePlanner::onlineRoutingUrl() const
{
    const auto provider = routingProvider();
    return m_settings ? m_settings->value(onlineSetting(m_settings, provider, QStringLiteral("Url"), m_profile),
        onlineDefaultUrl(provider)).toString() : QString();
}

void RoutePlanner::setOnlineRoutingUrl(const QString &url)
{
    if (m_guiding || m_guidancePaused || !m_settings || url == onlineRoutingUrl())
        return;
    m_settings->setValue(onlineSetting(m_settings, routingProvider(), QStringLiteral("Url"), m_profile), url.trimmed());
    emit routingOptionsChanged();
    if (routingProvider() != QStringLiteral("offline") && (m_state == Ready || m_state == Calculating || m_state == Failed))
        calculate();
}

QString RoutePlanner::onlineRoutingVehicle() const
{
    const auto provider = routingProvider();
    return m_settings ? m_settings->value(onlineSetting(m_settings, provider, QStringLiteral("Vehicle"), m_profile),
                                           onlineDefaultVehicle(provider)).toString() : QStringLiteral("car");
}

void RoutePlanner::setOnlineRoutingVehicle(const QString &vehicle)
{
    const auto provider = routingProvider();
    const QStringList vehicles = provider == QLatin1String("ors")
        ? QStringList{"driving-car", "driving-hgv", "cycling-regular", "cycling-road", "cycling-mountain", "cycling-electric", "foot-walking", "foot-hiking", "wheelchair"}
        : provider == QLatin1String("graphhopper")
            ? QStringList{"car", "bike", "foot", "hike", "mtb", "racingbike", "scooter", "truck", "small_truck"}
            : QStringList{"car", "bike", "foot"};
    if (m_guiding || m_guidancePaused || !m_settings || !vehicles.contains(vehicle) || vehicle == onlineRoutingVehicle())
        return;
    m_settings->setValue(onlineSetting(m_settings, provider, QStringLiteral("Vehicle"), m_profile), vehicle);
    emit routingOptionsChanged();
    if (provider != QStringLiteral("offline") && (m_state == Ready || m_state == Calculating || m_state == Failed))
        calculate();
}

QString RoutePlanner::onlineRoutingApiKey() const
{
    return m_settings ? m_settings->value(onlineSetting(m_settings, routingProvider(), QStringLiteral("ApiKey"), m_profile)).toString() : QString();
}

void RoutePlanner::setOnlineRoutingApiKey(const QString &key)
{
    if (m_guiding || m_guidancePaused || !m_settings || key == onlineRoutingApiKey())
        return;
    m_settings->setValue(onlineSetting(m_settings, routingProvider(), QStringLiteral("ApiKey"), m_profile), key.trimmed());
    emit routingOptionsChanged();
    if (routingProvider() != QLatin1String("offline") && (m_state == Ready || m_state == Calculating || m_state == Failed))
        calculate();
}

#define GPX_SETTING(Name, Field) \
bool RoutePlanner::onlineGpx##Name() const { \
    return m_settings && m_settings->value(onlineSetting(m_settings, QStringLiteral("gpx"), QStringLiteral(Field), m_profile), false).toBool(); \
} \
void RoutePlanner::setOnlineGpx##Name(bool value) { \
    if (m_guiding || m_guidancePaused || !m_settings || onlineGpx##Name() == value) return; \
    m_settings->setValue(onlineSetting(m_settings, QStringLiteral("gpx"), QStringLiteral(Field), m_profile), value); \
    emit routingOptionsChanged(); \
    if (routingProvider() == QLatin1String("gpx") && (m_state == Ready || m_state == Calculating || m_state == Failed)) calculate(); \
}
GPX_SETTING(Approximate, "Approximate")
GPX_SETTING(Timestamps, "Timestamps")
GPX_SETTING(Fallback, "Fallback")
#undef GPX_SETTING

QString RoutePlanner::onlineGpxApproximationProfile() const
{
    return m_settings ? m_settings->value(onlineSetting(m_settings, QStringLiteral("gpx"), QStringLiteral("ApproximationProfile"), m_profile)).toString() : QString();
}

void RoutePlanner::setOnlineGpxApproximationProfile(const QString &value)
{
    if (m_guiding || m_guidancePaused || !m_settings || value == onlineGpxApproximationProfile())
        return;
    m_settings->setValue(onlineSetting(m_settings, QStringLiteral("gpx"), QStringLiteral("ApproximationProfile"), m_profile), value);
    emit routingOptionsChanged();
    if (routingProvider() == QLatin1String("gpx") && (m_state == Ready || m_state == Calculating || m_state == Failed))
        calculate();
}
