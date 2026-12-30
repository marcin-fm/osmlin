#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/routing/TrackTargetTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "fixtures/MapDownloadFixtures.h"
#include "map/MapView.h"
#include "tracks/Tracks.h"
#include "location/MapLocation.h"
#include "tracks/recording/TrackRecorder.h"
#include "offline-maps/MapCatalog.h"
#include "routing/RouteProvider.h"
#include "routing/RouteProgress.h"
#include "routing/announcements/RecordedVoice.h"
#include "settings/ApplicationProfiles.h"
#include "tracks/TrackStartPointFinder.h"
#include "mapview/routing/TimedGpxFixture.h"

#include <QByteArray>
#include <QAccessible>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QPromise>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/Utilities.h>
#include <algorithm>
#include <cmath>
#include <limits>

using namespace MapViewTestSupport;

using CheckedTouch::tapControl;

void MapViewTest::routeSettingsTouchSwipe()
{
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls as Controls
        import Osmlin
        Controls.ApplicationWindow {
            width: 580; height: 258; visible: true
            MapView { id: map; objectName: "testMap" }
            RouteSettingsSheet {
                id: sheet
                objectName: "testSheet"
                mapView: map
                routePlacesAvailable: false
                tracksAvailable: false
                simulationAvailable: true
                Component.onCompleted: open()
            }
        }
    )", QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    std::unique_ptr<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));
    auto *window = qobject_cast<QQuickWindow *>(root.get());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>(QStringLiteral("testMap"));
    QVERIFY(map);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routeSheetSimulateNavigation")));
    auto *toggle = sceneItem(window->contentItem(), QStringLiteral("routeSheetSimulateNavigation"));
    auto *view = toggle->parentItem();
    while (view && !view->property("contentY").isValid())
        view = view->parentItem();
    QVERIFY(view);
    QTRY_VERIFY(view->property("contentHeight").toDouble() > view->height());
    view->setProperty("contentY", view->property("contentHeight").toDouble() - view->height());
    QTest::qWait(300);
    const QPoint start = toggle->mapToScene({toggle->width() * 0.45, toggle->height() / 2}).toPoint();
    QVERIFY(start.y() > 0 && start.y() < window->height());
    auto *touch = QTest::createTouchDevice();
    auto swipe = QTest::touchEvent(window, touch, false);
    for (int repeat = 0; repeat < 2; ++repeat) {
        swipe.press(0, start, window).commit();
        QTRY_VERIFY(toggle->property("pressed").toBool());
        for (int step = 1; step <= 16; ++step) {
            swipe.move(0, start - QPoint(0, step * 4), window).commit();
            QTest::qWait(18);
        }
        swipe.release(0, start - QPoint(0, 64), window).commit();
        QTest::qWait(150);
        QVERIFY(!toggle->property("checked").toBool());
        QVERIFY(!map->simulateNavigation());
    }
    QVERIFY(tapControl(window, touch, toggle));
    QTRY_VERIFY(toggle->property("checked").toBool());
    QTRY_VERIFY(map->simulateNavigation());
}

void MapViewTest::simulationSettingsKeyboardFocus()
{
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Controls as Controls
        import Osmlin
        Controls.ApplicationWindow {
            width: 580; height: 258; visible: true
            MapView { id: map; objectName: "testMap" }
            SimulationSettingsPage { anchors.fill: parent; mapView: map; speedUnit: 0 }
        }
    )", QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/")));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    std::unique_ptr<QObject> root(component.create());
    QVERIFY2(root, qPrintable(component.errorString()));
    auto *window = qobject_cast<QQuickWindow *>(root.get());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("simulateNavigationOption"));
    auto *toggle = item("simulateNavigationOption");
    auto *view = toggle->parentItem();
    while (view && !view->property("contentY").isValid())
        view = view->parentItem();
    QVERIFY(view);
    const auto seek = [window, view](QQuickItem *target, bool reverse) {
        for (int i = 0; i < 20 && window->activeFocusItem() != target; ++i) {
            QTest::keyClick(window, reverse ? Qt::Key_Backtab : Qt::Key_Tab,
                            reverse ? Qt::ShiftModifier : Qt::NoModifier);
            QTest::qWait(50);
        }
        if (window->activeFocusItem() != target)
            return false;
        const auto bounds = target->mapRectToItem(view, target->boundingRect());
        return bounds.top() >= -1 && bounds.bottom() <= view->height() + 1;
    };
    QVERIFY(seek(toggle, false));
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(toggle->property("checked").toBool());
    QTRY_VERIFY(item("simulationSpeedMode-1"));
    auto *fixed = item("simulationSpeedMode-1");
    QVERIFY(seek(fixed, false));
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(fixed->property("checked").toBool());
    QTRY_VERIFY(item("navigationSimulationSpeed") && item("navigationSimulationSpeed")->isVisible());
    for (const auto size : {QSize(580, 258), QSize(360, 580)}) {
        window->resize(size);
        QTest::qWait(250);
        for (const bool reverse : {false, true}) {
            for (const auto *name : {"simulateNavigationOption", "simulationSpeedMode-0",
                                      "simulationSpeedMode-1", "navigationSimulationSpeed",
                                      "simulationSpeedMode-2"}) {
                auto *control = item(name);
                QVERIFY(control && seek(control, reverse));
            }
        }
        auto *slider = item("navigationSimulationSpeed");
        QVERIFY(seek(slider, false));
        const auto value = slider->property("value").toReal();
        QTest::keyClick(window, Qt::Key_Right);
        QTRY_VERIFY(slider->property("value").toReal() > value);
    }
    QVERIFY(seek(toggle, true));
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(!toggle->property("checked").toBool());
    for (int i = 0; i < 12; ++i) {
        QTest::keyClick(window, Qt::Key_Tab);
        const auto *focus = window->activeFocusItem();
        QVERIFY(!focus || (!focus->objectName().startsWith(QStringLiteral("simulationSpeedMode-"))
                           && focus->objectName() != QStringLiteral("navigationSimulationSpeed")));
    }
}

void MapViewTest::announcesDestinationAfterLastTurn()
{
    for (const bool withStop : {false, true}) {
        for (const bool near : {false, true}) {
            RoutePlanner planner;
            planner.m_result.m_route.points = {{0, 0}, {0.001, 0}, {near ? 0.0012 : 0.01, 0}};
            planner.m_result.m_route.steps = {{planner.m_result.m_route.points.at(1), QStringLiteral("Turn left"),
                                      111, 1, QStringLiteral("TL")}};
            if (withStop)
                planner.m_result.m_route.stopIndices = {0};
            planner.m_progressSession.matcher().reset(planner.m_result.m_route, withStop ? QList<QPointF>{{0, 0}} : QList<QPointF>{});
            QGeoPositionInfo fix(QGeoCoordinate(0, 0.00099), QDateTime::currentDateTimeUtc());
            fix.setAttribute(QGeoPositionInfo::GroundSpeed, 0);
            const auto progress = planner.m_progressSession.matcher().advance(fix, planner.m_result.m_route, 1);
            const double following = progress.remaining - (withStop ? progress.guidanceDistance : progress.spokenDistance);
            QVERIFY(following > 0);
            const auto provider = QStringLiteral("recorded:en_0.voice.zip");
            planner.setAvailableVoiceEngines({provider});
            planner.setVoiceProvider(provider);
            QSignalSpy commands(&planner, &RoutePlanner::speakCommands);
            planner.announce(progress, fix);
            QCOMPARE(commands.size(), 1);
            const auto result = commands.first();
            QCOMPARE(result.first().toString().contains(QStringLiteral("arrive at the destination")), near);
            QStringList names;
            for (const auto &command : result.at(1).toList())
                names.append(command.toMap().value(QStringLiteral("name")).toString());
            if (near)
                QCOMPARE(names, (QStringList{QStringLiteral("turn"), QStringLiteral("then"),
                                             QStringLiteral("go_ahead"), QStringLiteral("and_arrive_destination")}));
            else
                QCOMPARE(names, (QStringList{QStringLiteral("turn")}));
        }
    }
}

void MapViewTest::simulatesNavigationWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    auto *source = new TestPositionSource;
    MapLocation location(source);
    TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("recording.sqlite")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_PORTRAIT_TOUCH"))
        window->showFullScreen();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF start(24.159547, 56.92607);
    map->restoreMaps({fixture}, start, 17);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    auto *planner = map->routePlanner();
    planner->begin();
    planner->choosePoint(start);
    planner->choosePoint({24.169659, 56.923128});
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);

    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QVERIFY(!window->grabWindow().isNull());
    QTRY_VERIFY(item("routeOptions") && item("routeOptions")->isVisible());
    QVERIFY(tapControl(window, touch, item("routeOptions")));
    QTRY_VERIFY(item("routeOptionsPage") || (item("routeSheetSimulationSettings")
                                              && item("routeSheetSimulationSettings")->isVisible()));
    const bool compact = !item("routeOptionsPage");
    if (compact) {
        auto *settings = item("routeSheetSimulationSettings");
        QVERIFY(settings);
        auto *viewport = settings->parentItem();
        while (viewport && !viewport->property("contentY").isValid())
            viewport = viewport->parentItem();
        QVERIFY(viewport);
        for (int attempt = 0; attempt < 5
             && !viewport->contains(viewport->mapFromScene(sceneCenter(settings))); ++attempt) {
            const auto start = viewport->mapToScene({viewport->width() * 0.6, viewport->height() * 0.8}).toPoint();
            const auto end = viewport->mapToScene({viewport->width() * 0.6, viewport->height() * 0.2}).toPoint();
            QVERIFY(window->contentItem()->contains(start));
            QVERIFY(window->contentItem()->contains(end));
            const auto previous = viewport->property("contentY").toReal();
            QTest::touchEvent(window, touch).press(0, start, window);
            for (int step = 1; step <= 5; ++step) {
                QTest::qWait(16);
                QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 5, window);
            }
            QTest::touchEvent(window, touch).release(0, end, window);
            QTRY_VERIFY(viewport->property("contentY").toReal() > previous);
            QTRY_VERIFY(!viewport->property("moving").toBool());
        }
        QVERIFY(viewport->contains(viewport->mapFromScene(sceneCenter(settings))));
        QVERIFY(tapControl(window, touch, settings));
        QTRY_VERIFY(item("simulationSettingsPage"));
    }
    QTRY_VERIFY(item("simulateNavigationOption") && item("simulateNavigationOption")->isVisible());
    waitForLayers(window);
    if (QTest::currentTestFailed()) return;
    QVERIFY(tapControl(window, touch, item("simulateNavigationOption")));
    QTRY_VERIFY(map->simulateNavigation());
    if (compact) {
        QTRY_VERIFY(item("simulationSpeedMode-1") && item("simulationSpeedMode-1")->isVisible());
        QVERIFY(tapControl(window, touch, item("simulationSpeedMode-1")));
        QTRY_VERIFY(item("simulationSpeedMode-1")->property("checked").toBool());
    } else {
        QTRY_VERIFY(item("navigationSimulationMode") && item("navigationSimulationMode")->isVisible());
        auto *mode = item("navigationSimulationMode");
        window->grabWindow();
        QVERIFY(tapControl(window, touch, mode));
        QTRY_VERIFY(item("navigationSimulationMode-1") && item("navigationSimulationMode-1")->isVisible());
        window->grabWindow();
        QVERIFY(tapControl(window, touch, item("navigationSimulationMode-1")));
        QCOMPARE(mode->property("currentValue").toInt(), int(MapView::FixedSpeed));
    }
    QTRY_COMPARE(map->simulationMode(), MapView::FixedSpeed);
    QTRY_VERIFY(item("navigationSimulationSpeed") && item("navigationSimulationSpeed")->isVisible());
    if (compact) {
        auto *speed = item("navigationSimulationSpeed");
        const auto initialSpeed = map->simulationSpeed();
        QVERIFY(tapControl(window, touch, speed));
        QTRY_VERIFY(map->simulationSpeed() != initialSpeed);
        QCOMPARE(qRound(speed->property("value").toReal()), map->simulationSpeed());
        saveScreenshot(window, QStringLiteral("phone-simulation-fixed-speed.png"));
    }
    map->setSimulationSpeed(1);
    QCOMPARE(map->simulationSpeed(), RouteSimulation::minimumSpeedKmh);
    map->setSimulationSpeed(901);
    QCOMPARE(map->simulationSpeed(), RouteSimulation::maximumSpeedKmh);
    map->setSimulationMode(MapView::FastPreview);
    QTRY_VERIFY(!item("navigationSimulationSpeed")->isVisible());
    const auto closeAction = compact ? QStringLiteral("closeSimulationSettings") : QStringLiteral("closeRouteOptions");
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(closeAction), "trigger"));
    QTRY_VERIFY(!item("routeOptionsPage") && !item("simulationSettingsPage"));
    waitForLayers(window);
    if (QTest::currentTestFailed()) return;

    QTRY_VERIFY(item("startGuidance") && item("startGuidance")->isVisible());
    QVERIFY(tapControl(window, touch, item("startGuidance")));
    QTRY_VERIFY(planner->guiding() && location.fix().isValid());
    QCOMPARE(source->starts, 0);
    const auto initialFix = location.fix();
    QTRY_COMPARE(item("startGuidance")->property("text").toString(), QStringLiteral("Stop simulation"));
    QTRY_VERIFY(location.fix().coordinate() != initialFix.coordinate());
    saveScreenshot(window, QStringLiteral("phone-navigation-simulation.png"));
    QVERIFY(tapControl(window, touch, item("startGuidance")));
    QTRY_VERIFY(!planner->guiding());
    QVERIFY(!location.fix().isValid());

    recorder.start();
    QCOMPARE(recorder.state(), TrackRecorder::Recording);
    source->report(start, 1);
    QCOMPARE(recorder.pointCount(), 1);
    const auto realFix = location.fix();
    QTRY_VERIFY(item("startGuidance") && item("startGuidance")->isVisible()
                && item("startGuidance")->isEnabled()
                && window->contentItem()->contains(sceneCenter(item("startGuidance"))));
    QVERIFY(tapControl(window, touch, item("startGuidance")));
    QTRY_VERIFY(planner->guiding() && location.fix() != realFix);
    const auto simulatedFix = location.fix();
    source->report({24.15, 56.92}, 8);
    QCOMPARE(recorder.pointCount(), 1);
    QCOMPARE(location.fix(), simulatedFix);
    // Drive the same timeout slot without waiting 1.5 s for each route vertex.
    for (qsizetype i = 0; i <= 3 * planner->points().size() && planner->guiding(); ++i)
        QVERIFY(QMetaObject::invokeMethod(map, "advanceSimulation", Qt::DirectConnection));
    QVERIFY(!planner->guiding());
    QCOMPARE(planner->guidance(), QStringLiteral("You have arrived."));
    QCOMPARE(location.fix().timestamp(), source->epoch.addSecs(8));
    QCOMPARE(recorder.pointCount(), 1);

    // The quick action starts playback through this same entry point.
    // Untimed playback seeds its interpolation from the first GPX vertex;
    // Android labels that seed and its approach as synthetic, not recordable.
    const auto untimedPath = directory.filePath(QStringLiteral("untimed-simulation.gpx"));
    QFile untimed(untimedPath);
    QVERIFY(untimed.open(QIODevice::WriteOnly));
    QVERIFY(untimed.write(R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg>
        <trkpt lat="56.9000" lon="24.1500"/>
        <trkpt lat="56.9010" lon="24.1500"/>
        <trkpt lat="56.9020" lon="24.1500"/>
        </trkseg></trk></gpx>)") > 0);
    untimed.close();
    recorder.pause();
    QSignalSpy simulatedRecording(&location, &MapLocation::recordingFix);
    const auto playbackDb = directory.filePath(QStringLiteral("playback.sqlite"));
    QGeoCoordinate playbackFirst;
    QGeoCoordinate playbackInterpolated;
    {
    TrackRecorder playbackRecorder(tracks, location, playbackDb);
    QVERIFY(playbackRecorder.setOptions(0, 0, 50, 0));
    playbackRecorder.start();
    QCOMPARE(playbackRecorder.pointCount(), 0);
    QVERIFY(map->startGpxSimulation(QUrl::fromLocalFile(untimedPath), 1, 0));
    QCOMPARE(playbackRecorder.pointCount(), 0);
    QCOMPARE(simulatedRecording.size(), 0);
    QVERIFY(QMetaObject::invokeMethod(map, "advanceSimulation", Qt::DirectConnection));
    QVERIFY(location.fix().coordinate().latitude() > 56.900);
    QVERIFY(location.fix().coordinate().latitude() < 56.901);
    QCOMPARE(playbackRecorder.pointCount(), 0);
    QCOMPARE(simulatedRecording.size(), 0);
    QVERIFY(QMetaObject::invokeMethod(map, "advanceSimulation", Qt::DirectConnection));
    QCOMPARE(location.fix().coordinate(), QGeoCoordinate(56.901, 24.15));
    QCOMPARE(playbackRecorder.pointCount(), 1);
    playbackFirst = playbackRecorder.recordedPositions().first().coordinate();
    QCOMPARE(playbackFirst, location.fix().coordinate());
    QCOMPARE(simulatedRecording.size(), 1);
    QTest::qWait(10); // Distinct real timestamps, without weakening recorder ordering.
    QVERIFY(QMetaObject::invokeMethod(map, "advanceSimulation", Qt::DirectConnection));
    QVERIFY(location.fix().coordinate().latitude() > 56.901);
    QVERIFY(location.fix().coordinate().latitude() < 56.902);
    QCOMPARE(playbackRecorder.pointCount(), 2);
    playbackInterpolated = playbackRecorder.recordedPositions().last().coordinate();
    QCOMPARE(playbackInterpolated, location.fix().coordinate());
    QCOMPARE(simulatedRecording.size(), 2);
    map->stopGpxSimulation();
    }
    MapLocation reopenedLocation(new TestPositionSource);
    TrackRecorder reopenedPlayback(tracks, reopenedLocation, playbackDb);
    QCOMPARE(reopenedPlayback.state(), TrackRecorder::Paused);
    QCOMPARE(reopenedPlayback.pointCount(), 2);
    QCOMPARE(reopenedPlayback.recordedPositions().first().coordinate(), playbackFirst);
    QCOMPARE(reopenedPlayback.recordedPositions().last().coordinate(), playbackInterpolated);
    recorder.start();
    QCOMPARE(recorder.state(), TrackRecorder::Recording);
    QCOMPARE(recorder.pointCount(), 1);
}

void MapViewTest::timedGpxSimulationUsesSeed()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto gpxPath = directory.filePath(QStringLiteral("timed.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(gpxPath, TimedGpxFixture::withoutMiddlePointHdop()));
    MapLocation location(new TestPositionSource);
    MapView map;
    map.setLocation(&location);
    QSignalSpy simulatedFixes(&location, &MapLocation::recordingFix);
    QVERIFY(simulatedFixes.isValid());
    QVERIFY(map.startGpxSimulation(QUrl::fromLocalFile(gpxPath), 2, 50));
    QVERIFY(map.gpxSimulationActive());
    QVERIFY(qAbs(location.fix().coordinate().latitude() - 56.902) < 0.00001);
    QVERIFY(location.fix().hasAttribute(QGeoPositionInfo::GroundSpeed));
    QVERIFY(location.fix().attribute(QGeoPositionInfo::GroundSpeed) > 200);
    QVERIFY(location.fix().hasAttribute(QGeoPositionInfo::Direction));
    QVERIFY(qAbs(location.fix().attribute(QGeoPositionInfo::Direction)) < 0.1);
    QCOMPARE(simulatedFixes.size(), 1);
    QCOMPARE(qvariant_cast<QGeoPositionInfo>(simulatedFixes.constFirst().constFirst()), location.fix());
    QTRY_VERIFY(!map.gpxSimulationActive());
    QCOMPARE(simulatedFixes.size(), 1);
}

void MapViewTest::advisesTurnAroundAfterSustainedWrongDirection()
{
    RoutePlanner planner;
    planner.setOffRouteRecalculation(false);
    planner.setWrongDirectionRecalculation(false);
    planner.m_result.m_route.points = {{0, 0}, {0, 0.02}};
    planner.m_state = RoutePlanner::Ready;
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    planner.startGuidance();

    const auto report = [&](int seconds, double direction) {
        QGeoPositionInfo fix({0.005, 0}, QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
        fix.setAttribute(QGeoPositionInfo::Direction, direction);
        planner.updatePosition(fix);
    };
    const auto turnAround = QStringLiteral("Make a U-turn when possible.");
    report(1, 180);
    report(11, 180);
    QVERIFY(speech.isEmpty());
    report(12, 180);
    QCOMPARE(speech.count(), 1);
    QCOMPARE(speech.takeFirst().first().toString(), turnAround);
    report(13, 180);
    QVERIFY(speech.isEmpty());

    report(14, 0);
    QVERIFY(planner.guidance() != turnAround);
    speech.clear();
    report(15, 180);
    report(21, 100);
    report(22, 180);
    report(32, 180);
    QVERIFY(speech.isEmpty());
    report(33, 180);
    QCOMPARE(speech.count(), 1);
    QCOMPARE(speech.takeFirst().first().toString(), turnAround);
}

static void checkTunnelEstimateLimits(RoutePlanner &planner)
{
    planner.startGuidance();

    QGeoPositionInfo fix({0.0011, 0, 25}, QDateTime::fromSecsSinceEpoch(1, QTimeZone::UTC));
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 18);
    fix.setAttribute(QGeoPositionInfo::Direction, 0);
    planner.updatePosition(fix);
    QVERIFY(!planner.estimateTunnelPosition(1999).isValid());
    const auto estimate = planner.estimateTunnelPosition(2000);
    QVERIFY(estimate.isValid());
    QCOMPARE(estimate.attribute(QGeoPositionInfo::GroundSpeed), 10.0);
    QCOMPARE(estimate.coordinate().altitude(), 25.0);
    QVERIFY(std::abs(estimate.coordinate().distanceTo(fix.coordinate()) - 20) < 0.1);
    QVERIFY(!planner.estimateTunnelPosition(21'000).isValid());
    // Tunnel geometry contracts are exercised in RouteProgressContractTest.
    planner.updatePosition(estimate, true);
    QVERIFY(planner.progressForFix(estimate));
    QCOMPARE(planner.estimateTunnelPosition(2000), estimate);

    planner.clear();
    QVERIFY(!planner.progressForFix(estimate));
}

void MapViewTest::estimatesTunnelPositionDuringGpsLoss()
{
    RouteProvider::Route tunnel;
    tunnel.points = {{0, 0}, {0, 0.001}, {0, 0.002}, {0, 0.004}};
    tunnel.alarms = {{RouteProvider::AlarmType::Tunnel, 1, 2}};
    tunnel.roads = {{{}, 1, 2, 10}};
    RoutePlanner planner;
    planner.m_result.m_route = tunnel;
    planner.m_state = RoutePlanner::Ready;
    checkTunnelEstimateLimits(planner);
    if (QTest::currentTestFailed())
        return;

    MapView map;
    auto *source = new TestPositionSource;
    MapLocation location(source);
    map.setLocation(&location);
    auto *navigation = map.routePlanner();
    navigation->m_result.m_route = tunnel;
    navigation->m_state = RoutePlanner::Ready;
    QSignalSpy recordedFixes(&location, &MapLocation::deviceFixProcessed);
    QSignalSpy navigableFixes(&location, &MapLocation::positionForNavigation);
    navigation->startGuidance();
    source->report({0, 0.0011}, 1, 10, 0, 18);
    const auto measuredCheckpoint = navigation->m_progressSession.latestFix();
    auto inaccurate = measuredCheckpoint;
    inaccurate.setTimestamp(measuredCheckpoint.timestamp().addMSecs(100));
    inaccurate.setCoordinate(QGeoCoordinate(0.0013, 0));
    inaccurate.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 50.0);
    emit source->positionUpdated(inaccurate);
    QCOMPARE(location.fix(), inaccurate);
    QCOMPARE(navigation->m_progressSession.latestFix(), measuredCheckpoint);
    QVERIFY(QMetaObject::invokeMethod(&map, "advanceTunnelEstimate", Qt::DirectConnection));
    QCOMPARE(location.fix(), inaccurate);
    QVERIFY(!navigation->m_gpsObservation.tunnelEstimateActive());
    source->report({0, 0.0011}, 2, 10, 0, 18);
    QVERIFY(QMetaObject::invokeMethod(&map, "advanceTunnelEstimate", Qt::DirectConnection));
    QVERIFY(navigableFixes.last().at(1).toBool());
    QCOMPARE(recordedFixes.size(), 3);
    QCOMPARE(location.deviceCoordinate().latitude(), 0.0011);
    QVERIFY(location.coordinate().latitude() > 0.0011);
    auto laterInaccurate = navigation->m_progressSession.latestFix();
    laterInaccurate.setTimestamp(laterInaccurate.timestamp().addMSecs(100));
    laterInaccurate.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 50.0);
    emit source->positionUpdated(laterInaccurate);
    QVERIFY(QMetaObject::invokeMethod(&map, "advanceTunnelEstimate", Qt::DirectConnection));
    QVERIFY(navigation->m_gpsObservation.tunnelEstimateActive());
    QVERIFY(navigableFixes.last().at(1).toBool());
    navigation->m_gpsObservation.lossCheckExpired();
    QVERIFY(!navigation->m_gpsObservation.lost());

    source->report({0, 0.0029}, 3, 10, 0, 18);
    QCOMPARE(recordedFixes.size(), 5);
    QVERIFY(!navigableFixes.last().at(1).toBool());
    QCOMPARE(location.coordinate(), location.deviceCoordinate());
    const auto lastMeasured = navigation->m_progressSession.latestFix();
    navigation->m_gpsObservation.lossCheckExpired();
    QVERIFY(navigation->m_gpsObservation.lost());
    QVERIFY(!location.fix().isValid());
    QCOMPARE(navigation->m_progressSession.latestFix(), lastMeasured);
    QCOMPARE(location.deviceCoordinate(), lastMeasured.coordinate());
    location.beginSimulation();
    location.setSimulatedFix(lastMeasured);
    location.clearLostFix();
    QCOMPARE(location.fix(), lastMeasured);
    location.endSimulation();
    QVERIFY(!location.fix().isValid());
    QCOMPARE(location.deviceCoordinate(), lastMeasured.coordinate());
    // The simulated fix was also sent to the planner. Trigger a new
    // measured loss before testing provider-only recovery.
    navigation->m_gpsObservation.lossCheckExpired();
    QVERIFY(navigation->m_gpsObservation.lost());
    emit source->positionUpdated(lastMeasured);
    QVERIFY(!location.fix().isValid());
    source->report({0, 0.00295}, 4, 10, 0, 18); // Newer, but measured before loss.
    QVERIFY(!location.fix().isValid());
    QVERIFY(navigation->m_gpsObservation.lost());
    QCOMPARE(navigation->m_progressSession.latestFix(), lastMeasured);
    source->epoch = QDateTime::currentDateTimeUtc();
    source->report({0, 0.00295}, 3, 5000);
    QVERIFY(location.fix().isValid());
    QVERIFY(navigation->m_gpsObservation.lost());
    QCOMPARE(navigation->m_progressSession.latestFix(), lastMeasured);
    source->report({0, 0.00295}, 4, 10, 0, 18);
    QVERIFY(location.fix().isValid());
    QVERIFY(!navigation->m_gpsObservation.lost());
    navigation->stopGuidance();
    QVERIFY(!navigation->estimateTunnelPosition(2000).isValid());
}

static void defineNavigationNotifications(QQmlComponent &notifications)
{
    notifications.setData(R"(
        import QtQml
        QtObject {
            property var navigationActions: []
            property string navigationStatus
            signal available()
            signal unavailable(string message)
            signal action(string operation, string actionName)
            function update(operation, title, text, actions) {
                if (operation === "navigation") {
                    navigationActions = actions
                    navigationStatus = text
                    available()
                }
            }
            function remove(operation) {
                if (operation === "navigation") {
                    navigationActions = []
                    navigationStatus = ""
                }
            }
        }
    )", QUrl());
}

static void openRecoveryWindow(QQmlApplicationEngine &engine, MapLocation &location,
                               QObject *notifications, QQuickWindow *&window)
{
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("backgroundNotifications"), QVariant::fromValue(notifications)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowActive(window));
}

static void saveMissingSegment(const QTemporaryDir &directory, Tracks &tracks, QSettings &settings)
{
    QFile sourceFile(directory.filePath(QStringLiteral("resume.gpx")));
    QVERIFY(sourceFile.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.02"/></trkseg></trk></gpx>)";
    QCOMPARE(sourceFile.write(gpx), gpx.size());
    sourceFile.close();
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(sourceFile.fileName())));
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                  {QStringLiteral("track"), tracks.fileName(0)},
                                  {QStringLiteral("segment"), 1}, {QStringLiteral("route"), -1},
                                  {QStringLiteral("paused"), true}});
}

static void restoreSecondSegment(const QTemporaryDir &directory, Tracks &tracks)
{
    QFile managed(directory.filePath(QStringLiteral("tracks/") + tracks.fileName(0)));
    QVERIFY(managed.open(QIODevice::WriteOnly | QIODevice::Truncate));
    const QByteArray repaired = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.01"/></trkseg><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.02"/></trkseg></trk></gpx>)";
    QCOMPARE(managed.write(repaired), repaired.size());
    managed.close();
}

void MapViewTest::savedNavigationTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    QQmlComponent notifications(&engine);
    defineNavigationNotifications(notifications);
    std::unique_ptr<QObject> notificationFixture(notifications.create());
    QVERIFY2(notificationFixture, qPrintable(notifications.errorString()));
    QQuickWindow *window = nullptr;
    openRecoveryWindow(engine, location, notificationFixture.get(), window);
    if (QTest::currentTestFailed())
        return;
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                  {QStringLiteral("destination"), QPointF(0.02, 0.01)},
                                  {QStringLiteral("paused"), true}});
    planner->setSettings(settings);
    planner->restoreNavigation(nullptr, {});
    auto *touch = QTest::createTouchDevice();
    auto *resume = sceneItem(window->contentItem(), QStringLiteral("resumeSavedNavigation"));
    QTRY_VERIFY(resume && resume->isVisible());
    auto *heading = sceneItem(window->contentItem(), QStringLiteral("savedNavigationHeading"));
    QVERIFY(heading && heading->isVisible());
    const auto *accessibleHeading = QAccessible::queryAccessibleInterface(heading);
    QVERIFY(accessibleHeading);
    QCOMPARE(accessibleHeading->role(), QAccessible::Heading);
    QCOMPARE(accessibleHeading->text(QAccessible::Name), QStringLiteral("Resume saved navigation?"));
    window->grabWindow();
    planner->restoreNavigation(nullptr, fix);
    QTRY_VERIFY(planner->guidancePaused());
    QVERIFY(!planner->guiding());
    planner->stopGuidance();
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                  {QStringLiteral("track"), QStringLiteral("missing.gpx")},
                                  {QStringLiteral("segment"), -1}, {QStringLiteral("route"), -1}});
    planner->setSettings(settings);
    planner->restoreNavigation(nullptr, fix);
    QTRY_VERIFY(resume->isVisible());
    window->grabWindow();
    QVERIFY(tapControl(window, touch, resume));
    QVERIFY(planner->resumePending());
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
    auto *discard = sceneItem(window->contentItem(), QStringLiteral("discardSavedNavigation"));
    QTRY_VERIFY(discard && discard->isVisible());
    window->grabWindow();
    saveScreenshot(window, QStringLiteral("phone-navigation-recovery.png"));
    QVERIFY(tapControl(window, touch, discard));
    QTRY_VERIFY(!planner->resumePending());
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));

    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    saveMissingSegment(directory, tracks, settings);
    if (QTest::currentTestFailed())
        return;
    planner->setSettings(settings);
    planner->restoreNavigation(&tracks, fix);
    QTRY_VERIFY(planner->resumePending());
    QTRY_VERIFY(!planner->resumeProblem().isEmpty());
    restoreSecondSegment(directory, tracks);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(resume->isVisible());
    window->grabWindow();
    saveScreenshot(window, QStringLiteral("phone-gpx-resume-retry.png"));
    QVERIFY(tapControl(window, touch, resume));
    QTRY_VERIFY(planner->guidancePaused());
    QVERIFY(planner->followingTrack());
    QCOMPARE(planner->trackSelection().segment, 1);

    const auto notificationAction = [&notificationFixture](const QString &actionName) {
        QVERIFY(QMetaObject::invokeMethod(notificationFixture.get(), "action",
                                         Q_ARG(QString, QStringLiteral("navigation")),
                                         Q_ARG(QString, actionName)));
    };
    const auto actions = [&notificationFixture] {
        return notificationFixture->property("navigationActions").value<QJSValue>().toVariant().toStringList();
    };
    QTRY_VERIFY(actions().contains(QStringLiteral("resume")));
    QCOMPARE(notificationFixture->property("navigationStatus").toString(), QStringLiteral("Paused"));
    window->close();
    const auto keepRunning = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("keepRunningInBackground"));
    };
    QTRY_VERIFY(keepRunning() && keepRunning()->isVisible() && keepRunning()->isEnabled());
    window->grabWindow();
    QVERIFY(tapControl(window, touch, keepRunning()));
    QTRY_VERIFY(!window->isVisible());
    notificationAction(QStringLiteral("resume"));
    QTRY_VERIFY(planner->guiding());
    QTRY_VERIFY(actions().contains(QStringLiteral("pause")));
    QVERIFY(!window->isVisible());
    notificationAction(QStringLiteral("pause"));
    QTRY_VERIFY(planner->guidancePaused());
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));

    QVERIFY(QMetaObject::invokeMethod(notificationFixture.get(), "unavailable",
                                     Q_ARG(QString, QStringLiteral("No notification service"))));
    QTRY_VERIFY(window->isVisible());
    window->close();
    QTRY_VERIFY(keepRunning() && keepRunning()->isVisible() && !keepRunning()->isEnabled());
    QVERIFY(planner->guidancePaused());
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
    auto *closeDialog = window->findChild<QObject *>(QStringLiteral("backgroundCloseDialog"));
    QVERIFY(closeDialog && QMetaObject::invokeMethod(closeDialog, "close"));

    notificationAction(QStringLiteral("stop"));
    QTRY_VERIFY(!planner->guiding() && !planner->guidancePaused());
    QTRY_VERIFY(actions().isEmpty());
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));
    QVERIFY(window->close());
    QTRY_VERIFY(!window->isVisible());
}

void MapViewTest::snapToRoadProjection()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("snap.ini")), QSettings::IniFormat);
    const auto source = directory.filePath(QStringLiteral("route.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(source, QByteArrayLiteral(
        R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.01"/></trkseg></trk></gpx>)")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    RoutePlanner planner;
    planner.setSettings(settings);
    QVERIFY(planner.snapToRoad());
    planner.setProfile(QStringLiteral("boat"));
    QVERIFY(!planner.snapToRoad());
    planner.setProfile(QStringLiteral("car"));
    QVERIFY(planner.followTrack(&tracks, 0, -1, -1, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QGeoPositionInfo fix({0.0001, 0.005}, QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    bool projected = true;
    QCOMPARE(planner.displayPosition(fix, &projected), fix);
    QVERIFY(!projected);
    planner.startGuidance();
    planner.updatePosition(fix);
    const auto snapped = planner.displayPosition(fix, &projected);
    QVERIFY(projected);
    QVERIFY(snapped.coordinate().distanceTo(fix.coordinate()) > 10);
    QVERIFY(std::abs(snapped.coordinate().latitude()) < 0.000001);
    QCOMPARE(snapped.attribute(QGeoPositionInfo::HorizontalAccuracy), 10.0);
    planner.setSnapToRoad(false);
    QCOMPARE(planner.displayPosition(fix, &projected), fix);
    QVERIFY(!projected);
    RoutePlanner restored;
    restored.setSettings(settings);
    QVERIFY(!restored.snapToRoad());
    restored.setProfile(QStringLiteral("bicycle"));
    QVERIFY(restored.snapToRoad());
    planner.setSnapToRoad(true);
    QGeoPositionInfo onRoad({0, 0.005}, fix.timestamp().addSecs(1));
    onRoad.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    planner.updatePosition(onRoad);
    const auto onRoadDisplay = planner.displayPosition(onRoad, &projected);
    QVERIFY(projected);
    QVERIFY(onRoadDisplay.coordinate().distanceTo(onRoad.coordinate()) < 0.1);
    planner.setSnapToRoad(false);
    QCOMPARE(planner.displayPosition(onRoad, &projected), onRoad);
    QVERIFY(!projected);
    planner.setSnapToRoad(true);
    planner.setOffRouteRecalculation(false);
    QGeoPositionInfo far({0.003, 0.005}, fix.timestamp().addSecs(2));
    far.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    planner.updatePosition(far);
    QCOMPARE(planner.guidance(), QStringLiteral("Off route"));
    QCOMPARE(planner.displayPosition(far, &projected), far);
    QVERIFY(!projected);
    planner.stopGuidance();
    QCOMPARE(planner.displayPosition(fix), fix);
}

void MapViewTest::recalculatesWrongDirectionIndependently()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("reverse.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(source, QByteArrayLiteral(
        R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.01"/></trkseg></trk></gpx>)")));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    RoutePlanner planner;
    QVERIFY(planner.followTrack(&tracks, 0, -1, -1, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    planner.setOffRouteRecalculation(false);
    planner.setWrongDirectionRecalculation(false);
    QGeoPositionInfo fix({0, 0.005}, QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    fix.setAttribute(QGeoPositionInfo::Direction, 89);
    planner.updatePosition(fix);
    planner.setVoiceMuted(true);
    planner.m_deviationAnnouncements.m_repeatAfter = 60000;
    fix.setAttribute(QGeoPositionInfo::Direction, 270);
    planner.updatePosition(fix);
    QVERIFY(planner.guidance() != QStringLiteral("Recalculating route…"));
    QCOMPARE(planner.m_deviationAnnouncements.m_repeatAfter, 60000);
    planner.setWrongDirectionRecalculation(true);
    fix.setAttribute(QGeoPositionInfo::Direction, 90);
    planner.updatePosition(fix);
    QVERIFY(planner.guidance() != QStringLiteral("Recalculating route…"));
    fix.setAttribute(QGeoPositionInfo::Direction, 270);
    planner.updatePosition(fix);
    QCOMPARE(planner.guidance(), QStringLiteral("Recalculating route…"));
    QCOMPARE(planner.m_deviationAnnouncements.m_repeatAfter, 60000);
}

static void finishFailedReroute(QPromise<RouteProvider::Route> &pending)
{
    RouteProvider::Route canceledResult;
    canceledResult.error = QStringLiteral("canceled result");
    pending.addResult(canceledResult);
    pending.finish();
}

static void beginOfflineGuidanceRoute(RoutePlanner &planner, const QUrl &fixture,
                                      const QPointF &start, const QPointF &end)
{
    planner.setMaps({fixture});
    planner.begin();
    planner.choosePoint(start);
    planner.choosePoint(end);
    QTRY_COMPARE_WITH_TIMEOUT(planner.state(), RoutePlanner::Ready, 15000);
}

void MapViewTest::recalculatesAnOfflineRoute()
{
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF start(24.159547, 56.92607);
    const QPointF end(24.169659, 56.923128);
    RoutePlanner planner;
    beginOfflineGuidanceRoute(planner, fixture, start, end);
    if (QTest::currentTestFailed())
        return;
    const auto original = planner.points();
    planner.startGuidance();

    QGeoPositionInfo offRoute({56.96, 24.15}, QDateTime::currentDateTimeUtc());
    offRoute.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    planner.setOffRouteRecalculation(false);
    planner.updatePosition(offRoute);
    QCOMPARE(planner.guidance(), QStringLiteral("Off route"));
    QCOMPARE(planner.points(), original);
    planner.setOffRouteRecalculation(true);
    QSignalSpy rerouteFailures(&planner, &RoutePlanner::rerouteFailed);
    planner.updatePosition(offRoute);
    QCOMPARE(planner.state(), RoutePlanner::Ready);
    QVERIFY(planner.guiding());
    QCOMPARE(planner.guidance(), QStringLiteral("Recalculating route…"));
    QCOMPARE(planner.points(), original);
    QTRY_COMPARE_WITH_TIMEOUT(planner.guidance(), QStringLiteral("Off route"), 15000);
    QCOMPARE(planner.points(), original);
    QTRY_COMPARE_WITH_TIMEOUT(rerouteFailures.size(), 1, 15000);
    QVERIFY(!rerouteFailures.first().first().toString().isEmpty());
    QVERIFY(planner.guiding());

    planner.stopGuidance();
    planner.startGuidance();
    planner.updatePosition(offRoute);
    QCOMPARE(planner.guidance(), QStringLiteral("Recalculating route…"));
    planner.clear();
    QCOMPARE(planner.state(), RoutePlanner::Idle);
    QVERIFY(!planner.guiding());
    QVERIFY(planner.points().isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(!planner.m_calculationLifecycle.scheduler.m_busy, 15000);
    QCOMPARE(rerouteFailures.size(), 1); // The cleared calculation must not report an error.
    planner.begin();
    planner.choosePoint(end);
    planner.choosePoint(start);
    QTRY_COMPARE_WITH_TIMEOUT(planner.state(), RoutePlanner::Ready, 15000);
    QVERIFY(QLineF(planner.points().constLast(), start).length() < 0.001);
}

void TrackTargetTest::discardsHeldRerouteAfterClear()
{
    // Hold a failed result at the existing watcher boundary until after clear,
    // independent of worker scheduling and map fixture speed.
    RoutePlanner canceled;
    canceled.m_result.m_route.points = {{0, 0}, {0, 0.02}};
    canceled.m_result.m_route.distance = 2224;
    canceled.m_state = RoutePlanner::Ready;
    canceled.startGuidance();
    QSignalSpy canceledFailures(&canceled, &RoutePlanner::rerouteFailed);
    QPromise<RouteProvider::Route> pending;
    pending.start();
    auto &lifecycle = canceled.m_calculationLifecycle;
    auto &scheduler = lifecycle.scheduler;
    QSignalSpy published(&scheduler, &RouteCalculationScheduler::resultReady);
    QSignalSpy replacements(&scheduler, &RouteCalculationScheduler::replacementRequested);
    QVERIFY(published.isValid() && replacements.isValid() && canceledFailures.isValid());
    QVERIFY(lifecycle.reroute.begin(false, true, true, false, false, false, scheduler));
    scheduler.schedule(RouteCalculationScheduler::Request::Reroute, [&] { return pending.future(); });
    const auto progress = scheduler.progress();
    QVERIFY(scheduler.busy() && progress && !progress->cancelled);
    canceled.clear();
    QVERIFY(scheduler.busy());
    QVERIFY(!lifecycle.reroute.active());
    QVERIFY(progress->cancelled);
    finishFailedReroute(pending);
    QTRY_VERIFY_WITH_TIMEOUT(!scheduler.busy(), 15000);
    QVERIFY(published.isEmpty());
    QVERIFY(replacements.isEmpty());
    QVERIFY(canceledFailures.isEmpty());
    QVERIFY(canceled.points().isEmpty());
}
