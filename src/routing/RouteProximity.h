#pragma once

#include <QList>
#include <QPointF>
#include <QString>

namespace RouteProximity {
struct Place {
    QString title;
    QString group;
    QPointF location;
    QString description;
    // Index in the selected GPX document, independent of route match order.
    qsizetype occurrence = -1;
};

struct Match {
    Place place;
    qsizetype routeIndex;
    double deviation;
    bool right;
};

QList<Match> find(const QList<QPointF> &route, const QList<Place> &places, double radius);
}
