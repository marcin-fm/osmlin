#include "routing/calculation/RerouteLifecycle.h"
#include "routing/calculation/RouteCalculationScheduler.h"

#include <QPromise>
#include <QSignalSpy>
#include <QtTest>

class RerouteLifecycleTest : public QObject
{
    Q_OBJECT
private slots:
    void onlyStartsEligibleMeasuredFixes();
    void waitsForBusyScheduler();
    void obsoleteTargetsResetRetry();
    void completedRequestIsGuardedAcrossReentry();
    void cancellationPreservesQueuedReplacement();
};

void RerouteLifecycleTest::onlyStartsEligibleMeasuredFixes()
{
    RouteCalculationScheduler scheduler;
    RerouteLifecycle reroute;
    QVERIFY(!reroute.begin(true, true, true, false, false, false, scheduler));
    QVERIFY(!reroute.begin(false, true, false, false, false, false, scheduler));
    QVERIFY(!reroute.begin(false, false, false, true, true, true, scheduler));
    QVERIFY(reroute.begin(false, false, false, true, true, false, scheduler));
    QVERIFY(!reroute.begin(false, true, true, false, false, false, scheduler));
}

void RerouteLifecycleTest::waitsForBusyScheduler()
{
    RouteCalculationScheduler scheduler;
    RerouteLifecycle reroute;
    QPromise<RouteProvider::Route> pending;
    pending.start();
    scheduler.start([&] { return pending.future(); });
    QVERIFY(!reroute.begin(false, true, true, false, false, false, scheduler));
    pending.addResult({});
    pending.finish();
    QTRY_VERIFY(!scheduler.busy());
    QVERIFY(reroute.begin(false, true, true, false, false, false, scheduler));
}

void RerouteLifecycleTest::obsoleteTargetsResetRetry()
{
    RouteCalculationScheduler scheduler;
    RerouteLifecycle reroute;
    QVERIFY(reroute.begin(false, true, true, false, false, false, scheduler));
    reroute.captureRequest(1);
    auto completed = reroute.complete(1, scheduler.generation());
    QVERIFY(!completed.obsolete);
    QVERIFY(!reroute.begin(false, true, true, false, false, false, scheduler));
    reroute.resetRetry();
    QVERIFY(reroute.begin(false, true, true, false, false, false, scheduler));
    reroute.captureRequest(1);
    completed = reroute.complete(2, scheduler.generation());
    QVERIFY(completed.obsolete);
    QVERIFY(!reroute.mayReport(completed, 2, scheduler.generation()));
    QVERIFY(reroute.begin(false, true, true, false, false, false, scheduler));
}

void RerouteLifecycleTest::completedRequestIsGuardedAcrossReentry()
{
    RouteCalculationScheduler scheduler;
    RerouteLifecycle reroute;
    QVERIFY(reroute.begin(false, true, true, false, false, false, scheduler));
    reroute.captureRequest(3);
    const auto completed = reroute.complete(3, scheduler.generation());
    QVERIFY(reroute.mayReport(completed, 3, scheduler.generation()));
    QVERIFY(!reroute.mayReport(completed, 4, scheduler.generation()));
    QPromise<RouteProvider::Route> replacement;
    replacement.start();
    scheduler.start([&] { return replacement.future(); });
    QVERIFY(!reroute.mayReport(completed, 3, scheduler.generation()));
    replacement.addResult({});
    replacement.finish();
    QTRY_VERIFY(!scheduler.busy());
}

void RerouteLifecycleTest::cancellationPreservesQueuedReplacement()
{
    RouteCalculationScheduler scheduler;
    RerouteLifecycle reroute;
    QPromise<RouteProvider::Route> first;
    QPromise<RouteProvider::Route> second;
    first.start();
    second.start();
    QSignalSpy replacements(&scheduler, &RouteCalculationScheduler::replacementRequested);
    QSignalSpy results(&scheduler, &RouteCalculationScheduler::resultReady);
    QVERIFY(reroute.begin(false, true, true, false, false, false, scheduler));
    scheduler.start([&] { return first.future(); });
    scheduler.request([&] { return second.future(); });
    reroute.cancel(scheduler);
    QVERIFY(!reroute.active());
    first.addResult({});
    first.finish();
    QTRY_COMPARE(replacements.size(), 1);
    QCOMPARE(results.size(), 0);
    second.finish();
}

QTEST_GUILESS_MAIN(RerouteLifecycleTest)
#include "RerouteLifecycleTest.moc"
