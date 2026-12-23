#pragma once

#include <QList>
#include <QPointF>

namespace SimulationSpeedPolicy {

QList<double> edgeSpeeds(const QList<QPointF> &points, const QList<double> &edgeTimes,
                         const QList<double> &speedLimits, double fallbackSpeed);

}
