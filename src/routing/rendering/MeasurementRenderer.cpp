#include <OsmAndCore/QtExtensions.h>

#include "MeasurementRenderer.h"
#include "map/marker-artwork/MarkerArtwork.h"
#include "map/render-support/MapRenderPrimitives.h"

#include <OsmAndCore/Map/VectorLinesCollection.h>
#include <utility>
#include <atomic>

namespace {
class MeasurementPins final : public OsmAnd::MapMarkersCollection {
public:
    bool obtainData(const OsmAnd::IMapDataProvider::Request &request, std::shared_ptr<OsmAnd::IMapDataProvider::Data> &data, std::shared_ptr<OsmAnd::Metric> *metric) override
    {
        if (!MapMarkersCollection::obtainData(request, data, metric)) return false;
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

void MeasurementRenderer::synchronize(const QList<QList<QPointF>> &paths,
                                      const QList<QPointF> &points, int selection)
{
    if (m_paths != paths || m_points != points || m_selection != selection) {
        m_paths = paths;
        m_points = points;
        m_selection = selection;
        m_pending = true;
    }
}

void MeasurementRenderer::update(OsmAnd::IMapRenderer &renderer, qreal scale)
{
    if (!std::exchange(m_pending, false)) {
        if (m_pins && std::static_pointer_cast<MeasurementPins>(m_pins)->uploaded->exchange(false) && ++m_uploadFrames < 8) {
            renderer.forcedFrameInvalidate();
        } else if (std::exchange(m_uploadFrames, 0)) {
            renderer.setUpdateSymbols(true);
        }
        return;
    }
    m_uploadFrames = 0;
    using namespace MapRenderPrimitives;
    removeSymbolsProvider(renderer, m_lines);
    removeSymbolsProvider(renderer, m_pins);
    if (m_points.isEmpty())
        return;

    constexpr auto measureColor = 0xffdc6532;
    m_lines = std::make_shared<OsmAnd::VectorLinesCollection>();
    m_pins = std::make_shared<MeasurementPins>();
    const auto pin = MarkerArtwork::placePin(scale, QColor::fromRgba(measureColor));
    const auto selectedPin = MarkerArtwork::placePin(scale, QColor::fromRgba(0xff9b350d));
    int lineId = 0;
    for (const auto &path : m_paths) {
        if (path.size() >= 2)
            addLine(scale, m_lines, path, measureColor, lineId++, 4, -75000);
    }
    for (int index = 0; index < m_points.size(); ++index) {
        addBottomPin(m_pins, index, m_points.at(index), -195000,
                     index == m_selection ? selectedPin : pin, scale);
    }
    renderer.addSymbolsProvider(m_lines);
    renderer.addSymbolsProvider(m_pins);
}
