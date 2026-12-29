#include <OsmAndCore/QtExtensions.h>

#include "RouteRenderer.h"
#include "RouteLineStyle.h"
#include "map/marker-artwork/MarkerArtwork.h"
#include "map/render-support/MapRenderPrimitives.h"

#include <OsmAndCore/Map/MapStylesCollection.h>
#include <OsmAndCore/Map/VectorLinesCollection.h>
#include <utility>
#include <atomic>

using namespace MapRenderPrimitives;
using namespace MarkerArtwork;

namespace {
class RouteFlags final : public OsmAnd::MapMarkersCollection
{
public:
    bool obtainData(const OsmAnd::IMapDataProvider::Request &request,
                    std::shared_ptr<OsmAnd::IMapDataProvider::Data> &data,
                    std::shared_ptr<OsmAnd::Metric> *metric) override
    {
        if (!MapMarkersCollection::obtainData(request, data, metric))
            return false;
        if (data) {
            const auto keyed = std::static_pointer_cast<OsmAnd::IMapKeyedSymbolsProvider::Data>(data);
            if (const auto group = std::static_pointer_cast<OsmAnd::MapMarker::SymbolsGroup>(keyed->symbolsGroup))
                group->uploadPending = uploaded;
        }
        return true;
    }

    const std::shared_ptr<std::atomic_bool> uploaded = std::make_shared<std::atomic_bool>(false);
};
}

void RouteRenderer::synchronizeEndpoints(const QGeoCoordinate &start, const QGeoCoordinate &destination)
{
    if (m_start == start && m_destination == destination)
        return;
    m_start = start;
    m_destination = destination;
    m_flagsPending = true;
}

void RouteRenderer::updateEndpoints(OsmAnd::IMapRenderer &renderer, qreal scale)
{
    if (!std::exchange(m_flagsPending, false)) {
        if (m_flags && std::static_pointer_cast<RouteFlags>(m_flags)->uploaded->exchange(false)
            && ++m_flagUploadFrames < 8) {
            renderer.forcedFrameInvalidate();
        } else if (std::exchange(m_flagUploadFrames, 0)) {
            renderer.setUpdateSymbols(true);
        }
        return;
    }
    m_flagUploadFrames = 0;
    removeSymbolsProvider(renderer, m_flags);
    if (!m_start.isValid() && !m_destination.isValid())
        return;
    m_flags = std::make_shared<RouteFlags>();
    const auto addFlag = [&](const QGeoCoordinate &point, int id, const QString &path) {
        if (!point.isValid())
            return;
        const QImage flag(path);
        // The red foot of each xxhdpi flag is 6 dp right and 3 dp up from the lower left.
        OsmAnd::MapMarkerBuilder()
            .setMarkerId(id)
            .setPosition(OsmAnd::Utilities::convertLatLonTo31({point.latitude(), point.longitude()}))
            .setBaseOrder(-103000 - id)
            .setPinIcon(symbolImage(flag.scaled(flag.size() * (scale / 3), Qt::IgnoreAspectRatio,
                                                Qt::SmoothTransformation)))
            .setPinIconVerticalAlignment(OsmAnd::MapMarker::Top)
            .setPinIconHorisontalAlignment(OsmAnd::MapMarker::Right)
            .setPinIconOffset({-qRound(6 * scale), qRound(3 * scale)})
            .buildAndAddToCollection(m_flags);
    };
    addFlag(m_start, 0, QStringLiteral(":/qt/qml/Osmlin/map_start_point.png"));
    addFlag(m_destination, 1, QStringLiteral(":/qt/qml/Osmlin/map_target_point.png"));
    renderer.addSymbolsProvider(m_flags, true);
}

void RouteRenderer::synchronize(quint64 revision, const QList<QPointF> &route,
                                const QList<RouteProvider::TransitLeg> &legs)
{
    m_revision = revision;
    m_route = route;
    m_legs = legs;
    m_pending = true;
}

void RouteRenderer::invalidate()
{
    m_flagsPending |= m_start.isValid() || m_destination.isValid();
    m_pending |= !m_route.isEmpty() || !m_legs.isEmpty();
}

void RouteRenderer::update(OsmAnd::IMapRenderer &renderer, int zoom, qreal scale,
                           const std::shared_ptr<const OsmAnd::ResolvedMapStyle> &style, bool night)
{
    if (m_scale != scale) {
        m_scale = scale;
        invalidate();
    }
    updateEndpoints(renderer, scale);
    if (!std::exchange(m_pending, false) && (zoom == m_zoom || (m_route.isEmpty() && m_legs.isEmpty())))
        return;
    m_zoom = zoom;
    removeSymbolsProvider(renderer, m_lines);
    removeSymbolsProvider(renderer, m_stops);
    if (m_route.size() < 2 && m_legs.isEmpty())
        return;

    m_lines = std::make_shared<OsmAnd::VectorLinesCollection>();
    if (m_route.size() >= 2) {
        const auto [color, width] = RouteLineStyle::ordinary(style, night, zoom, scale);
        addLine(scale, m_lines, m_route, color, 0, width, -100000);
    }
    if (!m_legs.isEmpty())
        m_stops = std::make_shared<OsmAnd::MapMarkersCollection>();
    int order = -100000;
    int markerId = 0;
    for (const auto &leg : std::as_const(m_legs)) {
        const auto [color, width] = RouteLineStyle::transit(style, night, zoom, leg);
        for (const auto &path : leg.paths)
            addLine(scale, m_lines, path, color, 0, width, order++, leg.walking());
        if (leg.stopLocations.isEmpty())
            continue;
        const auto endpoint = transitStopIcon(scale, night, color, true);
        const auto intermediate = transitStopIcon(scale, night, color, false);
        for (qsizetype i = 0; i < leg.stopLocations.size(); ++i) {
            const auto &point = leg.stopLocations.at(i);
            const bool terminal = i == 0 || i + 1 == leg.stopLocations.size();
            OsmAnd::MapMarkerBuilder()
                .setMarkerId(markerId++)
                .setPosition(OsmAnd::Utilities::convertLatLonTo31({point.y(), point.x()}))
                .setBaseOrder(terminal ? -102000 : -101500)
                .setPinIcon(terminal ? endpoint : intermediate)
                .setPinIconVerticalAlignment(OsmAnd::MapMarker::CenterVertical)
                .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
                .buildAndAddToCollection(m_stops);
        }
    }
    renderer.addSymbolsProvider(m_lines);
    if (m_stops)
        renderer.addSymbolsProvider(m_stops, true);
}
