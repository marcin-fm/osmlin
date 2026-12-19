#pragma once

#include "routing/RouteProvider.h"

#include <QByteArray>
#include <QPointF>
#include <QString>
#include <QUrl>

namespace OnlineRouteRequest {

struct Response {
    QByteArray payload;
    QString error;
};

// Owns provider-specific request construction and the synchronous HTTP exchange.
Response fetch(const QPointF &start, const QPointF &end, const QList<QPointF> &stops,
               const RouteProvider::Options &options);

} // namespace OnlineRouteRequest
