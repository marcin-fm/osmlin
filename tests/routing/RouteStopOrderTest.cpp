#include "routing/ordering/RouteStopOrder.h"
#include "routing/stop-edit/StopEditTransaction.h"
#include "routing/stop-edit/RouteTargets.h"
#include "routing/stop-edit/RoutePlanningSession.h"
#include "routing/quick-actions/RouteQuickAction.h"

#include <QtTest>

namespace
{
// The first twelve stops form a local minimum for segment reversals.
const QGeoCoordinate start(0.77, 0.44);
const QList<QPointF> localMinimum{
    {0.36, 0.58}, {0.58, 0.47}, {0.70, 0.46}, {0.61, 0.30},
    {0.26, 0.43}, {0.23, 0.24}, {0.00, 0.34}, {0.06, 0.65},
    {0.21, 0.59}, {0.28, 0.77}, {0.60, 0.89}, {0.81, 0.92}
};
}

class RouteStopOrderTest : public QObject
{
    Q_OBJECT
private slots:
    void roundedTieKeepsCurrentOrder();
    void twelveStopsUseExactFixedEndpointOrdering();
    void thirteenStopLocalMinimumRemainsUnchanged();
    void thirteenStopsRestoreSwappedNeighbors();
    void thirteenReversedStopsImprove();
    void stopEditRejectsEveryStaleSnapshotField();
    void stopEditDeltaPreservesTargetMetadataAndOrder();
    void stopEditClearDiscardsMetadata();
    void stopEditReorderAndRemovalKeepRemainingMetadata();
    void stopEditRejectsInvalidDraftMutationAtomically();
    void quickActionPromotesTrackBeforeLaterRejection();
    void quickActionDuplicateRulesDependOnBranch();
    void quickActionRemovalChecksArrivalBeforeFix();
    void quickActionProducesCompleteTargetEdits();
    void planningSessionKeepsDraftSeparateUntilAccepted();
};

void RouteStopOrderTest::planningSessionKeepsDraftSeparateUntilAccepted()
{
    RoutePlanningSession session;
    session.targets = *RouteTargets::through({{0, 0}, {1, 0}, {3, 0}});
    const auto original = session.targets.snapshot(QStringLiteral("car"), true);
    session.draft.begin(original);
    QCOMPARE(session.insert({2, 0}, 1, QStringLiteral("stop"), false, true),
             RoutePlanningSession::Edit::Draft);
    QCOMPARE(session.targets.allStops(), (QList<QPointF>{{1, 0}}));
    auto stale = original;
    stale.profile = QStringLiteral("bike");
    QVERIFY(!session.acceptDraft(stale));
    QVERIFY(session.draft.active());
    const auto accepted = session.acceptDraft(original);
    QVERIFY(accepted);
    QVERIFY(accepted->stopsDiffer);
    QCOMPARE(accepted->selectedTargets.size(), 1);
    QCOMPARE(accepted->selectedTargets.first().name, QStringLiteral("stop"));
    QCOMPARE(session.targets.allStops(), (QList<QPointF>{{1, 0}, {2, 0}}));
    QVERIFY(!session.draft.active());
}

void RouteStopOrderTest::quickActionProducesCompleteTargetEdits()
{
    using namespace RouteQuickAction;
    Snapshot s{State::Other, true, false, false, true, false, false, true, false,
               true, false, {5, 0}, {}, {{3, 0}}};
    const auto apply = [&](const Decision &decision, QPointF selected, int action) {
        auto targets = *RouteTargets::through({{9, 0}, {0, 0}, {3, 0}, {5, 0}});
        targets.applyQuickAction(decision, selected, action, s.trackEnd, s.stops);
        return targets;
    };
    const auto from = point(s, {1, 0}, 0);
    QCOMPARE(from.start, StartSource::Point);
    QCOMPARE(apply(from, {1, 0}, 0).allStops(), (QList<QPointF>{{3, 0}}));
    QCOMPARE(apply(from, {1, 0}, 0).end(), QPointF(5, 0));
    const auto replace = point(s, {6, 0}, 1);
    QCOMPARE(replace.start, StartSource::CurrentFix);
    QCOMPARE(apply(replace, {6, 0}, 1).allStops(), (QList<QPointF>{{3, 0}}));
    QCOMPARE(apply(replace, {6, 0}, 1).end(), QPointF(6, 0));
    const auto append = point(s, {6, 0}, 2);
    QCOMPARE(apply(append, {6, 0}, 2).allStops(), (QList<QPointF>{{3, 0}, {5, 0}}));
    QCOMPARE(apply(append, {6, 0}, 2).end(), QPointF(6, 0));
    const auto prepend = point(s, {2, 0}, 3);
    QCOMPARE(apply(prepend, {2, 0}, 3).allStops(), (QList<QPointF>{{2, 0}, {3, 0}}));
    QCOMPARE(apply(prepend, {2, 0}, 3).end(), QPointF(5, 0));
    s.guiding = false;
    s.state = State::PickStart;
    const auto beforeStart = point(s, {6, 0}, 2);
    QCOMPARE(beforeStart.operation, Operation::InsertBeforeStart);
    QCOMPARE(apply(beforeStart, {6, 0}, 2).allStops(), (QList<QPointF>{{0, 0}, {3, 0}, {5, 0}}));
    QCOMPARE(apply(beforeStart, {6, 0}, 2).end(), QPointF(6, 0));
    s.state = State::Other;
    s.followingTrack = true;
    const auto track = point(s, {6, 0}, 3);
    QCOMPARE(track.operation, Operation::InsertTrackOrTransit);
    QCOMPARE(apply(track, {6, 0}, 3).allStops(), (QList<QPointF>{{6, 0}, {0, 0}, {3, 0}}));
    s.followingTrack = false;
    QCOMPARE(point(s, {6, 0}, 2).operation, Operation::InsertOrdinary);
    QCOMPARE(apply(point(s, {6, 0}, 2), {6, 0}, 2).allStops(), (QList<QPointF>{{0, 0}, {3, 0}}));
}

void RouteStopOrderTest::quickActionPromotesTrackBeforeLaterRejection()
{
    using namespace RouteQuickAction;
    Snapshot s{State::Other, true, false, true, false, true, false, true, false,
               true, false, {}, {5, 0}, {{3, 0}}};
    auto result = point(s, {3, 0}, 3);
    QVERIFY(result.promoteTrackEnd);
    QCOMPARE(result.operation, Operation::Reject);
    RouteTargets targets;
    targets.applyQuickAction(result, {3, 0}, 3, s.trackEnd, s.stops);
    QVERIFY(targets.destinationSet());
    QCOMPARE(targets.end(), QPointF(5, 0));
    QVERIFY(targets.allStops().isEmpty());
    result = point(s, {5, 0}, 3);
    QVERIFY(!result.promoteTrackEnd);
    QCOMPARE(result.operation, Operation::Reject);
    s.arrivalPending = true;
    result = point(s, {2, 0}, 1);
    QVERIFY(!result.promoteTrackEnd);
    QCOMPARE(result.operation, Operation::Reject);
}

void RouteStopOrderTest::quickActionDuplicateRulesDependOnBranch()
{
    using namespace RouteQuickAction;
    Snapshot s{State::PickStart, true, false, false, true, false, false, false, false,
               false, false, {5, 0}, {}, {{3, 0}}};
    QCOMPARE(point(s, {3, 0}, 3).operation, Operation::Reject);
    QCOMPARE(point(s, {3, 0}, 1).operation, Operation::ReplaceDestination);
    s.state = State::Other;
    QCOMPARE(point(s, {3, 0}, 3).operation, Operation::InsertOrdinary);
    s.publicTransport = true;
    QCOMPARE(point(s, {3, 0}, 3).operation, Operation::Reject);
}

void RouteStopOrderTest::quickActionRemovalChecksArrivalBeforeFix()
{
    using namespace RouteQuickAction;
    QCOMPARE(removeNext(true, true, true, false, false, true, 2, 2).operation, Removal::Arrive);
    QCOMPARE(removeNext(true, true, true, false, false, true, 1, 2).operation, Removal::Reject);
    const auto idle = removeNext(true, true, false, false, false, true, 1, 2);
    QCOMPARE(idle.operation, Removal::Remove);
    QCOMPARE(idle.index, 0);
}

void RouteStopOrderTest::roundedTieKeepsCurrentOrder()
{
    const QPointF destination(0.000005, 0);
    QList<QPointF> stops{{0.0000002, 0}, {0.0000001, 0}};
    const auto original = stops;
    QVERIFY(!RouteStopOrder::improve(stops, QGeoCoordinate(0, 0), destination));
    QCOMPARE(stops, original);
}

void RouteStopOrderTest::twelveStopsUseExactFixedEndpointOrdering()
{
    auto stops = localMinimum;
    QVERIFY(RouteStopOrder::improve(stops, start, {0.98, 0.95}));
    QCOMPARE(stops, (QList<QPointF>{
        {0.28, 0.77}, {0.21, 0.59}, {0.06, 0.65}, {0.00, 0.34},
        {0.23, 0.24}, {0.26, 0.43}, {0.36, 0.58}, {0.58, 0.47},
        {0.61, 0.30}, {0.70, 0.46}, {0.60, 0.89}, {0.81, 0.92}
    }));
}

void RouteStopOrderTest::thirteenStopLocalMinimumRemainsUnchanged()
{
    auto stops = localMinimum;
    stops.append(QPointF(0.98, 0.95));
    const auto original = stops;
    QVERIFY(!RouteStopOrder::improve(stops, start, {0.98, 0.43}));
    QCOMPARE(stops, original);
}

void RouteStopOrderTest::thirteenStopsRestoreSwappedNeighbors()
{
    const QPointF destination(0.98, 0.43);
    auto expected = localMinimum;
    expected.append(QPointF(0.98, 0.95));
    auto stops = expected;
    stops.swapItemsAt(4, 5);

    QVERIFY(RouteStopOrder::improve(stops, start, destination));
    QCOMPARE(stops, expected);
    QVERIFY(!RouteStopOrder::improve(stops, start, destination));
    QCOMPARE(stops, expected);
}

void RouteStopOrderTest::thirteenReversedStopsImprove()
{
    const QPointF destination(14, 0);
    QList<QPointF> stops;
    for (int x = 13; x >= 1; --x)
        stops.append(QPointF(x, 0));
    QVERIFY(RouteStopOrder::improve(stops, QGeoCoordinate(0, 0), destination));
    QCOMPARE(stops, (QList<QPointF>{
        {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}, {7, 0},
        {8, 0}, {9, 0}, {10, 0}, {11, 0}, {12, 0}, {13, 0}
    }));
}

void RouteStopOrderTest::stopEditRejectsEveryStaleSnapshotField()
{
    const StopEditTransaction::Snapshot original{{{2, 0}}, {1, 0}, {3, 0}, "car", true, true};
    StopEditTransaction edit;
    QVERIFY(!edit.active());
    edit.begin(original);
    QVERIFY(edit.active());
    QVERIFY(edit.matches(original));
    auto other = original;
    other.stops.append({4, 0}); QVERIFY(!edit.matches(other)); other = original;
    other.start = {4, 0}; QVERIFY(!edit.matches(other)); other = original;
    other.end = {4, 0}; QVERIFY(!edit.matches(other)); other = original;
    other.profile = "bike"; QVERIFY(!edit.matches(other)); other = original;
    other.destinationSet = false; QVERIFY(!edit.matches(other)); other = original;
    other.hasStart = false; QVERIFY(!edit.matches(other));
    QVERIFY(!edit.delta(original).changed());
    edit.clear();
    QVERIFY(!edit.active());
}

void RouteStopOrderTest::stopEditDeltaPreservesTargetMetadataAndOrder()
{
    const StopEditTransaction::Snapshot original{{{2, 0}}, {1, 0}, {3, 0}, "car", true, true};
    StopEditTransaction edit;
    edit.begin(original);
    edit.replaceEndpoint({4, 0}, false, "First destination", true);
    edit.insert({5, 0}, 2, "Final destination", false);
    edit.insert({6, 0}, 0, "New stop", true);
    const auto delta = edit.delta(original);
    QVERIFY(delta.stopsDiffer);
    QVERIFY(delta.endChanged);
    QVERIFY(!delta.startChanged);
    QCOMPARE(delta.stops, (QList<QPointF>{{6, 0}, {2, 0}, {4, 0}}));
    QCOMPARE(delta.selectedTargets.size(), 3);
    QCOMPARE(delta.selectedTargets[0].point, QPointF(5, 0));
    QCOMPARE(delta.selectedTargets[0].name, QString("Final destination"));
    QVERIFY(!delta.selectedTargets[0].address);
    QCOMPARE(delta.selectedTargets[1].point, QPointF(6, 0));
    QCOMPARE(delta.selectedTargets[1].name, QString("New stop"));
    QVERIFY(delta.selectedTargets[1].address);
    QCOMPARE(delta.selectedTargets[2].point, QPointF(4, 0));
    QCOMPARE(delta.selectedTargets[2].name, QString("First destination"));
    QVERIFY(delta.selectedTargets[2].address);
}

void RouteStopOrderTest::stopEditClearDiscardsMetadata()
{
    const StopEditTransaction::Snapshot original{{}, {1, 0}, {3, 0}, "car", true, false};
    StopEditTransaction edit;
    edit.begin(original);
    edit.insert({2, 0}, 1, "Discarded", true);
    edit.clear();
    edit.begin(original);
    edit.insert({2, 0}, 1, {}, false);
    edit.replaceEndpoint({1, 0}, true, {}, false);
    const auto delta = edit.delta(original);
    QVERIFY(delta.startChanged);
    QCOMPARE(delta.selectedTargets.size(), 1);
    QCOMPARE(delta.selectedTargets[0].point, QPointF(2, 0));
    QVERIFY(delta.selectedTargets[0].name.isEmpty());
    QVERIFY(!delta.selectedTargets[0].address);
}

void RouteStopOrderTest::stopEditReorderAndRemovalKeepRemainingMetadata()
{
    const StopEditTransaction::Snapshot original{{}, {0, 0}, {4, 0}, "car", true, true};
    StopEditTransaction edit;
    edit.begin(original);
    edit.insert({3, 0}, 1, "Third", true);
    edit.insert({1, 0}, 1, "First", false);
    edit.insert({2, 0}, 1, "Second", true);
    edit.move(2, 0);
    QCOMPARE(edit.stops(), (QList<QPointF>{{2, 0}, {3, 0}, {1, 0}}));
    QVERIFY(edit.sortByDistance(QGeoCoordinate(0, 0)));
    QCOMPARE(edit.stops(), (QList<QPointF>{{1, 0}, {2, 0}, {3, 0}}));
    edit.remove(1);
    const auto delta = edit.delta(original);
    QCOMPARE(delta.selectedTargets.size(), 2);
    QCOMPARE(delta.selectedTargets[0].name, QString("First"));
    QVERIFY(!delta.selectedTargets[0].address);
    QCOMPARE(delta.selectedTargets[1].name, QString("Third"));
    QVERIFY(delta.selectedTargets[1].address);
}

void RouteStopOrderTest::stopEditRejectsInvalidDraftMutationAtomically()
{
    const StopEditTransaction::Snapshot original{{{2, 0}}, {1, 0}, {3, 0}, "car", true, true};
    StopEditTransaction edit;
    QVERIFY(!edit.insert({4, 0}, 1, {}, false));
    edit.begin(original);
    const auto unchanged = edit.stops();
    QVERIFY(!edit.insert({4, 0}, -1, {}, false));
    QVERIFY(!edit.insert({4, 0}, 3, {}, false));
    QVERIFY(!edit.insert({2, 0}, 1, QStringLiteral("duplicate"), true));
    QVERIFY(!edit.insert({1, 0}, 1, {}, false));
    QVERIFY(!edit.insert({3, 0}, 1, {}, false));
    QVERIFY(!edit.insert({181, 0}, 1, {}, false));
    QVERIFY(!edit.insert({4, 0}, 3, {}, false));
    QVERIFY(!edit.replaceEndpoint({0, 91}, true, {}, false));
    QVERIFY(!edit.remove(-1));
    QVERIFY(!edit.remove(edit.stops().size()));
    QVERIFY(!edit.move(-1, 0));
    QVERIFY(!edit.move(0, edit.stops().size()));
    QVERIFY(!edit.move(0, 0));
    QCOMPARE(edit.stops(), unchanged);
    QCOMPARE(edit.start(), std::optional<QPointF>{QPointF(1, 0)});
    QCOMPARE(edit.end(), QPointF(3, 0));
    QVERIFY(edit.replaceEndpoint({4, 0}, false, QStringLiteral("New destination"), true));
    QCOMPARE(edit.end(), QPointF(4, 0));

    StopEditTransaction noDestination;
    noDestination.begin({{}, {}, {3, 0}, "car", false, false});
    QVERIFY(!noDestination.insert({2, 0}, 1, {}, false));
    QVERIFY(!noDestination.replaceEndpoint({1, 0}, true, {}, false));
    QVERIFY(noDestination.stops().isEmpty());
}

QTEST_APPLESS_MAIN(RouteStopOrderTest)
#include "RouteStopOrderTest.moc"
