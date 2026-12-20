#include "routing/RoutePlanner.h"

#include <QGeoCoordinate>
#include <QSettings>

#include <type_traits>

bool RoutePlanner::offRouteRecalculation() const
{
    return m_recalculationPreferences.offRoute(m_profile);
}

void RoutePlanner::setOffRouteRecalculation(bool enabled)
{
    if (m_recalculationPreferences.setOffRoute(m_profile, enabled, m_settings))
        emit routingOptionsChanged();
}

bool RoutePlanner::wrongDirectionRecalculation() const
{
    return m_recalculationPreferences.wrongDirection(m_profile);
}

void RoutePlanner::setWrongDirectionRecalculation(bool enabled)
{
    if (m_recalculationPreferences.setWrongDirection(m_profile, enabled, m_settings))
        emit routingOptionsChanged();
}

double RoutePlanner::routeRecalculationDistance() const
{
    return m_recalculationPreferences.distance(m_profile);
}

void RoutePlanner::setRouteRecalculationDistance(double distance)
{
    if (m_recalculationPreferences.setDistance(m_profile, distance, m_settings))
        emit routingOptionsChanged();
}

void RoutePlanner::loadRoutingOptions(QSettings &settings)
{
    m_routingOptions.clear();
    m_recalculationPreferences.load(settings);
    const auto readOptions = [&](const QString &category, auto member) {
        settings.beginGroup(QStringLiteral("routing/") + category);
        for (const auto &profile : settings.childGroups()) {
            settings.beginGroup(profile);
            auto &values = m_routingOptions[profile].*member;
            using Value = typename std::decay_t<decltype(values)>::mapped_type;
            for (const auto &id : settings.childKeys()) {
                const auto value = settings.value(id);
                if (value.canConvert<Value>())
                    values.insert(id, value.value<Value>());
            }
            settings.endGroup();
        }
        settings.endGroup();
    };
    readOptions(QStringLiteral("switches"), &RouteProvider::Options::switches);
    readOptions(QStringLiteral("groups"), &RouteProvider::Options::groups);
    readOptions(QStringLiteral("dimensions"), &RouteProvider::Options::dimensions);
    readOptions(QStringLiteral("numericChoices"), &RouteProvider::Options::numericChoices);
    settings.beginGroup(QStringLiteral("routing/calculationMethod"));
    for (const auto &profile : settings.childKeys()) {
        bool valid = false;
        const int method = settings.value(profile).toInt(&valid);
        if (valid && method >= RoutePlanner::Automatic && method <= RoutePlanner::FastOnly
            && RouteProvider::supportsFastRouting(profile))
            m_routingOptions[profile].calculationMethod = static_cast<RouteProvider::CalculationMethod>(method);
    }
    settings.endGroup();
    settings.beginGroup(QStringLiteral("routing/considerTemporaryLimitations"));
    for (const auto &profile : settings.childKeys()) {
        if (RouteProvider::usesOfflineRouter(profile))
            m_routingOptions[profile].considerTemporaryLimitations = settings.value(profile).toBool();
    }
    settings.endGroup();
    settings.beginGroup(QStringLiteral("routing/avoidedRoads"));
    for (const auto &profile : settings.childKeys()) {
        for (const auto &value : settings.value(profile).toList()) {
            const auto row = value.toMap();
            bool idValid = false;
            const auto id = row.value(QStringLiteral("id")).toLongLong(&idValid);
            const auto location = row.value(QStringLiteral("location"));
            const auto point = location.toPointF();
            if (idValid && location.canConvert<QPointF>() && QGeoCoordinate(point.y(), point.x()).isValid()) {
                m_routingOptions[profile].avoidedRoads.append(
                    {id, point, row.value(QStringLiteral("name")).toString()});
            }
        }
    }
    settings.endGroup();
}
