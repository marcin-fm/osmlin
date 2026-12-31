#pragma once

#include "routing/RoutePlanner.h"

namespace RouteConePolicy {
// A route remains in planning while picking endpoints, calculating, ready,
// failed, or paused. Active guidance is not route planning, even when the
// last calculation state is Ready.
inline bool suppressCompassUp(bool compassUp, bool linked, RoutePlanner::State state, bool guiding)
{
    const bool planning = state != RoutePlanner::Idle && !guiding;
    return compassUp && linked && !planning;
}
}
