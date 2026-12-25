#include "map/orientation/AutomaticBearingPolicy.h"

#include <cmath>

namespace
{
    constexpr double BearingChangeThresholdDegrees = 5.0;
}

bool AutomaticBearingPolicy::shouldRotate(double bearing, double requestedAzimuth, bool acceptZeroBearing)
{
    if (!std::isfinite(bearing) || !std::isfinite(requestedAzimuth)
        || (!acceptZeroBearing && bearing == 0))
        return false;

    return std::abs(std::remainder(bearing - requestedAzimuth, 360.0)) > BearingChangeThresholdDegrees;
}
