#include "RouteQuickActionTransaction.h"
#include "RouteQuickAction.h"
#include "routing/RoutePlanner.h"

#include <QDateTime>
#include <QGeoCoordinate>
#include <QPointer>

namespace {
// These counters have independent owners and cannot be substituted for one another.
struct ResultAuthority { quint64 revision; };
struct DestinationChoiceAuthority { quint64 revision; };

QGeoCoordinate geoCoordinate(const QPointF &point)
{
    return {point.y(), point.x()};
}
}
bool RouteQuickActionTransaction::applyPoint(const QPointF &point, int action)
{
    auto &p = m_planner;
    using namespace RouteQuickAction;
    const auto state = p.m_state == RoutePlanner::Idle ? RouteQuickAction::State::Idle
        : p.m_state == RoutePlanner::PickStart ? RouteQuickAction::State::PickStart
        : p.m_state == RoutePlanner::PickDestination ? RouteQuickAction::State::PickDestination
                                   : RouteQuickAction::State::Other;
    const Snapshot snapshot{state, geoCoordinate(point).isValid(), p.arrivalPending(),
                            p.followingTrack(), p.m_planning.targets.destinationSet(),
                            !p.m_result.m_route.points.isEmpty(), p.m_calculationLifecycle.scheduler.busy(),
                            p.m_calculationLifecycle.live().guiding(), p.m_calculationLifecycle.live().paused(),
                            p.m_progressSession.latestFix().isValid(), p.publicTransport(),
                            p.m_planning.targets.end(),
                            p.m_result.m_route.points.isEmpty() ? QPointF{} : p.m_result.m_route.points.constLast(),
                            p.stops()};
    const auto decision = RouteQuickAction::point(snapshot, point, action);
    p.m_planning.targets.applyQuickAction(decision, point, action, snapshot.trackEnd, snapshot.stops);
    if (decision.operation == Operation::Reject)
        return false;
    if (decision.operation == Operation::InsertOrdinary)
        return p.insertStop(point, action == 2 ? 2 : 0);
    ++p.m_resultPublication;
    const QPointer<RoutePlanner> alive(&p);
    const ResultAuthority publication{p.m_resultPublication};
    const auto current = [&] {
        return alive && publication.revision == alive->m_resultPublication;
    };
    if (decision.operation == Operation::Retarget) {
        p.m_progressSession.resetStops();
        p.m_planning.targets.retargetStart(decision.start, point, p.m_progressSession.latestFix(),
                                         p.followingTrack() ? &p.m_trackFollowing.approachState() : nullptr);
        emit p.stopsChanged();
        if (!current())
            return true;
        emit p.nextTargetChanged();
        if (!current())
            return true;
        if (decision.start == StartSource::CurrentFix)
            emit p.navigationTargetSelected(point);
        if (!current())
            return true;
        p.saveNavigation();
        if (!current())
            return true;
        p.m_calculationLifecycle.retargetGuidance(p.m_calculationLifecycle.live().paused());
        if (current())
            p.calculate();
        return true;
    }
    if (decision.operation == Operation::BeginFrom || decision.operation == Operation::SetStart) {
        if (decision.operation == Operation::BeginFrom) {
            p.beginFrom(point);
            if (!current())
                return true;
        } else {
            p.m_planning.targets.chooseStart(point);
            if (p.followingTrack())
                p.m_trackFollowing.approachState().replaceStart(QGeoPositionInfo(geoCoordinate(point), QDateTime::currentDateTimeUtc()));
            if (p.m_planning.targets.destinationSet()) {
                p.calculate();
                if (!current())
                    return true;
            } else {
                p.setState(RoutePlanner::PickDestination);
                if (current())
                    emit p.nextTargetChanged();
            }
        }
        return true;
    }
    if (decision.operation == Operation::ChooseDestination) {
        const ResultAuthority resultBeforeChoice{p.m_resultPublication};
        const DestinationChoiceAuthority choiceBeforeChoice{p.m_destinationChoicePublication};
        const QPointer<RoutePlanner> alive(&p);
        p.choosePoint(point);
        // Keep the historical notification after choosePoint's calculation,
        // unless a nested callback replaced or cleared this destination.
        if (alive && alive->m_resultPublication == resultBeforeChoice.revision + 2
            && alive->m_destinationChoicePublication == choiceBeforeChoice.revision + 1
            && alive->m_planning.targets.destinationSet() && alive->m_planning.targets.end() == point)
            emit p.nextTargetChanged();
        return true;
    }
    if (decision.operation == Operation::ReplaceDestination) {
        p.m_planning.targets.chooseEnd(point);
        emit p.navigationTargetSelected(point);
        if (!current())
            return true;
        emit p.nextTargetChanged();
        if (current() && p.m_state != RoutePlanner::PickStart)
            p.calculate();
        return true;
    }
    if (decision.operation == Operation::InsertBeforeStart) {
        emit p.stopsChanged();
        if (!current())
            return true;
        emit p.nextTargetChanged();
        if (!current())
            return true;
        emit p.navigationTargetSelected(point);
        return true;
    }
    if (decision.operation == Operation::InsertTrackOrTransit) {
        emit p.stopsChanged();
        if (!current())
            return true;
        emit p.navigationTargetSelected(point);
        if (current())
            p.calculate();
        return true;
    }
    return false;
}

bool RouteQuickActionTransaction::removeNext()
{
    auto &p = m_planner;
    const auto operation = p.m_planning.targets.removeNext(
        p.m_state == RoutePlanner::Ready, p.hasDestination(), p.m_calculationLifecycle.live().guiding(), p.m_calculationLifecycle.live().paused(),
        p.m_progressSession.latestFix().isValid(), p.m_calculationLifecycle.scheduler.busy(), p.m_progressSession.passed());
    if (operation == RouteQuickAction::Removal::Reject)
        return false;
    ++p.m_resultPublication;
    if (operation == RouteQuickAction::Removal::Arrive) {
        const QPointer<RoutePlanner> alive(&p);
        const ResultAuthority publication{p.m_resultPublication};
        const auto wasGuiding = p.m_calculationLifecycle.live().guiding();
        const auto receipt = wasGuiding ? p.pauseGuidanceTransaction() : std::optional<quint64>(publication.revision);
        if (!alive || !receipt || alive->m_resultPublication != *receipt)
            return true;
        p.setArrivalPending(true);
        return true;
    }
    const QPointer<RoutePlanner> alive(&p);
    const ResultAuthority publication{p.m_resultPublication};
    emit p.stopsChanged();
    if (!alive || alive->m_resultPublication != publication.revision)
        return true;
    if (p.m_planning.targets.resumeAfterRemoval(p.m_calculationLifecycle.live().guiding(),
                                               p.m_calculationLifecycle.live().paused(), p.m_progressSession,
                                               p.followingTrack() ? &p.m_trackFollowing.approachState() : nullptr)) {
        p.saveNavigation();
        p.m_calculationLifecycle.retargetGuidance(p.m_calculationLifecycle.live().paused());
    }
    p.calculate();
    return true;
}
