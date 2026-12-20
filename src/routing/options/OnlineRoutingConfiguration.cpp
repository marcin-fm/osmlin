#include "OnlineRoutingConfiguration.h"

#include <QSettings>
#include <QUuid>

namespace {
QString defaultUrl(const QString &provider)
{
    if (provider == QLatin1String("osrm")) return QStringLiteral("https://router.project-osrm.org/route/v1/");
    if (provider == QLatin1String("graphhopper")) return QStringLiteral("https://graphhopper.com/api/1/route");
    if (provider == QLatin1String("ors")) return QStringLiteral("https://api.openrouteservice.org/v2/directions/");
    return {};
}

QString defaultVehicle(const QString &provider)
{
    return provider == QLatin1String("ors") ? QStringLiteral("driving-car") : QStringLiteral("car");
}
}

QString OnlineRoutingConfiguration::provider() const
{
    return m_settings ? m_settings->value(QStringLiteral("routing/provider/") + m_profile,
                                           QStringLiteral("offline")).toString() : QStringLiteral("offline");
}

QString OnlineRoutingConfiguration::key(const QString &provider, const QString &field) const
{
    const auto selected = m_settings ? m_settings->value(QStringLiteral("routing/onlineSelected/") + provider + u'/' + m_profile).toString() : QString();
    if (!selected.isEmpty())
        return QStringLiteral("routing/onlineInstances/") + selected + u'/' + field;
    if (provider == QLatin1String("osrm") && (field == QLatin1String("Url") || field == QLatin1String("Vehicle")))
        return QStringLiteral("routing/osrm") + field + u'/' + m_profile;
    return QStringLiteral("routing/online/") + provider + u'/' + field + u'/' + m_profile;
}

QStringList OnlineRoutingConfiguration::instances() const
{
    if (!m_settings || provider() == QLatin1String("offline"))
        return {};
    return m_settings->value(QStringLiteral("routing/onlineIds/") + provider()).toStringList();
}

QString OnlineRoutingConfiguration::instance() const
{
    return m_settings ? m_settings->value(QStringLiteral("routing/onlineSelected/") + provider() + u'/' + m_profile).toString() : QString();
}

QString OnlineRoutingConfiguration::instanceName(const QString &id) const
{
    return m_settings && !id.isEmpty() ? m_settings->value(QStringLiteral("routing/onlineInstances/") + id + QStringLiteral("/Name"), id).toString() : QString();
}

QString OnlineRoutingConfiguration::value(const QString &provider, const QString &field) const
{
    if (!m_settings)
        return field == QLatin1String("Vehicle") ? QStringLiteral("car") : QString();
    const auto fallback = field == QLatin1String("Url") ? defaultUrl(provider)
        : field == QLatin1String("Vehicle") ? defaultVehicle(provider) : QString();
    return m_settings->value(key(provider, field), fallback).toString();
}

bool OnlineRoutingConfiguration::flag(const QString &field) const
{
    return m_settings && m_settings->value(key(QStringLiteral("gpx"), field), false).toBool();
}

RouteProvider::Options OnlineRoutingConfiguration::apply(RouteProvider::Options options) const
{
    const auto selected = m_settings ? m_settings->value(QStringLiteral("routing/provider/") + m_profile).toString() : QString();
    if (selected == QLatin1String("osrm") || selected == QLatin1String("graphhopper")
        || selected == QLatin1String("ors") || selected == QLatin1String("gpx")) {
        options.onlineRouting = true;
        options.onlineProvider = selected;
        options.onlineUrl = value(selected, QStringLiteral("Url"));
        options.onlineVehicle = value(selected, QStringLiteral("Vehicle"));
        options.onlineApiKey = value(selected, QStringLiteral("ApiKey"));
        options.onlineGpxApproximationProfile = value(selected, QStringLiteral("ApproximationProfile"));
        options.onlineGpxApproximate = m_settings->value(key(selected, QStringLiteral("Approximate")), false).toBool();
        options.onlineGpxTimestamps = m_settings->value(key(selected, QStringLiteral("Timestamps")), false).toBool();
        options.onlineGpxFallback = m_settings->value(key(selected, QStringLiteral("Fallback")), false).toBool();
    }
    return options;
}

bool OnlineRoutingConfiguration::setProvider(const QString &selected)
{
    if (!m_settings || (selected != QLatin1String("offline") && selected != QLatin1String("osrm")
        && selected != QLatin1String("graphhopper") && selected != QLatin1String("ors")
        && selected != QLatin1String("gpx")) || selected == provider())
        return false;
    m_settings->setValue(QStringLiteral("routing/provider/") + m_profile, selected);
    return true;
}

bool OnlineRoutingConfiguration::selectInstance(const QString &id)
{
    if (!m_settings || (!id.isEmpty() && !instances().contains(id)) || id == instance())
        return false;
    m_settings->setValue(QStringLiteral("routing/onlineSelected/") + provider() + u'/' + m_profile, id);
    return true;
}

bool OnlineRoutingConfiguration::addInstance()
{
    if (!m_settings || provider() == QLatin1String("offline"))
        return false;
    auto ids = instances();
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    ids.append(id);
    m_settings->setValue(QStringLiteral("routing/onlineIds/") + provider(), ids);
    return selectInstance(id);
}

bool OnlineRoutingConfiguration::removeInstance()
{
    const auto id = instance();
    if (!m_settings || id.isEmpty())
        return false;
    auto ids = instances();
    ids.removeAll(id);
    m_settings->setValue(QStringLiteral("routing/onlineIds/") + provider(), ids);
    m_settings->beginGroup(QStringLiteral("routing/onlineSelected/") + provider());
    for (const auto &profile : m_settings->childKeys())
        if (m_settings->value(profile).toString() == id)
            m_settings->remove(profile);
    m_settings->endGroup();
    m_settings->remove(QStringLiteral("routing/onlineInstances/") + id);
    return true;
}

bool OnlineRoutingConfiguration::setInstanceName(const QString &name)
{
    const auto id = instance();
    if (!m_settings || id.isEmpty() || name.trimmed().isEmpty())
        return false;
    m_settings->setValue(QStringLiteral("routing/onlineInstances/") + id + QStringLiteral("/Name"), name.trimmed());
    return true;
}

bool OnlineRoutingConfiguration::setValue(const QString &selected, const QString &field, const QString &newValue)
{
    if (!m_settings || newValue == value(selected, field))
        return false;
    if (field == QLatin1String("Vehicle")) {
        const QStringList vehicles = selected == QLatin1String("ors")
            ? QStringList{"driving-car", "driving-hgv", "cycling-regular", "cycling-road", "cycling-mountain", "cycling-electric", "foot-walking", "foot-hiking", "wheelchair"}
            : selected == QLatin1String("graphhopper")
                ? QStringList{"car", "bike", "foot", "hike", "mtb", "racingbike", "scooter", "truck", "small_truck"}
                : QStringList{"car", "bike", "foot"};
        if (!vehicles.contains(newValue))
            return false;
    }
    m_settings->setValue(key(selected, field),
                         field == QLatin1String("Url") || field == QLatin1String("ApiKey") ? newValue.trimmed() : newValue);
    return true;
}

bool OnlineRoutingConfiguration::setFlag(const QString &field, bool enabled)
{
    if (!m_settings || flag(field) == enabled)
        return false;
    m_settings->setValue(key(QStringLiteral("gpx"), field), enabled);
    return true;
}
