#pragma once

#include "routing/RoutePlanner.h"

namespace RouteConePolicy {
// Treat non-guiding route states as planning for the location cone. Failed
// recovery is an approximation; Android has a separate route-planning flag.
inline bool suppressCompassUp(bool compassUp, bool linked, RoutePlanner::State state, bool guiding)
{
    const bool planning = state != RoutePlanner::Idle && !guiding;
    return compassUp && linked && !planning;
}
}
