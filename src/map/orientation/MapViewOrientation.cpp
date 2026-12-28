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
    ++m_orientationRevision;
    const bool changed = m_orientation != orientation;
    m_orientation = orientation;
    m_northReset.invalidate();
    m_compass.setActive(orientation == CompassDirection || m_relativeBearingEnabled);
    if (orientation == NorthUp)
        rotateTo(0);
    else if (orientation == ManualRotation)
        rotateTo(m_manualAzimuth);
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
    if (m_relativeBearingEnabled == enabled)
        return;
    m_relativeBearingEnabled = enabled;
    m_compass.setActive(m_orientation == CompassDirection || enabled);
    if (!m_compass.isActive())
        updateCompassHeading(std::numeric_limits<double>::quiet_NaN());
    emit relativeBearingEnabledChanged();
}

void MapView::updateCompassHeading(double heading)
{
    if (!std::isfinite(heading))
        heading = std::numeric_limits<double>::quiet_NaN();
    if ((std::isnan(heading) && std::isnan(m_compassHeading)) || heading == m_compassHeading)
        return;
    m_compassHeading = heading;
    emit compassHeadingChanged();
}

float MapView::azimuth() const
{
    return m_azimuth;
}

float MapView::manualAzimuth() const
{
    return m_manualAzimuth;
}

void MapView::restoreOrientation(Orientation orientation, float azimuth, float manualAzimuth)
{
    m_manualAzimuth = std::isfinite(manualAzimuth) ? manualAzimuth : 0;
    if (orientation < NorthUp || orientation > ManualRotation)
        orientation = NorthUp;
    applyOrientation(orientation, std::isfinite(azimuth) ? azimuth : 0);
}

void MapView::resetRotation()
{
    if (m_orientation == NorthUp)
        return;
    m_northReset.start();
    rotateTo(0);
    if (m_orientation == ManualRotation) {
        m_manualAzimuth = 0;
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
    return !m_gestureActive && (!m_northReset.isValid() || m_northReset.hasExpired(1000));
}

void MapView::followBearing()
{
    if (m_orientation != MovementDirection || !m_location || !m_location->following()
        || !automaticRotationAllowed())
        return;
    const auto bearing = m_location->fix().attribute(QGeoPositionInfo::Direction);
    if (AutomaticBearingPolicy::shouldRotate(bearing, m_requestedAzimuth, false))
        rotateTo(bearing);
}
