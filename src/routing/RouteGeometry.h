#pragma once

#include "RouteProvider.h"

#include <vector>

struct RouteSegmentResult;

struct RouteProvider::RouteGeometry {
    std::vector<std::shared_ptr<RouteSegmentResult>> segments;
};
