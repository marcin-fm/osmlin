#include "NavigationZoom.h"

#include <algorithm>
#include <cmath>
#include <utility>

std::optional<double> NavigationZoom::lookAhead(double speed, Scale scale, std::optional<Maneuver> maneuver)
{
    // AutoZoomBySpeedHelper V2 uses the middle sample of a monotonic speed sequence.
    if (!std::isfinite(speed) || speed < 7 / 3.6)
        return {};
    const auto middle = std::exchange(m_currentSpeed, speed);
    const auto previous = std::exchange(m_previousSpeed, middle);
    if (!std::isfinite(middle))
        return {};
    if (std::isfinite(previous) && (middle > std::max(previous, speed) || middle < std::min(previous, speed)))
        return {};

    double distance = middle * 45 / scale.coefficient;
    if (maneuver && (m_focusedManeuver == maneuver->index || maneuver->distance < distance)) {
        distance = maneuver->distance;
        m_focusedManeuver = maneuver->index;
    } else {
        clearManeuver();
    }
    return std::max(distance, scale.minimumDistance);
}

void NavigationZoom::reset()
{
    *this = {};
}
