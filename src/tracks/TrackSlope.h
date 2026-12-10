#pragma once

#include <QList>
#include <QPointF>
#include <atomic>
#include <optional>

// Android's slope calculation on a track's displayed points. Run off the GUI
// and render threads. Correction is limited to 64 candidate visits per point
// on average. If that budget is exhausted, no slope is returned and the
// caller displays the track's solid color rather than an approximate slope.
namespace TrackSlope {
std::optional<QList<double>> calculate(const QList<QPointF> &points,
                                       const QList<double> &elevations,
                                       const std::atomic_bool &cancelled);
}
