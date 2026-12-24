#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/routing/TrackTargetTest.h"
#include "routing/RoutePlanner.h"

#include <QPromise>
#include <QtTest>

void MapViewTest::observesQueuedCalculationDuringStopGuidanceReentry()
{
    RoutePlanner planner;
    QPromise<RouteProvider::Route> pending;
    pending.start();
    planner.m_calculation.m_busy = true;
    using Completion = RouteCalculationScheduler::Completion;
    planner.m_calculation.m_completion = Completion::Replace;
    planner.m_calculation.m_worker.setFuture(pending.future());
    bool observedQueued = false;
    bool observedIdle = false;
    bool reentered = false;
    connect(&planner, &RoutePlanner::resumePendingChanged, &planner, [&] {
        if (reentered)
            return;
        reentered = true;
        observedQueued = planner.m_calculation.m_completion == Completion::Replace;
        observedIdle = !planner.m_calculation.m_busy;
        planner.clear();
    });
    RouteProvider::Route result;
    result.error = QStringLiteral("old result");
    pending.addResult(result);
    pending.finish();
    QTRY_VERIFY_WITH_TIMEOUT(reentered, 15000);
    QVERIFY(observedQueued);
    QVERIFY(observedIdle);
    QCOMPARE(planner.m_calculation.m_generation, quint64(1));
    QVERIFY(planner.m_calculation.m_completion != Completion::Replace);
    QTRY_VERIFY_WITH_TIMEOUT(!planner.m_calculation.m_busy, 15000);
}

void MapViewTest::distinguishesPausedAndClearedQueuedCalculations()
{
    for (bool clear : {false, true}) {
        RoutePlanner planner;
        QPromise<RouteProvider::Route> pending;
        pending.start();
        planner.m_calculation.m_busy = true;
        using Completion = RouteCalculationScheduler::Completion;
        planner.m_calculation.m_completion = Completion::Replace;
        planner.m_reroute.m_active = true;
        planner.m_guiding = true;
        planner.m_calculation.m_worker.setFuture(pending.future());
        if (clear)
            planner.clear();
        else
            planner.pauseGuidance();
        QVERIFY(planner.m_calculation.m_completion != Completion::Publish);
        QCOMPARE(planner.m_calculation.m_completion, clear ? Completion::Discard : Completion::Replace);
        RouteProvider::Route result;
        result.error = QStringLiteral("old result");
        pending.addResult(result);
        pending.finish();
        QTRY_VERIFY_WITH_TIMEOUT(!planner.m_calculation.m_busy, 15000);
        QCOMPARE(planner.m_calculation.m_generation, quint64(clear ? 0 : 1));
        if (clear)
            QCOMPARE(planner.state(), RoutePlanner::Idle);
    }
}

void MapViewTest::coalescesRouteCalculationsAndRestartsOnCompletion()
{
    RouteCalculationScheduler scheduler;
    QPromise<RouteProvider::Route> first;
    QPromise<RouteProvider::Route> second;
    first.start();
    second.start();
    int factories = 0;
    int replacements = 0;
    int results = 0;
    connect(&scheduler, &RouteCalculationScheduler::replacementRequested, &scheduler, [&] {
        ++replacements;
        scheduler.request([&] { ++factories; return second.future(); });
    });
    connect(&scheduler, &RouteCalculationScheduler::resultReady, &scheduler,
            [&](const RouteProvider::Route &) { ++results; });
    scheduler.request([&] { ++factories; return first.future(); });
    scheduler.request([&] { ++factories; return second.future(); });
    scheduler.request([&] { ++factories; return second.future(); });
    scheduler.discardCurrent();
    QCOMPARE(factories, 1);
    first.addResult(RouteProvider::Route{});
    first.finish();
    QTRY_COMPARE_WITH_TIMEOUT(replacements, 1, 15000);
    QCOMPARE(factories, 2);
    QVERIFY(scheduler.busy());
    QCOMPARE(results, 0);
    second.addResult(RouteProvider::Route{});
    second.finish();
    QTRY_COMPARE_WITH_TIMEOUT(results, 1, 15000);
    QVERIFY(!scheduler.busy());
}

void TrackTargetTest::arrivalTransactionFollowsSchedulerReplacementAndDiscard()
{
    RouteCalculationScheduler scheduler;
    ArrivalRecalculation arrival;
    QPromise<RouteProvider::Route> first;
    QPromise<RouteProvider::Route> replacement;
    first.start();
    replacement.start();
    QVERIFY(arrival.begin(true, true, true, {}));
    int published = 0;
    connect(&scheduler, &RouteCalculationScheduler::replacementRequested, &scheduler, [&] {
        scheduler.request([&] { return replacement.future(); });
    });
    connect(&scheduler, &RouteCalculationScheduler::resultReady, &scheduler,
            [&](const RouteProvider::Route &result) {
        ++published;
        QCOMPARE(arrival.complete(!result.error.isEmpty()).outcome, ArrivalRecalculation::Outcome::Rollback);
    });
    scheduler.request([&] { return first.future(); });
    scheduler.request([&] { return replacement.future(); });
    RouteProvider::Route failed;
    failed.error = QStringLiteral("failed");
    first.addResult(failed);
    first.finish();
    QTRY_COMPARE_WITH_TIMEOUT(scheduler.generation(), quint64(2), 15000);
    QCOMPARE(published, 0);
    replacement.addResult(failed);
    replacement.finish();
    QTRY_COMPARE_WITH_TIMEOUT(published, 1, 15000);
    QCOMPARE(arrival.complete(true).outcome, ArrivalRecalculation::Outcome::Ordinary);

    QPromise<RouteProvider::Route> discarded;
    discarded.start();
    QVERIFY(arrival.begin(true, true, true, {}));
    scheduler.request([&] { return discarded.future(); });
    arrival.cancel();
    scheduler.cancelPendingAndDiscard();
    discarded.addResult(failed);
    discarded.finish();
    QTRY_VERIFY_WITH_TIMEOUT(!scheduler.busy(), 15000);
    QCOMPARE(published, 1);
    QCOMPARE(arrival.complete(true).outcome, ArrivalRecalculation::Outcome::Ordinary);
}
