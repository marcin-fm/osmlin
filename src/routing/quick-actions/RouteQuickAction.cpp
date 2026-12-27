#include "RouteQuickAction.h"

namespace RouteQuickAction {
Decision point(const Snapshot &s, const QPointF &point, int action)
{
    Decision result;
    if (!s.validPoint || action < 0 || action > 3 || s.arrivalPending)
        return result;

    auto destinationSet = s.destinationSet;
    auto end = s.end;
    if (s.followingTrack && !destinationSet) {
        if (!s.trackHasPoints || s.busy || ((s.guiding || s.paused) && !s.validFix)
            || (action > 1 && point == s.trackEnd))
            return result;
        result.promoteTrackEnd = true;
        destinationSet = true;
        end = s.trackEnd;
    }

    if (s.guiding || s.paused) {
        if (!destinationSet || !s.validFix || s.busy
            || (action > 1 && (point == end || s.stops.contains(point))))
            return result;
        result.operation = Operation::Retarget;
    } else if (action == 0) {
        result.operation = s.state == State::Idle ? Operation::BeginFrom : Operation::SetStart;
    } else if (!destinationSet) {
        if (s.state == State::PickDestination)
            result.operation = Operation::ChooseDestination;
    } else if (action == 1) {
        result.operation = Operation::ReplaceDestination;
    } else if (s.state == State::PickStart) {
        if (point != end && !s.stops.contains(point))
            result.operation = Operation::InsertBeforeStart;
    } else if (s.followingTrack || s.publicTransport) {
        if (point != end && !s.stops.contains(point))
            result.operation = Operation::InsertTrackOrTransit;
    } else {
        // insertStop owns draft-specific validation and its observable effects.
        result.operation = Operation::InsertOrdinary;
    }
    if (result.operation == Operation::Retarget)
        result.start = action == 0 ? StartSource::Point : StartSource::CurrentFix;
    return result;
}

RemovalDecision removeNext(bool ready, bool hasDestination, bool guiding, bool paused,
                           bool validFix, bool busy, qsizetype passedStops, qsizetype stopCount)
{
    if (!ready || !hasDestination)
        return {Removal::Reject, 0};
    const auto index = guiding || paused ? passedStops : 0;
    if (index >= stopCount)
        return {Removal::Arrive, index};
    if ((guiding || paused) && (!validFix || busy))
        return {Removal::Reject, index};
    return {Removal::Remove, index};
}
}
