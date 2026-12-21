#pragma once

#include "routing/RouteProvider.h"

#include <optional>

namespace TrackReverseDestination {
// Returns a replacement only when the destination follows an ordinary GPX endpoint.
std::optional<QPointF> replacement(const RouteProvider::TrackSelection &selection,
                                   const QPointF &destination);
}
