#pragma once

#include <QGeoCoordinate>
#include <QList>
#include <QPointF>

namespace RouteStopOrder
{
bool improve(QList<QPointF> &stops, const QGeoCoordinate &resolvedStart, const QPointF &destination);
}
