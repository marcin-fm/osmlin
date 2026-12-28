#pragma once

#include "routing/RouteProvider.h"

namespace NativeRouter {

int serve(int argc, char **argv, const QString &bundle);

std::optional<RouteProvider::Road> road(const QList<QUrl> &maps, const QPointF &point,
                                        const QString &profile, const RouteProvider::WorkerProgress &progress);
RouteProvider::RoadSpeed speed(const QList<QUrl> &maps, const QPointF &point,
                               const QString &profile, const RouteProvider::WorkerProgress &progress);
}
