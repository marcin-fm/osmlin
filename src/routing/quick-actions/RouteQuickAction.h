#pragma once

#include <QList>
#include <QPointF>

// Decisions before any signals are emitted. RoutePlanner owns all mutations
// and deliberately continues to observe live state after synchronous signals.
namespace RouteQuickAction {
enum class State { Idle, PickStart, PickDestination, Other };
enum class Operation {
    Reject, Retarget, BeginFrom, SetStart, ChooseDestination, ReplaceDestination,
    InsertBeforeStart, InsertTrackOrTransit, InsertOrdinary
};
enum class StartSource { Unchanged, Point, CurrentFix };
struct Snapshot {
    State state;
    bool validPoint;
    bool arrivalPending;
    bool followingTrack;
    bool destinationSet;
    bool trackHasPoints;
    bool busy;
    bool guiding;
    bool paused;
    bool validFix;
    bool publicTransport;
    QPointF end;
    QPointF trackEnd;
    QList<QPointF> stops;
    QList<QPointF> allStops;
};
struct Decision {
    bool promoteTrackEnd = false;
    Operation operation = Operation::Reject;
    StartSource start = StartSource::Unchanged;
    bool editTargets = false;
    QPointF end;
    QList<QPointF> stops;
};

Decision point(const Snapshot &snapshot, const QPointF &point, int action);

enum class Removal { Reject, Arrive, Remove };
struct RemovalDecision {
    Removal operation;
    qsizetype index;
};
RemovalDecision removeNext(bool ready, bool hasDestination, bool guiding, bool paused,
                           bool validFix, bool busy, qsizetype passedStops, qsizetype stopCount);
}
