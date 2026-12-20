#pragma once

#include "../RouteProvider.h"

class RoutingConfigurationBuilder;

// The caller holds the routing registry lock and keeps maps and profiles alive.
namespace TransitItineraryRouter {
RouteProvider::Route calculate(RoutingConfigurationBuilder &profiles, const QPointF &start, const QPointF &end,
                               const RouteProvider::Options &options, const RouteProvider::Options &walkingOptions);
}
