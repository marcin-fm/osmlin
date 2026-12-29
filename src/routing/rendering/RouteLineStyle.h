#pragma once

#include "routing/RouteProvider.h"

#include <QPair>
#include <memory>

namespace OsmAnd { class IMapStyle; }

namespace RouteLineStyle {

QPair<quint32, float> ordinary(const std::shared_ptr<const OsmAnd::IMapStyle> &style, bool night, int zoom,
                             float scale);
QPair<quint32, float> transit(const std::shared_ptr<const OsmAnd::IMapStyle> &style, bool night, int zoom,
                             const RouteProvider::TransitLeg &leg);

}
