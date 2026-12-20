#pragma once

#include "routing/RouteProvider.h"

namespace OnlineRouteProvider {

RouteProvider::Route calculate(const QPointF &start, const QPointF &end,
                               const QList<QPointF> &stops, const RouteProvider::Options &options,
                               const QList<QUrl> &maps, const QString &profile);

} // namespace OnlineRouteProvider
