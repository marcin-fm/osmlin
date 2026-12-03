#pragma once

#include "routing/RouteProvider.h"

#include <QStringList>

#include <memory>

namespace OsmAnd
{
class IObfsCollection;
}

namespace TransportStops
{
struct Line {
    RouteProvider::TransitLeg geometry;
    QString name;
    QString stopName;
    bool nearby = false;
    QStringList stopNames;
};

struct Stop {
    QString name;
    QList<Line> lines;
};

Stop find(const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
          quint64 id, const QPointF &location, const QString &language);
}
