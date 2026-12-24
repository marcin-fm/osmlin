#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/routing/TrackTargetTest.h"
#include "routing/RoutePlanner.h"

#include <QPromise>
#include <QtTest>

void TrackTargetTest::failedResultChangeDestinationSupersedesPublication()
{
    RoutePlanner planner;
    QPromise<RouteProvider::Route> pending;
    pending.start();
    planner.m_state = RoutePlanner::Calculating;
    planner.m_calculation.request([&] { return pending.future(); });
    int routes = 0;
    int targets = 0;
    connect(&planner, &RoutePlanner::routeChanged, this, [&] { ++routes; });
    connect(&planner, &RoutePlanner::nextTargetChanged, this, [&] { ++targets; });
    connect(&planner, &RoutePlanner::stateChanged, this, [&] {
        if (planner.state() == RoutePlanner::Failed)
            planner.changeDestination();
    });
    RouteProvider::Route failed;
    failed.error = QStringLiteral("failed");
    pending.addResult(failed);
    pending.finish();
    QTRY_COMPARE_WITH_TIMEOUT(planner.state(), RoutePlanner::PickDestination, 15000);
    QCOMPARE(routes, 0);
    QCOMPARE(targets, 0);
}

void TrackTargetTest::quickActionInitializationSupersedesPublication()
{
    RoutePlanner planner;
    QPromise<RouteProvider::Route> pending;
    pending.start();
    planner.m_state = RoutePlanner::Calculating;
    planner.m_guidanceCalculation.retarget(true);
    planner.m_progressSession.latestFix() = QGeoPositionInfo(QGeoCoordinate(1, 2), QDateTime::currentDateTimeUtc());
    planner.m_calculation.request([&] { return pending.future(); });
    int guidanceRoutes = 0;
    bool cleared = false;
    const QGeoPositionInfo replacement(QGeoCoordinate(3, 4), QDateTime::currentDateTimeUtc());
    connect(&planner, &RoutePlanner::guidanceRouteChanged, this, [&] { ++guidanceRoutes; });
    connect(&planner, &RoutePlanner::guidanceChanged, this, [&] {
        if (!cleared && planner.m_guidancePaused) {
            cleared = true;
            planner.clear();
            planner.m_progressSession.latestFix() = replacement;
        }
    });
    pending.addResult(RouteProvider::Route{});
    pending.finish();
    QTRY_VERIFY_WITH_TIMEOUT(cleared, 15000);
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QCOMPARE(guidanceRoutes, 0);
    QCOMPARE(planner.m_progressSession.latestFix(), replacement);
}

void TrackTargetTest::quickActionInitializationDeletionStopsPublication()
{
    for (int boundary = 0; boundary < 3; ++boundary) {
        QPointer<RoutePlanner> planner = new RoutePlanner;
        QPromise<RouteProvider::Route> pending;
        pending.start();
        planner->m_state = RoutePlanner::Calculating;
        planner->m_guidanceCalculation.retarget(true);
        planner->m_progressSession.latestFix() = QGeoPositionInfo(QGeoCoordinate(1, 2), QDateTime::currentDateTimeUtc());
        planner->m_calculation.request([&] { return pending.future(); });
        connect(planner, &RoutePlanner::stopSpeaking, this, [&] {
            if (boundary == 0)
                delete planner.data();
        });
        connect(planner, &RoutePlanner::guidanceChanged, this, [&] {
            if (boundary == 1)
                delete planner.data();
        });
        connect(planner, &RoutePlanner::guidanceRouteChanged, this, [&] {
            if (boundary == 2)
                delete planner.data();
        });
        pending.addResult(RouteProvider::Route{});
        pending.finish();
        QTRY_VERIFY_WITH_TIMEOUT(!planner, 15000);
    }
}

void TrackTargetTest::ordinaryResultStopsAfterDeletion()
{
    for (int boundary = 0; boundary < 4; ++boundary) {
        QPointer<RoutePlanner> planner = new RoutePlanner;
        QPromise<RouteProvider::Route> pending;
        pending.start();
        planner->m_state = RoutePlanner::Calculating;
        planner->m_calculation.request([&] { return pending.future(); });
        int targets = 0;
        connect(planner, &RoutePlanner::stateChanged, this, [&] {
            if (boundary == 0 && planner && planner->state() == RoutePlanner::Ready)
                delete planner.data();
        });
        connect(planner, &RoutePlanner::routeCalculationSucceeded, this, [&] {
            if (boundary == 1)
                delete planner.data();
        });
        connect(planner, &RoutePlanner::nextTargetChanged, this, [&] {
            if (++targets == (boundary == 2 ? 1 : 2) && boundary >= 2)
                delete planner.data();
        });
        pending.addResult(RouteProvider::Route{});
        pending.finish();
        QTRY_VERIFY_WITH_TIMEOUT(!planner, 15000);
    }
}

void TrackTargetTest::ordinaryResultPreservesReplacementIntent()
{
    for (bool failure : {false, true}) {
        for (int boundary = 0; boundary < (failure ? 3 : 4); ++boundary) {
            RoutePlanner planner;
            QPromise<RouteProvider::Route> pending;
            pending.start();
            planner.m_state = RoutePlanner::Calculating;
            planner.m_calculation.request([&] { return pending.future(); });
            bool replaced = false;
            int targets = 0;
            auto replace = [&] {
                if (replaced)
                    return;
                replaced = true;
                planner.clear();
                planner.m_guidanceCalculation.retarget(true);
            };
            connect(&planner, &RoutePlanner::stateChanged, this, [&] {
                if (boundary == 0 && (planner.state() == RoutePlanner::Ready || planner.state() == RoutePlanner::Failed))
                    replace();
            });
            connect(&planner, &RoutePlanner::routeCalculationSucceeded, this, [&] {
                if (!failure && boundary == 1)
                    replace();
            });
            connect(&planner, &RoutePlanner::nextTargetChanged, this, [&] {
                const int targetBoundary = failure ? boundary : boundary - 1;
                if (++targets == targetBoundary && targetBoundary > 0)
                    replace();
            });
            RouteProvider::Route result;
            if (failure)
                result.error = QStringLiteral("failed");
            pending.addResult(result);
            pending.finish();
            QTRY_VERIFY_WITH_TIMEOUT(replaced, 15000);
            QCOMPARE(planner.state(), RoutePlanner::Idle);
            QVERIFY(planner.m_guidanceCalculation.resuming());
            QVERIFY(planner.m_guidanceCalculation.quickAction());
            QVERIFY(planner.m_guidanceCalculation.paused());
            disconnect(&planner, nullptr, this, nullptr);
        }
    }
}

void TrackTargetTest::ordinaryResultNotificationOrder()
{
    for (bool failure : {false, true}) {
        RoutePlanner planner;
        QPromise<RouteProvider::Route> pending;
        pending.start();
        planner.m_state = RoutePlanner::Calculating;
        planner.m_calculation.request([&] { return pending.future(); });
        QStringList events;
        connect(&planner, &RoutePlanner::stateChanged, this, [&] { events << QStringLiteral("state"); });
        connect(&planner, &RoutePlanner::routeCalculationSucceeded, this, [&] { events << QStringLiteral("success"); });
        connect(&planner, &RoutePlanner::routeChanged, this, [&] { events << QStringLiteral("route"); });
        connect(&planner, &RoutePlanner::nextTargetChanged, this, [&] { events << QStringLiteral("target"); });
        RouteProvider::Route result;
        if (failure)
            result.error = QStringLiteral("failed");
        pending.addResult(result);
        pending.finish();
        QTRY_COMPARE_WITH_TIMEOUT(events.size(), failure ? 4 : 5, 15000);
        QCOMPARE(events, failure ? QStringList({"state", "target", "route", "target"})
                                 : QStringList({"state", "success", "target", "route", "target"}));
        disconnect(&planner, nullptr, this, nullptr);
    }
}

void MapViewTest::observesQueuedCalculationDuringStopGuidanceReentry()
{
    {
    RoutePlanner planner;
    QPromise<RouteProvider::Route> pending;
    pending.start();
    planner.m_state = RoutePlanner::Calculating;
    planner.m_calculation.m_busy = true;
    planner.m_calculation.m_worker.setFuture(pending.future());
    int successes = 0;
    bool cleared = false;
    connect(&planner, &RoutePlanner::routeCalculationSucceeded, &planner, [&] { ++successes; });
    connect(&planner, &RoutePlanner::stateChanged, &planner, [&] {
        if (!cleared && planner.state() == RoutePlanner::Ready) {
            cleared = true;
            planner.clear();
        }
    });
    pending.addResult(RouteProvider::Route{});
    pending.finish();
    QTRY_VERIFY_WITH_TIMEOUT(cleared, 15000);
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QCOMPARE(successes, 0);
    }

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
