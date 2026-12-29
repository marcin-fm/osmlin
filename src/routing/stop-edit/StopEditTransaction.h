#pragma once

#include <QList>
#include <QPointF>
#include <QString>
#include <optional>

class QGeoCoordinate;

// Owns the editable copy and the route state against which it was opened.
class StopEditTransaction
{
public:
    struct Snapshot {
        QList<QPointF> stops;
        QPointF start;
        QPointF end;
        QString profile;
        bool destinationSet;
        bool hasStart;
        QList<QPair<QPointF, QString>> stopNames;
    };
    struct SelectedTarget {
        QPointF point;
        QString name;
        bool address;
    };
    struct Delta {
        bool stopsDiffer;
        bool startChanged;
        bool endChanged;
        QList<QPointF> stops;
        std::optional<QPointF> start;
        QPointF end;
        QList<SelectedTarget> selectedTargets;
        QList<QPair<QPointF, QString>> stopNames;
        bool changed() const { return stopsDiffer || startChanged || endChanged; }
    };

    void begin(const Snapshot &snapshot);
    void clear();
    bool active() const { return m_active; }
    bool matches(const Snapshot &current) const;
    Delta delta(const Snapshot &current) const;

    const QList<QPointF> &stops() const { return m_stops; }
    QString stopName(const QPointF &point) const;
    const std::optional<QPointF> &start() const { return m_start; }
    const QPointF &end() const { return m_end; }
    bool destinationSet() const { return m_original.destinationSet; }
    bool insert(const QPointF &point, int position, const QString &name, bool address);
    bool remove(int index);
    bool move(int from, int to);
    bool sortByDistance(const QGeoCoordinate &resolvedStart);
    bool replaceEndpoint(const QPointF &point, bool replaceStart, const QString &name, bool address);

private:
    bool m_active = false;
    Snapshot m_original{{}, {}, {}, {}, false, false};
    QList<QPointF> m_stops;
    std::optional<QPointF> m_start;
    QPointF m_end;
    QList<QPair<QPointF, QString>> m_stopNames;
    QList<QPointF> m_addressStops;
    QString m_endName;
    bool m_endAddress = false;
};
