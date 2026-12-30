#include <OsmAndCore/QtExtensions.h>

#include "map/MapView.h"
#include "location/MapLocation.h"
#include "map/orientation/AutomaticBearingPolicy.h"

#include <QGeoPositionInfo>

#include <limits>
#include <optional>

MapView::Orientation MapView::orientation() const
{
    return m_orientation;
}

void MapView::setOrientation(Orientation orientation)
{
    if (orientation < NorthUp || orientation > ManualRotation || m_orientation == orientation)
        return;
    applyOrientation(orientation, std::nullopt);
}

void MapView::applyOrientation(Orientation orientation, std::optional<float> restoredAzimuth)
{
    ++m_orientationState.orientationRevision;
    const bool changed = m_orientation != orientation;
    m_orientation = orientation;
    m_orientationState.northReset.invalidate();
    m_orientationState.compass.setActive(orientation == CompassDirection || m_orientationState.relativeBearingEnabled);
    if (orientation == NorthUp)
        rotateTo(0);
    else if (orientation == ManualRotation)
        rotateTo(m_orientationState.manualAzimuth);
    else if (orientation == MovementDirection) {
        if (restoredAzimuth)
            rotateTo(*restoredAzimuth);
        else
            followBearing();
    }
    if (changed)
        emit orientationChanged();
}

void MapView::setRelativeBearingEnabled(bool enabled)
{
    if (m_orientationState.relativeBearingEnabled == enabled)
        return;
    m_orientationState.relativeBearingEnabled = enabled;
    m_orientationState.compass.setActive(m_orientation == CompassDirection || enabled);
    if (!m_orientationState.compass.isActive())
        updateCompassHeading(std::numeric_limits<double>::quiet_NaN());
    emit relativeBearingEnabledChanged();
}

void MapView::updateCompassHeading(double heading)
{
    if (!std::isfinite(heading))
        heading = std::numeric_limits<double>::quiet_NaN();
    if ((std::isnan(heading) && std::isnan(m_orientationState.compassHeading)) || heading == m_orientationState.compassHeading)
        return;
    m_orientationState.compassHeading = heading;
    emit compassHeadingChanged();
}

float MapView::azimuth() const
{
    return m_orientationState.azimuth;
}

float MapView::manualAzimuth() const
{
    return m_orientationState.manualAzimuth;
}

void MapView::restoreOrientation(Orientation orientation, float azimuth, float manualAzimuth)
{
    m_orientationState.manualAzimuth = std::isfinite(manualAzimuth) ? manualAzimuth : 0;
    if (orientation < NorthUp || orientation > ManualRotation)
        orientation = NorthUp;
    applyOrientation(orientation, std::isfinite(azimuth) ? azimuth : 0);
}

void MapView::resetRotation()
{
    if (m_orientation == NorthUp)
        return;
    m_orientationState.northReset.start();
    rotateTo(0);
    if (m_orientation == ManualRotation) {
        m_orientationState.manualAzimuth = 0;
        emit orientationChanged();
    }
}

void MapView::cycleOrientation()
{
    switch (m_orientation) {
    case ManualRotation: setOrientation(MovementDirection); break;
    case MovementDirection: setOrientation(CompassDirection); break;
    case CompassDirection: setOrientation(NorthUp); break;
    case NorthUp: setOrientation(ManualRotation); break;
    }
}

bool MapView::automaticRotationAllowed() const
{
    return !m_orientationState.gestureActive && (!m_orientationState.northReset.isValid() || m_orientationState.northReset.hasExpired(1000));
}

void MapView::followBearing()
{
    if (m_orientation != MovementDirection || !m_location || !m_location->following()
        || !automaticRotationAllowed())
        return;
    const auto bearing = m_location->fix().attribute(QGeoPositionInfo::Direction);
    if (AutomaticBearingPolicy::shouldRotate(bearing, m_orientationState.requestedAzimuth, false))
        rotateTo(bearing);
}
