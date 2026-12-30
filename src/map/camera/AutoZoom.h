#pragma once

#include <QElapsedTimer>
#include <QPointF>
#include <QSize>
#include <optional>

namespace OsmAnd { class IMapRenderer; }

class AutoZoom
{
public:
    void start(OsmAnd::IMapRenderer &renderer, const QSize &size, const QPointF &position, double distance);
    bool advance(OsmAnd::IMapRenderer &renderer);
    void cancel() { m_target.reset(); }

private:
    std::optional<float> m_target;
    QElapsedTimer m_frame;
};
