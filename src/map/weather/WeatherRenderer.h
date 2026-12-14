#pragma once

#include "weather/WeatherForecast.h"

#include <memory>

namespace OsmAnd {
class IMapRenderer;
class MapObjectsSymbolsProvider;
class ResolvedMapStyle;
}

namespace MapViewPrivate {

class WeatherRenderer
{
public:
    void synchronize(const WeatherForecast::Layer &snapshot);
    void invalidate() { m_pending = true; }
    void reset(OsmAnd::IMapRenderer &renderer);
    void updateIfPending(OsmAnd::IMapRenderer &renderer,
        const std::shared_ptr<const OsmAnd::ResolvedMapStyle> &style, qreal scale,
        float magnifier, float textScale, bool night);

private:
    void clearContours(OsmAnd::IMapRenderer &renderer);
    void clearRaster(OsmAnd::IMapRenderer &renderer);
    void updateContours(OsmAnd::IMapRenderer &renderer,
        const std::shared_ptr<const OsmAnd::ResolvedMapStyle> &style, qreal scale,
        float magnifier, float textScale, bool night);

    WeatherForecast::Layer m_snapshot;
    std::shared_ptr<OsmAnd::MapObjectsSymbolsProvider> m_contourSymbols;
    bool m_pending = false;
};

}
