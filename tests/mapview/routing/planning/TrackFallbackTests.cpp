#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>

#include "mapview/routing/TrackTargetTest.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "map/MapView.h"
#include "routing/RoutePlanner.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QtTest>

using namespace MapViewTestSupport;

void TrackTargetTest::showsDisconnectedTrackWarning()
{
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({fixture}, {24.1609, 56.92615}, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    auto *planner = map->routePlanner();
    QVERIFY(planner);
    planner->setTrackFromBeginning(true);
    auto *touch = QTest::createTouchDevice();
    auto tap = [&](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };

    // A disconnected GPX remains navigable if no offline connector can be
    // calculated, but the map must not imply that the gap was road-routed.
    auto disconnected = std::make_shared<OsmAnd::GpxDocument>();
    auto disconnectedTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    for (const QList<QPointF> points : {QList<QPointF>{{0, 0}, {0.001, 0}},
                                       QList<QPointF>{{0.003, 0}, {0.004, 0}}}) {
        auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
        for (const auto &point : points) {
            auto entry = std::make_shared<OsmAnd::GpxDocument::WptPt>();
            entry->position = {point.y(), point.x()};
            segment->points.append(entry);
        }
        disconnectedTrack->segments.append(segment);
    }
    disconnected->tracks.append(disconnectedTrack);
    planner->setTrackRouteConnections(true);
    QVERIFY(planner->followTrack({disconnected}, {}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    auto *warning = sceneItem(window->contentItem(), QStringLiteral("trackConnectionWarning"));
    QTRY_VERIFY(warning && warning->isVisible());
    QVERIFY(!planner->routeWarning().isEmpty());
    auto *connectionMode = sceneItem(window->contentItem(), QStringLiteral("trackConnectionMode"));
    QVERIFY(connectionMode && connectionMode->isVisible());
    tap(sceneCenter(connectionMode));
    const auto straightOption = [&] {
        return sceneItem(window->contentItem(), QStringLiteral("trackConnectionOption-0"));
    };
    QTRY_VERIFY(straightOption() && straightOption()->isVisible());
    tap(sceneCenter(straightOption()));
    QTRY_VERIFY(!planner->trackRouteConnections());
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QTRY_VERIFY(!warning->isVisible());
    planner->clear();
}

void TrackTargetTest::restoresOriginalTrackAfterFailedReverse()
{
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({fixture}, {24.1609, 56.92615}, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    auto *planner = map->routePlanner();
    QVERIFY(planner);
    planner->setTrackFromBeginning(true);
    auto *touch = QTest::createTouchDevice();
    auto tap = [&](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };

    planner->setTrackRouteConnections(false);
    QVERIFY(planner->trackRecalculateReverse());
    // Reverse mode on an attached route can recover from a failed recalculation
    // by selecting the original track, and persists for the next selection.
    auto attached = std::make_shared<OsmAnd::GpxDocument>();
    attached->creator = QStringLiteral("OsmAndRouterV2");
    auto attachedTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto attachedSegment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    for (const QPointF point : {QPointF(0, 0), QPointF(0.001, 0)}) {
        auto entry = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        entry->position = {point.y(), point.x()};
        attachedSegment->points.append(entry);
    }
    auto saved = std::make_shared<OsmAnd::GpxDocument::RouteSegment>();
    saved->startTrackPointIndex = QStringLiteral("0");
    saved->length = QStringLiteral("2");
    attachedSegment->routeSegments.append(saved);
    attachedTrack->segments.append(attachedSegment);
    attached->tracks.append(attachedTrack);
    QVERIFY(planner->followTrack({attached}, {}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    auto *reverse = sceneItem(window->contentItem(), QStringLiteral("reverseRoute"));
    QVERIFY(reverse && reverse->isVisible());
    tap(sceneCenter(reverse));
    QTRY_COMPARE(planner->state(), RoutePlanner::Failed);
    auto *reverseMode = sceneItem(window->contentItem(), QStringLiteral("trackReverseMode"));
    QTRY_VERIFY(reverseMode && reverseMode->isVisible());
    tap(sceneCenter(reverseMode));
    const auto originalOption = [&] { return sceneItem(window->contentItem(), QStringLiteral("trackReverseOption-0")); };
    QTRY_VERIFY(originalOption() && originalOption()->isVisible());
    tap(sceneCenter(originalOption()));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(!planner->trackRecalculateReverse());
    QCOMPARE(planner->points(), (QList<QPointF>{{0.001, 0}, {0, 0}}));
    saveScreenshot(window, QStringLiteral("phone-track-reverse-original.png"));
    planner->clear();
    QVERIFY(planner->followTrack({attached}, {}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(!planner->trackRecalculateReverse());
    planner->clear();
}
