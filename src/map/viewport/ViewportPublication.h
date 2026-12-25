#pragma once

#include "ViewportBounds.h"

#include <QGeoRectangle>
#include <QPointF>
#include <QSize>

#include <optional>
#include <limits>

namespace ViewportPublication {

struct Snapshot {
    QPointF center;
    float zoom = 0;
    float azimuth = 0;
    QGeoRectangle bounds;
    double metersPerPixel = 0;
};

// Renderer-thread owner of the last viewport state sent to the GUI thread.
class State
{
public:
    template<typename Project>
    std::optional<Snapshot> update(const QPointF &center, float zoom, float azimuth, float elevation,
                                   const QSize &size, double metersPerPixel, int boundsMinimumZoom,
                                   Project project)
    {
        if (center == m_center && zoom == m_zoom && azimuth == m_azimuth
            && elevation == m_elevation && size == m_size
            && qFuzzyCompare(metersPerPixel, m_metersPerPixel)
            && boundsMinimumZoom == m_boundsMinimumZoom)
            return std::nullopt;

        m_center = center;
        m_zoom = zoom;
        m_azimuth = azimuth;
        m_elevation = elevation;
        m_size = size;
        m_metersPerPixel = metersPerPixel;
        m_boundsMinimumZoom = boundsMinimumZoom;
        return Snapshot{center, zoom, azimuth,
            ViewportBounds::calculate(center, zoom, boundsMinimumZoom, size, project), metersPerPixel};
    }

private:
    QPointF m_center;
    float m_zoom = 0;
    float m_azimuth = 0;
    float m_elevation = 90;
    QSize m_size;
    double m_metersPerPixel = 0;
    int m_boundsMinimumZoom = std::numeric_limits<int>::max();
};

} // namespace ViewportPublication
