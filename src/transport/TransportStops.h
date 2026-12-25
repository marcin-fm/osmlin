#pragma once

#include <QList>
#include <QPointF>
#include <QString>
#include <QStringList>

#include <memory>

namespace OsmAnd
{
class IObfsCollection;
}

namespace TransportStops
{
struct Line {
    QString reference;
    QString type;
    QString colorAttribute;
    QList<QList<QPointF>> paths;
    bool estimated = false;
    QList<QPointF> stopLocations;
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
