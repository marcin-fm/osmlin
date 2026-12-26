#include "routing/RoutePlanner.h"
#include "RecalculationPreferences.h"

#include <QGeoCoordinate>
#include <QSettings>

bool RoutePlanner::offRouteRecalculation() const
{
    return m_recalculationPreferences->offRoute(m_profileTransaction.router());
}

void RoutePlanner::setOffRouteRecalculation(bool enabled)
{
    if (m_recalculationPreferences->setOffRoute(m_profileTransaction.router(), enabled, m_settings))
        emit routingOptionsChanged();
}

bool RoutePlanner::wrongDirectionRecalculation() const
{
    return m_recalculationPreferences->wrongDirection(m_profileTransaction.router());
}

void RoutePlanner::setWrongDirectionRecalculation(bool enabled)
{
    if (m_recalculationPreferences->setWrongDirection(m_profileTransaction.router(), enabled, m_settings))
        emit routingOptionsChanged();
}

double RoutePlanner::routeRecalculationDistance() const
{
    return m_recalculationPreferences->distance(m_profileTransaction.router());
}

void RoutePlanner::setRouteRecalculationDistance(double distance)
{
    if (m_recalculationPreferences->setDistance(m_profileTransaction.router(), distance, m_settings))
        emit routingOptionsChanged();
}

void RoutePlanner::loadRoutingOptions(QSettings &settings)
{
    m_recalculationPreferences->load(settings);
    m_routingOptions.load(settings);
    m_avoidedRoads.load(settings);
}
