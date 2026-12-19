#include <OsmAndCore/QtExtensions.h>

#include "AisRenderer.h"
#include "map/marker-artwork/MarkerArtwork.h"
#include "map/render-support/MapRenderPrimitives.h"

#include <OsmAndCore/Map/MapMarkersCollection.h>
#include <algorithm>
#include <cmath>
#include <utility>

using namespace MapRenderPrimitives;

namespace {
constexpr int projectionLimit = 4000;
constexpr int markerLimit = 1000;
}

void AisRenderer::synchronize(quint64 revision, const AisReceiver *receiver)
{
    if (m_revision == revision)
        return;
    m_revision = revision;
    m_targets = receiver && receiver->enabled() ? receiver->mapTargets() : QList<AisReceiver::MapTarget>();
    m_pending = true;
}

void AisRenderer::update(OsmAnd::IMapRenderer &renderer, int zoom, qreal scale,
                         const QPointF &center, const QSize &size)
{
    const bool visible = zoom >= MinimumZoom && !m_targets.isEmpty();
    if (!std::exchange(m_pending, false) && visible == bool(m_pins)
        && (!visible || (m_center == center && m_zoom == renderer.getZoom()
                         && m_azimuth == renderer.getAzimuth())))
        return;

    if (m_pins) {
        renderer.removeSymbolsProvider(m_pins);
        m_pins.reset();
    }
    m_rendered.clear();
    m_center = center;
    m_zoom = renderer.getZoom();
    m_azimuth = renderer.getAzimuth();
    if (!visible)
        return;

    m_pins = std::make_shared<OsmAnd::MapMarkersCollection>();
    const auto icon = MarkerArtwork::aisPin(scale);
    QList<QPoint> occupied;
    int projected = 0;
    for (const auto &target : std::as_const(m_targets)) {
        if (++projected > projectionLimit || m_rendered.size() >= markerLimit)
            break;
        OsmAnd::PointI pixel;
        if (!renderer.obtainScreenPointFromPosition(
                OsmAnd::Utilities::convertLatLonTo31(pinLocation(target)), pixel)
            || pixel.x < 0 || pixel.y < 0 || pixel.x >= size.width() || pixel.y >= size.height())
            continue;
        const int separation = qRound(36 * scale);
        if (std::any_of(occupied.cbegin(), occupied.cend(), [pixel, separation](const QPoint &p) {
                return std::abs(p.x() - pixel.x) < separation && std::abs(p.y() - pixel.y) < separation;
            }))
            continue;
        occupied.append(QPoint(pixel.x, pixel.y));
        addCenteredPin(m_pins, m_rendered.size(),
            OsmAnd::Utilities::convertLatLonTo31(pinLocation(target)), -190000, icon);
        m_rendered.append(target);
    }
    renderer.addSymbolsProvider(m_pins, true);
}

std::optional<AisReceiver::MapTarget> AisRenderer::targetAt(
    OsmAnd::IMapRenderer &renderer, const OsmAnd::PointI &point, qreal scale) const
{
    const auto *target = m_pins ? nearestPin(renderer, scale, point, m_rendered) : nullptr;
    return target ? std::optional<AisReceiver::MapTarget>(*target) : std::nullopt;
}
