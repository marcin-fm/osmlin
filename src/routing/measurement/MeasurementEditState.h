#pragma once

#include "routing/RouteProvider.h"

#include <QList>
#include <QPointF>
#include <QString>

#include <functional>
#include <memory>

// Owns the editable measurement and its snapshots. The caller deliberately
// performs cancellation before installing a prepared edit: cancellation emits
// synchronously and may itself edit this state.
class MeasurementEditState
{
public:
    struct SourcePoint;
    struct SourceDocument;
    struct SavedSegment;

    struct Point {
        QPointF location;
        bool startsSegment = false;
        std::shared_ptr<const SourcePoint> source;
        QString profile;
    };

    struct State {
        QList<Point> points;
        int selected = -1;
        QString profile;
        bool startingSegment = false;
        // A gap travels with its preceding point, even when it is last.
        bool trailingGap = false;
        QList<RouteProvider::Route> matchedSegments;
        QList<std::shared_ptr<const SavedSegment>> savedSegments;
        bool skipApproximationWarning = false;
        quint64 serial = 0;
    };

    enum class PointOperation { TrimBefore, TrimAfter, SplitBefore, SplitAfter, JoinSegments, NewSegment };
    enum class ProfileScope { NewPoints, EntireRoute, BeforePoint, AfterPoint, IncomingLeg, OutgoingLeg };

    const State &view() const { return state; }
    bool select(int index);

    using Commit = std::function<void(State)>;
    bool contains(int index) const;
    bool insert(int index, const QPointF &point, bool afterSelectedPoint, const Commit &commit);
    bool append(const QPointF &point, const Commit &commit);
    bool addBefore(int index, const QPointF &point, const Commit &commit);
    bool addAfter(int index, const QPointF &point, const Commit &commit);
    bool movePoint(int index, const QPointF &point, const Commit &commit);
    bool canReorderPoint(int from, int to) const;
    bool reorderPoint(int from, int to, const Commit &commit);
    bool removePoint(int index, const Commit &commit);

    bool startsSegment(int index) const;
    int adjacentBoundary(int index) const;
    bool hasLegAt(int index, bool incoming) const;
    bool canEditPoint(int index, PointOperation operation) const;
    bool editPoint(int index, PointOperation operation, const Commit &commit);
    bool reverse(const std::function<QString(const QString &)> &resolveProfile, const Commit &commit);
    bool setRoutingProfile(const QString &profile, ProfileScope scope, bool restricted,
                           const std::function<QString(const QString &)> &resolveProfile, const Commit &commit);
    bool clear(const Commit &commit);

    bool canUndo() const { return !undoStates.isEmpty(); }
    bool canRedo() const { return !redoStates.isEmpty(); }
    bool modified() const { return state.serial != savedSerial; }
    void markSaved() { savedSerial = state.serial; }
    void installEdit(State next);
    void installLoaded(State next);
    void installRecalculated(const QList<qsizetype> &segments);
    void installApproximation(QList<RouteProvider::Route> &preview, const QString &profile);
    void undo();
    void redo();
    void reset();

    std::shared_ptr<const SourceDocument> source;
    QString sourceName;

private:
    State state;
    void snapshot();
    quint64 nextSerial = 0;
    quint64 savedSerial = 0;
    QList<State> undoStates;
    QList<State> redoStates;
};
