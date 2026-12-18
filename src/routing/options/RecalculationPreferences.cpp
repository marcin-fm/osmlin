#include "routing/RoutePlanner.h"
#include "routing/options/SettingsProfileFlags.h"

#include <QGeoCoordinate>
#include <QSettings>

#include <cmath>
#include <type_traits>

namespace {

bool isValidRouteRecalculationDistance(double distance)
{
    return std::isfinite(distance) && distance >= 0 && distance <= 1609;
}

}

bool RoutePlanner::offRouteRecalculation() const
{
    return m_offRouteRecalculation.value(m_profile, true);
}

void RoutePlanner::setOffRouteRecalculation(bool enabled)
{
    if (enabled == offRouteRecalculation())
        return;
    m_offRouteRecalculation.insert(m_profile, enabled);
    if (m_settings)
        m_settings->setValue(QStringLiteral("routing/offRouteRecalculation/") + m_profile, enabled);
    emit routingOptionsChanged();
}

bool RoutePlanner::wrongDirectionRecalculation() const
{
    return m_wrongDirectionRecalculation.value(m_profile, true);
}

void RoutePlanner::setWrongDirectionRecalculation(bool enabled)
{
    if (enabled == wrongDirectionRecalculation())
        return;
    m_wrongDirectionRecalculation.insert(m_profile, enabled);
    if (m_settings)
        m_settings->setValue(QStringLiteral("routing/wrongDirectionRecalculation/") + m_profile, enabled);
    emit routingOptionsChanged();
}

double RoutePlanner::routeRecalculationDistance() const
{
    return m_routeRecalculationDistance.value(m_profile, 0);
}

void RoutePlanner::setRouteRecalculationDistance(double distance)
{
    if (!isValidRouteRecalculationDistance(distance) || distance == routeRecalculationDistance())
        return;
    m_routeRecalculationDistance.insert(m_profile, distance);
    if (m_settings)
        m_settings->setValue(QStringLiteral("routing/recalculationDistance/") + m_profile, distance);
    emit routingOptionsChanged();
}

void RoutePlanner::loadRoutingOptions(QSettings &settings)
{
    m_routingOptions.clear();
    RouteSettings::readProfileFlags(settings, QStringLiteral("routing/offRouteRecalculation"), m_offRouteRecalculation);
    RouteSettings::readProfileFlags(settings, QStringLiteral("routing/wrongDirectionRecalculation"), m_wrongDirectionRecalculation);
    m_routeRecalculationDistance.clear();
    settings.beginGroup(QStringLiteral("routing/recalculationDistance"));
    for (const auto &profile : settings.childKeys()) {
        bool valid = false;
        const double distance = settings.value(profile).toDouble(&valid);
        if (valid && isValidRouteRecalculationDistance(distance))
            m_routeRecalculationDistance.insert(profile, distance);
    }
    settings.endGroup();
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
