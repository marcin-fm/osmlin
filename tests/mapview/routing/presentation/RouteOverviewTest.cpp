#include "RouteOverviewTest.h"
#include "routing/presentation/NavigationPresentation.h"
#include "routing/presentation/RouteOverview.h"

#include <QLocale>
#include <QScopeGuard>
#include <QtTest>

void RouteOverviewTest::formatsStopAndDestinationTimes()
{
    const auto previousLocale = QLocale();
    QLocale::setDefault(QLocale::c());
    const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
    const NavigationPresentation::Preferences preferences{
        [] { return UnitFormatter::KilometersPerHour; },
        [] { return UnitFormatter::KilometersMeters; },
        [] { return 0.; }, [] { return false; }, [] { return false; }};
    RouteProvider::Route route;
    route.stopIndices = {1};
    RouteProgress::Update progress;
    progress.spokenStep = 0;
    const auto display = [&] {
        return NavigationPresentation::build(route, progress, {}, true, false, false, preferences);
    };
    progress.secondsToStop = 0.49;
    progress.remainingSeconds = 0;
    auto values = display();
    QVERIFY(!values.contains("intermediateArrival"));
    QVERIFY(!values.contains("intermediateTimeLeft"));
    QVERIFY(!values.contains("arrival"));
    QVERIFY(!values.contains("timeLeft"));

    progress.secondsToStop = 0.5;
    progress.remainingSeconds = 3599.49;
    values = display();
    QCOMPARE(values.value("intermediateTimeLeft").toString(), QStringLiteral("1 min"));
    QCOMPARE(values.value("timeLeft").toString(), QStringLiteral("59 min"));
    QVERIFY(!values.value("intermediateArrival").toString().isEmpty());
    QVERIFY(!values.value("arrival").toString().isEmpty());

    progress.secondsToStop = 3599.5;
    progress.remainingSeconds = 7321;
    values = display();
    QCOMPARE(values.value("intermediateTimeLeft").toString(), QStringLiteral("1 h 0 min"));
    QCOMPARE(values.value("timeLeft").toString(), QStringLiteral("2 h 2 min"));
    progress.passedStops = 1;
    values = display();
    QVERIFY(!values.contains("intermediateArrival"));
    QVERIFY(!values.contains("intermediateTimeLeft"));
    QCOMPARE(values.value("timeLeft").toString(), QStringLiteral("2 h 2 min"));
}

void RouteOverviewTest::presentsGuidanceText()
{
    const auto previousLocale = QLocale();
    QLocale::setDefault(QLocale::c());
    const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
    RouteProgress::Update progress;
    progress.arrived = true;
    progress.offRoute = true;
    QCOMPARE(NavigationPresentation::guidanceText(progress, true, false, UnitFormatter::KilometersMeters),
             QStringLiteral("You have arrived."));

    progress.arrived = false;
    QCOMPARE(NavigationPresentation::guidanceText(progress, true, false, UnitFormatter::KilometersMeters),
             QStringLiteral("Recalculating route…"));

    progress.turnAround = true;
    QCOMPARE(NavigationPresentation::guidanceText(progress, false, false, UnitFormatter::KilometersMeters),
             QStringLiteral("Make a U-turn when possible."));
    QCOMPARE(NavigationPresentation::guidanceText(progress, false, true, UnitFormatter::KilometersMeters),
             QStringLiteral("Off route"));

    progress.offRoute = false;
    progress.turnAround = false;
    progress.remaining = 1250;
    QCOMPARE(NavigationPresentation::guidanceText(progress, false, false, UnitFormatter::MilesFeet),
             QStringLiteral("Destination in 0.78 mi"));

    progress.instruction = QStringLiteral("Turn left");
    progress.nextTurn = 100;
    QCOMPARE(NavigationPresentation::guidanceText(progress, false, false, UnitFormatter::MilesFeet),
             QStringLiteral("Turn left in 328 ft · 0.78 mi remaining"));
}

void RouteOverviewTest::resetsGuidanceAndNavigationState()
{
    NavigationPresentation::State state;
    QVERIFY(state.advanceEdge(4));
    QVERIFY(!state.advanceEdge(2));
    QCOMPARE(state.edge(), 4);
    QVERIFY(state.setGuidance(QStringLiteral("Arrived")));
    QVERIFY(!state.setGuidance(QStringLiteral("Arrived")));
    QVERIFY(state.setGuidance(QStringLiteral("Arrived"), true));
    QVERIFY(state.setGuidance(QStringLiteral("Arrived"), true));
    QVERIFY(state.setNavigation({{"remaining", 12}}));
    QVERIFY(!state.setNavigation({{"remaining", 12}}));
    const auto residual = state.reset(false);
    QVERIFY(residual.guidance);
    QVERIFY(residual.edge);
    QVERIFY(residual.navigation);
    QCOMPARE(state.edge(), -1);
    QVERIFY(state.guidance().isEmpty());
    QVERIFY(state.navigation().isEmpty());
    QVERIFY(state.setEdge(3));
    QVERIFY(state.setNavigation({{"remaining", 12}}));
    const auto inactive = state.reset(false);
    QVERIFY(!inactive.guidance);
    QVERIFY(!inactive.edge);
    QVERIFY(!inactive.navigation);
    QCOMPARE(state.edge(), 3);
    QVERIFY(!state.navigation().isEmpty());
    const auto active = state.reset(true);
    QVERIFY(active.guidance);
    QVERIFY(active.edge);
    QVERIFY(active.navigation);
}

void RouteOverviewTest::presentsRouteStepEdgeTimes()
{
    const auto previousLocale = QLocale();
    QLocale::setDefault(QLocale::c());
    const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
    RouteProvider::Route route;
    route.edgeTimes = {10, 20, 61};
    route.steps = {{{1, 2}, QStringLiteral("Start"), 100, -3},
                   {{3, 4}, QStringLiteral("Back"), 0, 2},
                   {{5, 6}, QStringLiteral("Forward"), 0, 1},
                   {{7, 8}, QStringLiteral("End"), 0, 50}};

    const auto steps = RoutePresentation::steps(route, UnitFormatter::KilometersMeters);
    QCOMPARE(steps.size(), 4);
    QCOMPARE(steps.at(0).toMap().value(QStringLiteral("duration")).toDouble(), 30.0);
    QCOMPARE(steps.at(0).toMap().value(QStringLiteral("description")).toString(), QStringLiteral("100 m · 30 sec"));
    QCOMPARE(steps.at(0).toMap().value(QStringLiteral("caption")).toString(), QStringLiteral("Start · 30 sec"));
    QCOMPARE(steps.at(0).toMap().value(QStringLiteral("location")).toPointF(), QPointF(1, 2));
    QCOMPARE(steps.at(1).toMap().value(QStringLiteral("duration")).toDouble(), 0.0);
    QCOMPARE(steps.at(1).toMap().value(QStringLiteral("description")).toString(), QStringLiteral("0 sec"));
    QCOMPARE(steps.at(2).toMap().value(QStringLiteral("duration")).toDouble(), 81.0);
    QCOMPARE(steps.at(2).toMap().value(QStringLiteral("description")).toString(), QStringLiteral("1 min"));
    QCOMPARE(steps.at(3).toMap().value(QStringLiteral("duration")).toDouble(), 0.0);

    route.edgeTimes.clear();
    QCOMPARE(RoutePresentation::steps(route, UnitFormatter::MilesFeet).first().toMap()
                 .value(QStringLiteral("description")).toString(), QStringLiteral("328 ft · 0 sec"));
}

void RouteOverviewTest::presentsRouteSummary()
{
    const auto previousLocale = QLocale();
    QLocale::setDefault(QLocale::c());
    const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
    RouteProvider::Route route;
    route.distance = 1000;
    route.duration = 3660;
    QVERIFY(RoutePresentation::summary(route, nullptr, UnitFormatter::KilometersMeters).isEmpty());
    route.points = {{0, 0}};
    QCOMPARE(RoutePresentation::summary(route, nullptr, UnitFormatter::KilometersMeters),
             QStringLiteral("1.00 km · 1 h 1 min"));
    QCOMPARE(RoutePresentation::summary(route, nullptr, UnitFormatter::MilesFeet),
             QStringLiteral("0.62 mi · 1 h 1 min"));
    RouteProvider::TransitItinerary itinerary;
    itinerary.duration = 120;
    itinerary.walkingDistance = 100;
    itinerary.transfers = 2;
    route.points.clear();
    QCOMPARE(RoutePresentation::summary(route, &itinerary, UnitFormatter::MilesFeet),
             QStringLiteral("2 min · 328 ft walking · 2 transfer(s)"));
}
