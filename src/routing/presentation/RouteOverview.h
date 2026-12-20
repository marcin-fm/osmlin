#pragma once

#include "routing/RouteProvider.h"
#include "settings/UnitFormatter.h"

namespace RoutePresentation
{
QString summary(const RouteProvider::Route &route, const RouteProvider::TransitItinerary *itinerary,
                UnitFormatter::DistanceUnit unit);
QVariantList steps(const RouteProvider::Route &route, UnitFormatter::DistanceUnit unit);
}
