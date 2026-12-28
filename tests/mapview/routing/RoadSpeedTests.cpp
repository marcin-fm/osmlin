#include "MapViewTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "PositionedOptionTouch.h"
#include "fixtures/MapDownloadFixtures.h"
#include "map/MapView.h"
#include "location/MapLocation.h"
#include "map/routing/LinkedRoadSpeed.h"
#include "routing/RouteProvider.h"
#include "routing/RouteProgress.h"
#include "settings/ApplicationProfiles.h"

#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <memory>

using namespace MapViewTestSupport;
using CheckedTouch::tapControl;

void MapViewTest::findsSpeedAtMatchedRoadEdge()
{
    RouteProvider::Route route;
    route.points = {{0, 0}, {0.005, 0}, {0.010, 0}, {0.015, 0}, {0.020, 0}};
    route.roads = {{{}, 0, 1, 50.0 / 3.6}, {{}, 1, 2, 30.0 / 3.6}, {{}, 3, 4, 40}};
    QCOMPARE(route.maximumSpeedAt(-1), 0);
    QCOMPARE(route.maximumSpeedAt(4), 0);

    RouteProgress progress;
    progress.reset(route);
    const QList<double> limits{50.0 / 3.6, 30.0 / 3.6, 0, 40};
    for (qsizetype edge = 0; edge < limits.size(); ++edge) {
        const auto middle = (route.points.at(edge) + route.points.at(edge + 1)) / 2;
        const QGeoPositionInfo fix({middle.y(), middle.x()}, QDateTime::currentDateTimeUtc());
        const auto update = progress.advance(fix, route, 20);
        QVERIFY(!update.offRoute);
        QCOMPARE(update.matchedEdge, edge);
        QCOMPARE(route.maximumSpeedAt(update.matchedEdge), limits.at(edge));
    }
}

struct SpeedLimitProbe
{
    QPointF position;
    double maximumSpeed = 0;
    QString limit;
};

static void prepareSpeedLimitRoute(MapView *map, RoutePlanner *planner, QSettings &settings,
                                   const QUrl &fixture, SpeedLimitProbe &probe)
{
    const QPointF start(24.159547, 56.92607);
    const QPointF destination(24.169659, 56.923128);
    map->restoreMaps({fixture}, start, 17);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    planner->setSettings(settings);
    planner->begin();
    planner->choosePoint(start);
    planner->choosePoint(destination);
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);

    const auto route = RouteProvider::calculate({fixture}, start, destination, QStringLiteral("car"));
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
    const auto road = std::find_if(route.roads.cbegin(), route.roads.cend(), [](const auto &span) {
        return span.maximumSpeed > 0 && span.maximumSpeed != 40;
    });
    QVERIFY(road != route.roads.cend());
    probe.position = (route.points.at(road->first) + route.points.at(road->first + 1)) / 2;
    probe.maximumSpeed = road->maximumSpeed;
    probe.limit = QLocale().toString(qRound(road->maximumSpeed * 3.6));
}

static void configureSpokenOptions(QQuickWindow *window, QPointingDevice *touch, RoutePlanner *planner)
{
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *page = item("routeOptionsPage");
    QVERIFY(page);
    auto *flickable = page->property("flickable").value<QQuickItem *>();
    QVERIFY(flickable);
    auto *turnOption = item("turnByTurnDirectionsOption");
    QVERIFY(turnOption);
    const auto centerOption = [flickable](QQuickItem *control) {
        auto *content = flickable->property("contentItem").value<QQuickItem *>();
        const qreal origin = flickable->property("originY").toReal();
        const qreal overflow = qMax(0.0, flickable->property("contentHeight").toReal() - flickable->height());
        const qreal target = control->mapToItem(content, QPointF()).y();
        flickable->setProperty("contentY", qBound(origin, target - flickable->height() / 2, origin + overflow));
    };
    const auto tapOption = [window, touch, flickable, &item, &centerOption](const char *name) {
        return RoutingTestSupport::tapPositionedOption(
            window, touch, flickable, item, centerOption, name);
    };
    auto *exitOption = item("speakExitNumbersOption");
    QVERIFY(exitOption);
    QVERIFY(tapOption("speakExitNumbersOption"));
    QTRY_VERIFY(!planner->speakExitNumbers());
    auto *cameraOption = item("spokenWarning-cameras");
    QVERIFY(cameraOption);
    QVERIFY(tapOption("spokenWarning-cameras"));
    QTRY_VERIFY(planner->spokenWarnings() & RoutePlanner::Cameras);
    QVERIFY(tapOption("turnByTurnDirectionsOption"));
    QTRY_VERIFY(!planner->turnByTurnDirections());
    auto *gpsOption = item("spokenGpsStatus");
    QVERIFY(gpsOption);
    centerOption(gpsOption);
    saveScreenshot(window, QStringLiteral("phone-spoken-alerts.png"));
    QVERIFY(tapOption("spokenGpsStatus"));
    QTRY_VERIFY(!planner->speakGpsStatus());
}

void MapViewTest::warnsAboutSpeedLimitDuringGuidance()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_TEST_PORTRAIT_FULLSCREEN"))
        window->showFullScreen();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto fixture = testMap();
    auto *planner = map->routePlanner();
    SpeedLimitProbe probe;
    prepareSpeedLimitRoute(map, planner, settings, fixture, probe);
    if (QTest::currentTestFailed())
        return;
    const auto &position = probe.position;
    const auto &limit = probe.limit;
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto alert = [planner] {
        return planner->navigation().value(QStringLiteral("speedLimitAlert")).toString();
    };
    const auto signVisible = [&item] {
        auto *sign = item("navigationSpeedLimit");
        return sign && sign->isVisible();
    };
    QVERIFY(!window->grabWindow().isNull());
    QTRY_VERIFY(item("startGuidance") && item("startGuidance")->isVisible());
    QVERIFY(tapControl(window, touch, item("startGuidance")));
    QTRY_VERIFY(planner->guiding());
    QTRY_VERIFY(item("routeVoice") && item("routeVoice")->isVisible());
    QSignalSpy stopped(planner, &RoutePlanner::stopSpeaking);
    QVERIFY(tapControl(window, touch, item("routeVoice")));
    QTRY_VERIFY(planner->voiceMuted());
    QCOMPARE(stopped.count(), 1);
    QVERIFY(tapControl(window, touch, item("routeVoice")));
    QTRY_VERIFY(!planner->voiceMuted());
    QVERIFY(!planner->alwaysShowSpeedLimit());
    map->setMaximumSpeedWidgetEnabled(true);
    source->report(position, 1, 5, -1, probe.maximumSpeed);
    QTRY_VERIFY(!signVisible());
    QCOMPARE(alert(), QString());
    QTRY_COMPARE(map->maximumSpeedWidget(), limit + QStringLiteral(" km/h"));
    source->report(position, 2, 5, -1, probe.maximumSpeed + 3.0 / 3.6);
    QTRY_COMPARE(alert(), QStringLiteral("warning"));
    QVERIFY(!signVisible());
    source->report(position, 3, 5, -1, probe.maximumSpeed + 6.0 / 3.6);
    QTRY_COMPARE(alert(), QStringLiteral("exceeded"));
    QTRY_VERIFY(signVisible());
    QCOMPARE(item("navigationSpeedLimit")->property("limit").toString(), limit);
    saveScreenshot(window, QStringLiteral("phone-speed-limit.png"));
    planner->setSpeedLimitTolerance(10);
    source->report(position, 4, 5, -1, probe.maximumSpeed + 6.0 / 3.6);
    QTRY_COMPARE(alert(), QStringLiteral("warning"));
    QTRY_VERIFY(!signVisible());
    source->report(position, 5, 5, -1, probe.maximumSpeed + 11.0 / 3.6);
    QTRY_COMPARE(alert(), QStringLiteral("exceeded"));
    QTRY_VERIFY(signVisible());

    QVERIFY(tapControl(window, touch, item("startGuidance")));
    QTRY_VERIFY(!planner->guiding());
    QTRY_VERIFY(item("routeOptions") && item("routeOptions")->isVisible());
    revealControl(item("routeOptions"));
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(tapControl(window, touch, item("routeOptions")));
    continueToRouteOptions(window, touch);
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(item("alwaysShowSpeedLimitOption") && item("alwaysShowSpeedLimitOption")->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed()) return;
    revealControl(item("alwaysShowSpeedLimitOption"));
    QVERIFY(tapControl(window, touch, item("alwaysShowSpeedLimitOption")));
    QTRY_VERIFY(planner->alwaysShowSpeedLimit());
    configureSpokenOptions(window, touch, planner);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("closeRouteOptions")), "trigger"));
    QTRY_VERIFY(!item("routeOptionsPage"));
    waitForLayers(window);
    if (QTest::currentTestFailed()) return;
    QVERIFY(tapControl(window, touch, item("startGuidance")));
    QTRY_VERIFY(planner->guiding());
    source->report(position, 6, 5, -1, -1);
    QTRY_VERIFY(signVisible());
    QCOMPARE(alert(), QString());
    source->report({24.1, 56.9}, 7, 5);
    QTRY_VERIFY(!signVisible());

    RoutePlanner restored;
    restored.setSettings(settings);
    QVERIFY(restored.alwaysShowSpeedLimit());
    QVERIFY(!restored.turnByTurnDirections());
    QVERIFY(!restored.speakExitNumbers());
    QVERIFY(restored.spokenWarnings() & RoutePlanner::Cameras);
    QVERIFY(!restored.speakGpsStatus());
    restored.setProfile(QStringLiteral("bicycle"));
    QVERIFY(!restored.alwaysShowSpeedLimit());
}

static void preservesReentrantLinkedSpeedPublication()
{
    LinkedRoadSpeed::Inputs input;
    input.maps = {QUrl(QStringLiteral("file:///map.obf"))};
    input.fix = QGeoPositionInfo(QGeoCoordinate(56.92, 24.165), QDateTime::currentDateTimeUtc());
    input.following = true;
    input.alwaysShow = true;
    const RouteProvider::RoadSpeed road{{{24.16, 56.92}, {24.17, 56.92}}, 0, 40, 40};
    LinkedRoadSpeed owner([&] { return input; }, [road](const auto &, const auto &, const auto &, const auto &) { return road; });
    QStringList events;
    QObject::connect(&owner, &LinkedRoadSpeed::linkedLabelChanged, &owner, [&] {
        events << QStringLiteral("linked:") + owner.linkedLabel();
        if (!owner.linkedLabel().isEmpty()) {
            input.guiding = true;
            input.routeSpeed = 10;
            owner.refresh();
        }
    });
    QObject::connect(&owner, &LinkedRoadSpeed::widgetLabelChanged, &owner, [&] {
        events << QStringLiteral("widget:") + owner.widgetLabel();
    });
    owner.setWidgetEnabled(true);
    QTRY_COMPARE(events.size(), 4);
    QCOMPARE(events.at(0), QStringLiteral("linked:No limit"));
    QCOMPARE(events.at(1), QStringLiteral("linked:"));
    QCOMPARE(events.at(2), QStringLiteral("widget:") + UnitFormatter::speed(10, input.speedUnit, false));
    QCOMPARE(events.at(3), QStringLiteral("widget:No limit"));
    QCOMPARE(owner.widgetLabel(), QStringLiteral("No limit"));
}

static void discardsResetLinkedSpeedLookup()
{
    struct Control {
        QSemaphore entered;
        QSemaphore release;
        QSemaphore replacement;
        QList<QUrl> maps;
        QPointF point;
        QString profile;
    };
    const auto control = std::make_shared<Control>();
    LinkedRoadSpeed::Inputs input;
    input.maps = {QUrl(QStringLiteral("file:///old.obf"))};
    input.fix = QGeoPositionInfo(QGeoCoordinate(56.92, 24.165), QDateTime::currentDateTimeUtc());
    input.following = true;
    input.alwaysShow = true;
    input.profile = QStringLiteral("old");
    const RouteProvider::RoadSpeed road{{{24.16, 56.92}, {24.17, 56.92}}, 0, 40, 40};
    LinkedRoadSpeed owner([&] { return input; }, [control, road](const auto &maps, const auto &point, const auto &profile, const auto &) {
        if (profile == QStringLiteral("old")) {
            control->entered.release();
            control->release.tryAcquire(1, 5000);
            return road;
        }
        control->maps = maps;
        control->point = point;
        control->profile = profile;
        control->replacement.release();
        return RouteProvider::RoadSpeed{};
    });
    QSignalSpy labels(&owner, &LinkedRoadSpeed::linkedLabelChanged);
    owner.refresh();
    const bool entered = control->entered.tryAcquire(1, 5000);
    input.profile = QStringLiteral("new");
    input.maps = {QUrl(QStringLiteral("file:///new.obf"))};
    owner.reset();
    control->release.release();
    QVERIFY(entered);
    QTRY_VERIFY_WITH_TIMEOUT(control->replacement.available() > 0, 5000);
    QVERIFY(control->replacement.tryAcquire());
    QCOMPARE(control->maps, input.maps);
    QCOMPARE(control->point, QPointF(24.165, 56.92));
    QCOMPARE(control->profile, QStringLiteral("new"));
    QCOMPARE(labels.size(), 0);
    QCOMPARE(owner.linkedLabel(), QString());
}

static void stopsLinkedLookupBeforeJoin()
{
    LinkedRoadSpeed::Inputs input;
    input.maps = {QUrl(QStringLiteral("file:///map.obf"))};
    input.fix = QGeoPositionInfo(QGeoCoordinate(56.92, 24.165), QDateTime::currentDateTimeUtc());
    input.following = input.alwaysShow = true;
    QSemaphore entered;
    std::atomic_int calls = 0;
    std::atomic_bool cancelled = false;
    LinkedRoadSpeed owner([&] { return input; }, [&](const auto &, const auto &, const auto &, const auto &progress) {
        ++calls;
        entered.release();
        QDeadlineTimer deadline(5000);
        while (!progress->cancelled && !deadline.hasExpired())
            QThread::msleep(1);
        cancelled = progress->cancelled.load();
        return RouteProvider::RoadSpeed{};
    });
    owner.refresh();
    QVERIFY(entered.tryAcquire(1, 2000));
    owner.stop();
    owner.waitForFinished();
    QVERIFY(cancelled.load());
    owner.reset();
    QCoreApplication::processEvents();
    owner.waitForFinished();
    QCOMPARE(calls.load(), 1);
}

void MapViewTest::selectsLinkedRoadSpeedByBearing()
{
    stopsLinkedLookupBeforeJoin();
    const RouteProvider::RoadSpeed road{{{24.16, 56.92}, {24.17, 56.92}}, 350, 50.0 / 3.6, 30.0 / 3.6};
    QCOMPARE(road.forBearing(5), 50.0 / 3.6);
    QCOMPARE(road.forBearing(175), 30.0 / 3.6);
    QCOMPARE(road.forBearing(-1), 50.0 / 3.6);
    QVERIFY(road.distanceTo({24.165, 56.92}) < 1);
    QVERIFY(road.distanceTo({24.165, 56.93}) > 70);
    preservesReentrantLinkedSpeedPublication();
    discardsResetLinkedSpeedLookup();
}

static void compareLookupWorker(const QUrl &fixture, const QPointF &position)
{
    const auto profile = QStringLiteral("car");
    const auto progress = std::make_shared<RouteProvider::ApproximationProgress>();
    const auto local = RouteProvider::nearbyRoad({fixture}, position, profile);
    const auto remote = RouteProvider::nearbyRoad({fixture}, position, profile, progress);
    QVERIFY(local && remote);
    QCOMPARE(remote->name, local->name);
    QCOMPARE(remote->id, local->id);
    QCOMPARE(remote->location, local->location);
    const auto expected = RouteProvider::nearbyRoadSpeed({fixture}, position, profile);
    const auto actual = RouteProvider::nearbyRoadSpeed({fixture}, position, profile, progress);
    QCOMPARE(actual.points, expected.points);
    QCOMPARE(actual.forwardBearing, expected.forwardBearing);
    QCOMPARE(actual.forward, expected.forward);
    QCOMPARE(actual.backward, expected.backward);
}

static void findLinkedRoadSpeed(const QUrl &fixture, QPointF &position, QString &expected)
{
    const auto route = RouteProvider::calculate({fixture}, {24.159547, 56.92607}, {24.169659, 56.923128},
                                                QStringLiteral("car"));
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
    for (const auto &span : route.roads) {
        if (span.maximumSpeed <= 0 || span.maximumSpeed == 40)
            continue;
        const auto candidate = (route.points.at(span.first) + route.points.at(span.first + 1)) / 2;
        const auto road = RouteProvider::nearbyRoadSpeed({fixture}, candidate, QStringLiteral("car"));
        if (road.forward == span.maximumSpeed && road.distanceTo(candidate) < 10) {
            position = candidate;
            expected = QStringLiteral("%1 km/h").arg(QLocale().toString(qRound(span.maximumSpeed * 3.6)));
            break;
        }
    }
    QVERIFY(!expected.isEmpty());
    compareLookupWorker(fixture, position);
}

void MapViewTest::showsLinkedRoadSpeedOnPhone()
{
    const QUrl fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    QPointF position;
    QString expected;
    findLinkedRoadSpeed(fixture, position, expected);
    if (QTest::currentTestFailed())
        return;
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("maximum-speed.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("max_speed"), true));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("startupMaps"), QVariantList{fixture}},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_TEST_PORTRAIT_FULLSCREEN"))
        window->showFullScreen();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    const auto widget = [window] { return sceneItem(window->contentItem(), QStringLiteral("linkedSpeedLimit")); };
    const auto button = sceneItem(window->contentItem(), QStringLiteral("myLocation"));
    QVERIFY(button);
    auto *touch = QTest::createTouchDevice();
    const auto recenter = [&] {
        const auto center = sceneCenter(button);
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::touchEvent(window, touch).release(0, center, window);
    };
    recenter();
    QTRY_VERIFY(location.following());
    source->report(position, 1, 5);
    QVERIFY(widget() && !widget()->isVisible());
    QTRY_COMPARE(map->maximumSpeedWidget(), expected);
    auto *maximumWidget = sceneItem(window->contentItem(), QStringLiteral("mapWidget-max_speed"));
    QVERIFY(maximumWidget && maximumWidget->isVisible());
    QTRY_COMPARE(maximumWidget->property("text").toString(), QStringLiteral("Maximum speed · ") + expected);
    saveScreenshot(window, QStringLiteral("phone-maximum-speed.png"));
    QVERIFY(!widget()->isVisible());
    map->routePlanner()->setAlwaysShowSpeedLimit(true);
    QTRY_VERIFY(widget()->isVisible());
    QCOMPARE(widget()->property("text").toString(), expected);
    saveScreenshot(window, QStringLiteral("phone-linked-speed-limit.png"));

    source->report(position, 2, 51);
    QTRY_VERIFY(!widget()->isVisible());
    QCOMPARE(map->maximumSpeedWidget(), QString());
    source->report(position, 3, 5);
    QTRY_VERIFY(widget()->isVisible());
    map->beginGesture({125, 200});
    map->moveGesture({155, 225});
    map->endGesture();
    QTRY_VERIFY(!location.following());
    QVERIFY(!widget()->isVisible());
    QTRY_COMPARE(map->maximumSpeedWidget(), QString());
    recenter();
    QTRY_VERIFY(widget()->isVisible());
    source->report({24.1, 56.9}, 4, 5);
    QTRY_VERIFY(!widget()->isVisible());
    QTRY_COMPARE(map->maximumSpeedWidget(), QString());

    source->report(position, 5, 5);
    QTRY_COMPARE(map->maximumSpeedWidget(), expected);
    QTRY_VERIFY(widget()->isVisible());
    QCOMPARE(widget()->property("text").toString(), expected);
}
