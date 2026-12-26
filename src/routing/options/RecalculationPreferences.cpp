#include "routing/RoutePlanner.h"
#include "RecalculationPreferences.h"

#include <QGeoCoordinate>
#include <QSettings>

bool RoutePlanner::offRouteRecalculation() const
{
    return m_recalculationPreferences->offRoute(m_profile);
}

void RoutePlanner::setOffRouteRecalculation(bool enabled)
{
    if (m_recalculationPreferences->setOffRoute(m_profile, enabled, m_settings))
        emit routingOptionsChanged();
}

bool RoutePlanner::wrongDirectionRecalculation() const
{
    return m_recalculationPreferences->wrongDirection(m_profile);
}

void RoutePlanner::setWrongDirectionRecalculation(bool enabled)
{
    if (m_recalculationPreferences->setWrongDirection(m_profile, enabled, m_settings))
        emit routingOptionsChanged();
}

double RoutePlanner::routeRecalculationDistance() const
{
    return m_recalculationPreferences->distance(m_profile);
}

void RoutePlanner::setRouteRecalculationDistance(double distance)
{
    if (m_recalculationPreferences->setDistance(m_profile, distance, m_settings))
        emit routingOptionsChanged();
}

void RoutePlanner::loadRoutingOptions(QSettings &settings)
{
    m_recalculationPreferences->load(settings);
    m_routingOptions.load(settings);
    m_avoidedRoads.load(settings);
}
