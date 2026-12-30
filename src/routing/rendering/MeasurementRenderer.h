#pragma once

#include <QList>
#include <QPointF>
#include <memory>

namespace OsmAnd {
class IMapRenderer;
class MapMarkersCollection;
class VectorLinesCollection;
}

// Owned by MapViewRenderer; synchronize is called with the GUI thread blocked.
class MeasurementRenderer
{
public:
    void synchronize(const QList<QList<QPointF>> &paths, const QList<QPointF> &points, int selection);
    void update(OsmAnd::IMapRenderer &renderer, qreal scale);

private:
    QList<QList<QPointF>> m_paths;
    QList<QPointF> m_points;
    int m_selection = -1;
    bool m_pending = false;
    int m_uploadFrames = 0;
    std::shared_ptr<OsmAnd::VectorLinesCollection> m_lines;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_pins;
};
