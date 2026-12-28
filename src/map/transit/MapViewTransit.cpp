#include "map/MapView.h"
#include "location/MapLocation.h"

#include "routing/RouteProvider.h"
#include "TransitStopLookup.h"

void MapView::showTransitRoute()
{
    const auto *itinerary = m_routePlanner.transitItinerary();
    if (itinerary) {
        clearTransitLine();
        fitTransitLegs(itinerary->legs);
    }
}

void MapView::showTransitLeg(int index)
{
    const auto *itinerary = m_routePlanner.transitItinerary();
    if (!itinerary || index < 0 || index >= itinerary->legs.size())
        return;
    setTransitLine(itinerary->legs.at(index), true);
}

void MapView::lookupTransitStop(const QPointF &location, const QString &id)
{
    m_transitStopLookup->lookup(location, id);
}

bool MapView::transitLineVisible() const
{
    return m_transitLine.has_value();
}

void MapView::showTransitLine(int index)
{
    if (const auto line = m_transitStopLookup->line(index))
        setTransitLine(*line, false);
}

void MapView::setTransitLine(const RouteProvider::TransitLeg &leg, bool isLeg)
{
    const bool wasVisible = transitLineVisible();
    m_transitLine = leg;
    m_transitLineIsLeg = isLeg;
    ++m_routeRevision;
    fitTransitLegs({*m_transitLine});
    update();
    if (!wasVisible)
        emit transitLineVisibleChanged();
}

void MapView::clearTransitLine()
{
    if (m_transitLine) {
        m_transitLine.reset();
        m_transitLineIsLeg = false;
        ++m_routeRevision;
        update();
        emit transitLineVisibleChanged();
    }
}

void MapView::fitTransitLegs(const QList<RouteProvider::TransitLeg> &legs)
{
    m_navigationCamera->stopFollowingTimer();
    QList<QGeoCoordinate> coordinates;
    for (const auto &leg : legs) {
        for (const auto &stop : leg.stopLocations)
            coordinates.append(QGeoCoordinate(stop.y(), stop.x()));
        for (const auto &path : leg.paths) {
            for (const auto &point : path)
                coordinates.append(QGeoCoordinate(point.y(), point.x()));
        }
    }
    const QGeoRectangle bounds(coordinates);
    if (!bounds.isValid())
        return;
    if (m_location)
        m_location->unlink();
    m_inputs.append(Input{Input::FitBounds, {}, 0, 0, bounds});
    update();
}
