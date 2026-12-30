#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Utilities.h>

#include "map/MapView.h"
#include "desktop/GeoLink.h"
#include "location/MapLocation.h"
#include "places/MapMarkers.h"

#include <QClipboard>
#include <QGuiApplication>
#include <algorithm>
#include <cmath>

namespace {
constexpr int baseTileSize = 256;
}

void MapView::avoidRoadAtPlace(const QPointF &location)
{
    const double tileY = std::ldexp(double(OsmAnd::Utilities::get31TileNumberY(location.y())), -31);
    const double zoomScale = std::exp2(m_zoom);
    const double metersPerPixel = OsmAnd::Utilities::getMetersPerTileUnit(
        m_zoom, tileY * zoomScale, baseTileSize);
    m_routePlanner.avoidRoad(location, 32 * metersPerPixel);
}

void MapView::chooseRoutePoint(const QPointF &pixel)
{
    m_inputs.append(Input{Input::PickRoutePoint, pixel});
    update();
}

void MapView::selectMapPoint(const QPointF &pixel)
{
    m_inputs.append(Input{Input::PickMapPoint, pixel});
    update();
}

void MapView::showPlace(const QPointF &location)
{
    showLinkedPlace(location, 0);
}

void MapView::showLinkedPlace(const QPointF &location, int zoom)
{
    m_navigationCamera->stopFollowingTimer();
    if (m_location)
        m_location->unlink();
    m_inputs.append(Input{Input::ShowPlace,
        {location.x(), std::clamp(location.y(), -85.05112878, 85.05112878)}, qreal(qBound(0, zoom, 31))});
    update();
}

void MapView::revealPlace(const QPointF &location, const QRectF &safeRect)
{
    Input input{Input::RevealPlace, location};
    input.safeRect = safeRect;
    m_inputs.append(input);
    update();
}

void MapView::showRouteManeuver(const QPointF &location, const QString &caption)
{
    m_navigationCamera->stopFollowingTimer();
    if (m_location)
        m_location->unlink();
    Input input{Input::ShowManeuver,
        {location.x(), std::clamp(location.y(), -85.05112878, 85.05112878)}};
    input.caption = caption;
    m_inputs.append(input);
    update();
}

void MapView::clearSelectedPlace()
{
    m_inputs.append(Input{Input::HidePlace, {}});
    update();
}

void MapView::copyCoordinates(const QPointF &location, const QString &formatted)
{
    QGuiApplication::clipboard()->setText(!formatted.isEmpty() ? formatted : QStringLiteral("%1, %2")
        .arg(location.y(), 0, 'f', 6).arg(location.x(), 0, 'f', 6));
}

void MapView::routeToPlace(const QPointF &location, const QString &name, bool address)
{
    m_routePlanner.beginTo(location, m_location ? m_location->fix() : QGeoPositionInfo(), name, address);
}

bool MapView::openNavigationLink(const QUrl &url)
{
    const auto link = NavigationLink::parse(url);
    if (!link)
        return false;
    m_routePlanner.beginLinkedRoute(*link, m_location ? m_location->fix() : QGeoPositionInfo());
    if (!link->start.isValid() && m_routePlanner.state() == RoutePlanner::PickStart && m_location)
        m_location->startUpdates();
    return true;
}

void MapView::sortRouteStopsByDistance()
{
    m_routePlanner.sortStopsByDistance(m_location ? m_location->fix().coordinate() : QGeoCoordinate());
}

QString MapView::routeThroughMarkers(const QList<int> &rows, bool fromLocation, bool roundTrip)
{
    return routeThroughMarkersResult(rows, fromLocation, roundTrip).value(QStringLiteral("error")).toString();
}

QVariantMap MapView::routeThroughMarkersResult(const QList<int> &rows, bool fromLocation, bool roundTrip)
{
    if (m_openedMaps.isEmpty())
        return {{QStringLiteral("error"), tr("Open an offline map with routing data.")}};
    auto points = m_markers ? m_markers->selectedActiveLocations(rows) : QList<QPointF>();
    if (points.isEmpty())
        return {{QStringLiteral("error"), tr("Select at least one active marker.")}};
    if (fromLocation) {
        if (m_location)
            m_location->startUpdates();
        const auto fix = m_location ? m_location->fix() : QGeoPositionInfo();
        if (!fix.isValid()) {
            return {{QStringLiteral("error"), m_location && !m_location->message().isEmpty()
                ? m_location->message() : tr("Your location is unavailable.")},
                {QStringLiteral("waiting"), m_location && m_location->waiting()}};
        }
        points.prepend({fix.coordinate().longitude(), fix.coordinate().latitude()});
    }
    if (roundTrip && points.size() > 1)
        points.append(points.constFirst());
    if (!m_routePlanner.beginThrough(points))
        return {{QStringLiteral("error"), tr("Select two different locations to plan a route.")}};
    return {};
}
