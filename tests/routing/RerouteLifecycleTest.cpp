#include "routing/calculation/CalculationLifecycle.h"
#include "routing/native/NativeProcess.h"
#include "routing/calculation/RouteCalculationScheduler.h"

#include <QDateTime>
#include <QPromise>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QtTest>
#include <memory>
#include <csignal>
#include <future>

class RerouteLifecycleTest : public QObject
{
    Q_OBJECT
private slots:
    void rejectsFailedAndCancelledNativeRequests();
    void reapsStalledProvidersBeforeRelease();
    void guidanceCompletionIsOneShot();
    void rolledBackQuickActionReactivates();
    void onlyStartsEligibleMeasuredFixes();
    void waitsForBusyScheduler();
    void obsoleteTargetsResetRetry();
    void completedRequestIsGuardedAcrossReentry();
    void cancellationPreservesQueuedReplacement();
    void rerouteAdmittedDuringReplacementDispatch();
    void clearingDuringReplacementDispatchDiscardsReroute();
    void destructionDuringReplacementDispatch();
    void distinguishesFailureAndInstallation();
    void retainsWhenStopsChangeBeforeDecision();
};

void RerouteLifecycleTest::guidanceCompletionIsOneShot()
{
    CalculationLifecycle lifecycle;
    QVERIFY(!lifecycle.takeGuidanceCompletion(true));
    lifecycle.restoreGuidance(true);
    const auto completion = lifecycle.takeGuidanceCompletion(false);
    QVERIFY(completion);
    QVERIFY(!completion->ready);
    QVERIFY(completion->paused);
    QVERIFY(!completion->quickAction);
    QVERIFY(!lifecycle.takeGuidanceCompletion(true));
}

void RerouteLifecycleTest::rolledBackQuickActionReactivates()
{
    CalculationLifecycle lifecycle;
    lifecycle.retargetGuidance(true);
    lifecycle.rollbackGuidanceArrival();
    QVERIFY(!lifecycle.resumingGuidance());
    QVERIFY(lifecycle.quickActionGuidance());
    QVERIFY(!lifecycle.takeGuidanceCompletion(true));
    lifecycle.guidanceAfterArrival();
    const auto completion = lifecycle.takeGuidanceCompletion(true);
    QVERIFY(completion);
    QVERIFY(completion->ready);
    QVERIFY(completion->quickAction);
    QVERIFY(!completion->paused);
    QVERIFY(!lifecycle.takeGuidanceCompletion(true));
}

void RerouteLifecycleTest::rerouteAdmittedDuringReplacementDispatch()
{
    CalculationLifecycle lifecycle;
    auto &scheduler = lifecycle.scheduler;
    QPromise<RouteProvider::Route> first, reroute, replacement;
    first.start();
    reroute.start();
    replacement.start();
    int input = 1, captured = 0, replacements = 0, results = 0, unexpectedFactories = 0;
    connect(&scheduler, &RouteCalculationScheduler::replacementRequested, &scheduler, [&] {
        ++replacements;
        if (replacements == 1) {
            QVERIFY(!scheduler.busy());
            QVERIFY(lifecycle.reroute.begin(false, true, true, false, false, false, scheduler));
            lifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Reroute,
                [&] { captured = input; return reroute.future(); });
        } else {
            lifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
                [&] { captured = input; return replacement.future(); });
        }
    });
    connect(&scheduler, &RouteCalculationScheduler::resultReady, &scheduler,
            [&](const RouteProvider::Route &) { ++results; });
    lifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
        [&] { return first.future(); });
    lifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
        [&] { ++unexpectedFactories; return replacement.future(); });
    QCOMPARE(unexpectedFactories, 0);
    input = 2;
    RouteProvider::Route stale;
    stale.error = QStringLiteral("stale failure");
    first.addResult(stale);
    first.finish();
    QTRY_COMPARE(replacements, 1);
    QCOMPARE(captured, 2);
    QCOMPARE(scheduler.generation(), quint64(2));
    QCOMPARE(results, 0);
    input = 3;
    reroute.addResult(stale);
    reroute.finish();
    QTRY_COMPARE(replacements, 2);
    QCOMPARE(captured, 3);
    QCOMPARE(scheduler.generation(), quint64(3));
    QCOMPARE(results, 0);
    replacement.addResult({});
    replacement.finish();
    QTRY_COMPARE(results, 1);
}

void RerouteLifecycleTest::destructionDuringReplacementDispatch()
{
    auto lifecycle = std::make_unique<CalculationLifecycle>();
    auto *scheduler = &lifecycle->scheduler;
    QPromise<RouteProvider::Route> first;
    first.start();
    bool destroyed = false;
    connect(scheduler, &RouteCalculationScheduler::replacementRequested, this, [&] {
        lifecycle.reset();
        destroyed = true;
    });
    lifecycle->scheduler.schedule(RouteCalculationScheduler::Request::Replan,
        [&] { return first.future(); });
    lifecycle->scheduler.schedule(RouteCalculationScheduler::Request::Replan,
        [&] { return first.future(); });
    first.addResult({});
    first.finish();
    QTRY_VERIFY(destroyed);
}

void RerouteLifecycleTest::clearingDuringReplacementDispatchDiscardsReroute()
{
    CalculationLifecycle lifecycle;
    auto &scheduler = lifecycle.scheduler;
    QPromise<RouteProvider::Route> first, reroute;
    first.start();
    reroute.start();
    int replacements = 0, results = 0;
    connect(&scheduler, &RouteCalculationScheduler::replacementRequested, &scheduler, [&] {
        ++replacements;
        lifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Reroute,
            [&] { return reroute.future(); });
        lifecycle.reset(false, true, true);
    });
    connect(&scheduler, &RouteCalculationScheduler::resultReady, &scheduler,
            [&](const RouteProvider::Route &) { ++results; });
    lifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
        [&] { return first.future(); });
    lifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
        [&] { return reroute.future(); });
    first.addResult({});
    first.finish();
    QTRY_COMPARE(replacements, 1);
    reroute.addResult({});
    reroute.finish();
    QTRY_VERIFY(!scheduler.busy());
    QCOMPARE(replacements, 1);
    QCOMPARE(results, 0);
    QCOMPARE(scheduler.generation(), quint64(2));
}

void RerouteLifecycleTest::onlyStartsEligibleMeasuredFixes()
{
    CalculationLifecycle lifecycle;
    auto &scheduler = lifecycle.scheduler;
    RerouteLifecycle reroute;
    QVERIFY(!reroute.begin(true, true, true, false, false, false, scheduler));
    QVERIFY(!reroute.begin(false, true, false, false, false, false, scheduler));
    QVERIFY(!reroute.begin(false, false, false, true, true, true, scheduler));
    QVERIFY(reroute.begin(false, false, false, true, true, false, scheduler));
    QVERIFY(!reroute.begin(false, true, true, false, false, false, scheduler));
}

void RerouteLifecycleTest::waitsForBusyScheduler()
{
    CalculationLifecycle lifecycle;
    auto &scheduler = lifecycle.scheduler;
    RerouteLifecycle reroute;
    QPromise<RouteProvider::Route> pending;
    pending.start();
    lifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Reroute,
        [&] { return pending.future(); });
    QVERIFY(!reroute.begin(false, true, true, false, false, false, scheduler));
    bool replaced = false;
    scheduler.schedule(RouteCalculationScheduler::Request::Reroute,
        [&] {
        replaced = true;
        return pending.future();
    });
    pending.addResult({});
    pending.finish();
    QVERIFY(!replaced);
    QCOMPARE(scheduler.generation(), quint64(1));
    QTRY_VERIFY(!scheduler.busy());
    QVERIFY(reroute.begin(false, true, true, false, false, false, scheduler));
}

void RerouteLifecycleTest::obsoleteTargetsResetRetry()
{
    CalculationLifecycle lifecycle;
    auto &scheduler = lifecycle.scheduler;
    RerouteLifecycle reroute;
    QVERIFY(reroute.begin(false, true, true, false, false, false, scheduler));
    reroute.captureRequest(1);
    auto completed = reroute.complete(1, scheduler.generation());
    QVERIFY(completed.outcome != RerouteLifecycle::Completion::Obsolete);
    QVERIFY(!reroute.begin(false, true, true, false, false, false, scheduler));
    reroute.resetRetry();
    QVERIFY(reroute.begin(false, true, true, false, false, false, scheduler));
    reroute.captureRequest(1);
    completed = reroute.complete(2, scheduler.generation());
    QCOMPARE(completed.outcome, RerouteLifecycle::Completion::Obsolete);
    QVERIFY(!reroute.mayReport(completed, 2, scheduler.generation()));
    QVERIFY(reroute.begin(false, true, true, false, false, false, scheduler));
}

void RerouteLifecycleTest::completedRequestIsGuardedAcrossReentry()
{
    CalculationLifecycle lifecycle;
    auto &scheduler = lifecycle.scheduler;
    RerouteLifecycle reroute;
    QVERIFY(reroute.begin(false, true, true, false, false, false, scheduler));
    reroute.captureRequest(3);
    const auto completed = reroute.complete(3, scheduler.generation());
    QVERIFY(reroute.mayReport(completed, 3, scheduler.generation()));
    QVERIFY(!reroute.mayReport(completed, 4, scheduler.generation()));
    QPromise<RouteProvider::Route> replacement;
    replacement.start();
    lifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Reroute,
        [&] { return replacement.future(); });
    QVERIFY(!reroute.mayReport(completed, 3, scheduler.generation()));
    replacement.addResult({});
    replacement.finish();
    QTRY_VERIFY(!scheduler.busy());
}

void RerouteLifecycleTest::distinguishesFailureAndInstallation()
{
    CalculationLifecycle lifecycle;
    auto &scheduler = lifecycle.scheduler;
    RerouteLifecycle reroute;
    QGeoPositionInfo fix({0, 0.0005}, QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::Direction, 270);
    RouteProvider::Route route;
    route.points = {{0, 0}, {0.001, 0}};
    QVERIFY(reroute.begin(false, true, true, false, false, false, scheduler));
    reroute.captureRequest(0);
    auto completion = reroute.complete(0, scheduler.generation());
    QVERIFY(!reroute.needsEmptyRouteError(route));
    reroute.decide(completion, route, fix, 0);
    QCOMPARE(completion.outcome, RerouteLifecycle::Completion::Install);
    QVERIFY(completion.againstMovement);
    QVERIFY(!reroute.active());
    QVERIFY(!reroute.begin(false, true, true, false, false, false, scheduler));

    reroute.resetRetry();
    QVERIFY(reroute.begin(false, true, true, false, false, false, scheduler));
    reroute.captureRequest(0);
    route.error = QStringLiteral("unavailable");
    route.points.clear();
    completion = reroute.complete(0, scheduler.generation());
    QVERIFY(!reroute.needsEmptyRouteError(route));
    reroute.decide(completion, route, fix, 0);
    QCOMPARE(completion.outcome, RerouteLifecycle::Completion::Retain);
    QVERIFY(!completion.againstMovement);

    reroute.resetRetry();
    QVERIFY(reroute.begin(false, true, true, false, false, false, scheduler));
    reroute.captureRequest(0);
    route.error.clear();
    route.points = {{0, 0}};
    completion = reroute.complete(0, scheduler.generation());
    QVERIFY(reroute.needsEmptyRouteError(route));
    route.error = QStringLiteral("empty route");
    reroute.decide(completion, route, fix, 0);
    QCOMPARE(completion.outcome, RerouteLifecycle::Completion::Retain);
    QVERIFY(!completion.againstMovement);

    reroute.resetRetry();
    QVERIFY(reroute.begin(false, true, true, false, false, false, scheduler));
    reroute.captureRequest(0);
    route.error.clear();
    route.points = {{0, 0}, {0.001, 0}};
    fix.setAttribute(QGeoPositionInfo::Direction, 90);
    completion = reroute.complete(0, scheduler.generation());
    reroute.decide(completion, route, fix, 0);
    QCOMPARE(completion.outcome, RerouteLifecycle::Completion::Install);
    QVERIFY(!completion.againstMovement);
}

void RerouteLifecycleTest::retainsWhenStopsChangeBeforeDecision()
{
    CalculationLifecycle lifecycle;
    auto &scheduler = lifecycle.scheduler;
    RerouteLifecycle reroute;
    QVERIFY(reroute.begin(false, true, true, false, false, false, scheduler));
    reroute.captureRequest(1);
    auto completion = reroute.complete(1, scheduler.generation());
    RouteProvider::Route route;
    route.points = {{0, 0}, {0.001, 0}};
    reroute.decide(completion, route, {}, 2);
    QCOMPARE(completion.outcome, RerouteLifecycle::Completion::Retain);
    QVERIFY(!reroute.mayReport(completion, 2, scheduler.generation()));
}

void RerouteLifecycleTest::cancellationPreservesQueuedReplacement()
{
    CalculationLifecycle lifecycle;
    auto &scheduler = lifecycle.scheduler;
    RerouteLifecycle reroute;
    QPromise<RouteProvider::Route> first;
    QPromise<RouteProvider::Route> second;
    first.start();
    second.start();
    QSignalSpy replacements(&scheduler, &RouteCalculationScheduler::replacementRequested);
    QSignalSpy results(&scheduler, &RouteCalculationScheduler::resultReady);
    QVERIFY(reroute.begin(false, true, true, false, false, false, scheduler));
    lifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Reroute,
        [&] { return first.future(); });
    lifecycle.scheduler.schedule(RouteCalculationScheduler::Request::Replan,
        [&] { return second.future(); });
    reroute.cancel(scheduler);
    QVERIFY(!reroute.active());
    first.addResult({});
    first.finish();
    QTRY_COMPARE(replacements.size(), 1);
    QCOMPARE(results.size(), 0);
    second.finish();
}

void RerouteLifecycleTest::reapsStalledProvidersBeforeRelease()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    std::atomic_bool cancelled{false};
    auto start = [&](const QString &name) {
        return std::async(std::launch::async, [&, path = directory.filePath(name)] {
            return NativeProcess::run({QStringLiteral("--stall"), path},
                                      QByteArray(2 * 1024 * 1024, 'x'), cancelled);
        });
    };
    auto first = start(QStringLiteral("first"));
    auto second = start(QStringLiteral("second"));
    const auto cancel = qScopeGuard([&] { cancelled = true; });
    const auto pid = [&](const QString &name) {
        QFile file(directory.filePath(name));
        return file.open(QIODevice::ReadOnly) ? file.readAll().toInt() : 0;
    };
    QTRY_VERIFY(pid(QStringLiteral("first")) > 0 && pid(QStringLiteral("second")) > 0);
    QElapsedTimer elapsed;
    elapsed.start();
    cancelled = true;
    QVERIFY(!first.get());
    QVERIFY(!second.get());
    QVERIFY(elapsed.elapsed() < NativeProcess::shutdownBudgetMs);
    for (const auto &name : {QStringLiteral("first"), QStringLiteral("second")}) {
        const auto child = pid(name);
        QVERIFY(child > 0);
        const auto status = ::kill(child, 0);
        const auto error = errno;
        QCOMPARE(status, -1);
        QCOMPARE(error, ESRCH);
    }
}

void RerouteLifecycleTest::rejectsFailedAndCancelledNativeRequests()
{
    std::atomic_bool cancelled{true};
    const QByteArray data(1024 * 1024, 'x');
    const QStringList echo{QStringLiteral("--echo")};
    QVERIFY(!NativeProcess::run(echo, data, cancelled));
    cancelled = false;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(!NativeProcess::run(echo, {}, cancelled, directory.filePath(QStringLiteral("absent"))));
    QVERIFY(!NativeProcess::run({QStringLiteral("--nonreader")}, QByteArray(4 * 1024 * 1024, 'x'), cancelled));
    const auto reply = NativeProcess::run(echo, data, cancelled);
    QVERIFY(reply);
    QCOMPARE(*reply, data);
    std::atomic<float> fraction{0};
    const auto progressReply = [&](const char *hex) {
        return NativeProcess::run(echo, QByteArray::fromHex(hex), cancelled, {}, &fraction);
    };
    const auto payload = progressReply("003264ff65ff");
    QVERIFY(payload);
    QCOMPARE(*payload, QByteArray::fromHex("65ff"));
    QCOMPARE(fraction.load(), 1.f);
    QVERIFY(!progressReply("3265ff00"));
    QCOMPARE(fraction.load(), 0.5f);
    QVERIFY(!progressReply("64"));
    QVERIFY(!NativeProcess::run({QStringLiteral("--fail")}, data, cancelled));
    QVERIFY(!NativeProcess::run({QStringLiteral("--crash")}, {}, cancelled));
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc == 2 && app.arguments().at(1) == QStringLiteral("--nonreader"))
        return 0;
    if (argc == 2 && app.arguments().at(1) == QStringLiteral("--echo")) {
        QFile input, output;
        if (!input.open(stdin, QIODevice::ReadOnly) || !output.open(stdout, QIODevice::WriteOnly))
            return 1;
        const auto bytes = input.readAll();
        return output.write(bytes) == bytes.size() && output.flush() ? 0 : 1;
    }
    if (argc == 2 && app.arguments().at(1) == QStringLiteral("--fail"))
        return 2;
    if (argc == 2 && app.arguments().at(1) == QStringLiteral("--crash"))
        std::raise(SIGKILL);
    if (argc == 3 && app.arguments().at(1) == QStringLiteral("--stall")) {
        std::signal(SIGTERM, SIG_IGN);
        QFile file(app.arguments().at(2));
        if (!file.open(QIODevice::WriteOnly))
            return 1;
        file.write(QByteArray::number(app.applicationPid()));
        file.close();
        QTimer::singleShot(15000, &app, &QCoreApplication::quit);
        return app.exec();
    }
    RerouteLifecycleTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "RerouteLifecycleTest.moc"
