#pragma once

#include "routing/RouteProvider.h"

namespace OnlineRouteDecoder {

RouteProvider::Route decode(const QByteArray &payload, const QString &provider,
                            const QList<QPointF> &stops, const QList<QPointF> &waypoints);

}
