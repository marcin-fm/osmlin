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
};

struct Match {
    Place place;
    qsizetype routeIndex;
    double deviation;
    bool right;
};

QList<Match> find(const QList<QPointF> &route, const QList<Place> &places, double radius);
}
