#pragma once

#include <QList>
#include <QPointF>
#include <QRect>

class RoutePoiCorridor
{
public:
    RoutePoiCorridor(const QList<QPointF> &route, int radius);

    bool containsTile(int x, int y, int zoom) const;

private:
    QList<QRect> m_rectangles;
};
