#pragma once

#include "routing/RouteProvider.h"

namespace NativeRouter {

RouteProvider::Route calculationReply(const std::optional<QByteArray> &reply, bool cancelled);
int serve(int argc, char **argv, const QString &bundle);

RouteProvider::Route measure(const QList<QUrl> &maps, const QList<QPointF> &points, const QString &profile,
                             std::optional<double> distance, const RouteProvider::Options &options,
                             const RouteProvider::WorkerProgress &progress);

RouteProvider::Route calculate(const QList<QUrl> &maps, const QPointF &start, const QPointF &end,
                               const QString &profile, const QList<QPointF> &stops,
                               const RouteProvider::Options &options,
                               const RouteProvider::Options &walkingOptions = {});

std::optional<RouteProvider::Road> road(const QList<QUrl> &maps, const QPointF &point,
                                        const QString &profile, const RouteProvider::WorkerProgress &progress);
RouteProvider::RoadSpeed speed(const QList<QUrl> &maps, const QPointF &point,
                               const QString &profile, const RouteProvider::WorkerProgress &progress);
}
