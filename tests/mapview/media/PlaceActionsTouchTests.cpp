#include "mapview/media/MediaNotesTest.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "location/MapLocation.h"

#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QImage>
#include <QStyleHints>
#include <QtTest>

using namespace MapViewTestSupport;

namespace {
struct PlaceActionsFixture {
    QQmlApplicationEngine engine;
    QQuickWindow *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    MapView *map = window ? window->findChild<MapView *>() : nullptr;
    QObject *panel = window ? window->findChild<QObject *>(QStringLiteral("placePanel")) : nullptr;
    QObject *sheet = window ? window->findChild<QObject *>(QStringLiteral("placeActionsSheet")) : nullptr;
    QObject *drag = window ? window->findChild<QObject *>(QStringLiteral("testMapDragHandler")) : nullptr;

    void restoreMap()
    {
        map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    }
};

void selectPlaceWithHold(QQuickWindow *window, MapView *map, QPointingDevice *touch, const QPoint &point)
{
    QSignalSpy selected(map, &MapView::mapPointSelected);
    QVERIFY(selected.isValid());
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 200);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_COMPARE(selected.size(), 1);
}

void beginHeldPinch(QQuickWindow *window, QPointingDevice *touch, const QPoint &origin)
{
    QTest::touchEvent(window, touch).press(0, origin - QPoint(30, 0), window)
            .press(1, origin + QPoint(30, 0), window);
    for (int step = 1; step <= 5; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, origin - QPoint(30 + step * 8, 0), window)
                .move(1, origin + QPoint(30 + step * 8, 0), window);
    }
}
}

void MediaNotesTest::placeActionsTransitionControl_data()
{
    QTest::addColumn<int>("mode");
    QTest::newRow("active-drag") << 0;
    QTest::newRow("dismiss-held-touch") << 1;
    QTest::newRow("animated-transition") << 2;
}

void MediaNotesTest::placeActionsTransitionControl()
{
    QFETCH(int, mode);
    PlaceActionsFixture fixture;
    auto &[engine, window, map, panel, sheet, drag] = fixture;
    QVERIFY(window);
    QVERIFY(map && panel && sheet && drag);
    auto *coordinator = map->findChild<QObject *>(QStringLiteral("testMapGestureCoordinator"));
    QVERIFY(coordinator);
    QCOMPARE(coordinator->property("mapView").value<QObject *>(), static_cast<QObject *>(map));
    QCOMPARE(coordinator->property("dragHandler").value<QObject *>(), drag);
    QCOMPARE(coordinator->property("pinchHandler").value<QObject *>(), map->findChild<QObject *>(QStringLiteral("testMapPinchHandler")));
    QCOMPARE(coordinator->property("firstTouchHandler").value<QObject *>(), map->findChild<QObject *>(QStringLiteral("testMapFirstTouchHandler")));
    QCOMPARE(coordinator->property("secondTouchHandler").value<QObject *>(), map->findChild<QObject *>(QStringLiteral("testMapSecondTouchHandler")));
    QCOMPARE(coordinator->property("placeActionsPanel").value<QObject *>(), panel);
    auto *measurement = window->findChild<QObject *>(QStringLiteral("measureRoutePanel"));
    QVERIFY(measurement);
    QVERIFY(!coordinator->property("measuring").toBool());
    QVERIFY(measurement->setProperty("active", true));
    QTRY_VERIFY(coordinator->property("measuring").toBool());
    QVERIFY(measurement->setProperty("active", false));
    QTRY_VERIFY(!coordinator->property("measuring").toBool());
    QVERIFY(coordinator->property("pinchHandler").value<QObject *>());
    QVERIFY(coordinator->property("firstTouchHandler").value<QObject *>());
    QVERIFY(coordinator->property("secondTouchHandler").value<QObject *>());
    fixture.restoreMap();
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    auto *touch = QTest::createTouchDevice();
    const QPoint center(195, 360);
    selectPlaceWithHold(window, map, touch, center);
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(panel->property("opened").toBool());
    QTest::qWait(500);
    if (mode == 0) {
        const QPoint start(195, 150);
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 5; ++step) {
            QTest::qWait(30);
            QTest::touchEvent(window, touch).move(0, start + QPoint(0, step * 20), window);
        }
        QTRY_VERIFY(drag->property("active").toBool());
        QVERIFY(QMetaObject::invokeMethod(sheet, "open"));
        QTRY_VERIFY(sheet->property("visible").toBool());
        QTest::qWait(1000);
        const auto settled = map->center();
        for (int step = 6; step <= 10; ++step) {
            QTest::qWait(30);
            QTest::touchEvent(window, touch).move(0, start + QPoint(0, step * 20), window);
        }
        QTest::touchEvent(window, touch).release(0, start + QPoint(0, 200), window);
        QTRY_VERIFY(!drag->property("active").toBool());
        QTest::qWait(800);
        QCOMPARE(map->center(), settled);
        QVERIFY(sheet->property("visible").toBool());
    } else {
        if (mode == 2) {
            QQmlComponent transition(&engine);
            transition.setData("import QtQuick\nTransition { NumberAnimation { property: 'opacity'; duration: 1500; from: 0; to: 1 } }", QUrl());
            QObject *enter = transition.create();
            QVERIFY2(enter, qPrintable(transition.errorString()));
            enter->setParent(sheet);
            QVERIFY(sheet->setProperty("enter", QVariant::fromValue(enter)));
            QQmlComponent exitTransition(&engine);
            exitTransition.setData("import QtQuick\nTransition { NumberAnimation { property: 'opacity'; duration: 1500; from: 1; to: 0 } }", QUrl());
            QObject *exit = exitTransition.create();
            QVERIFY2(exit, qPrintable(exitTransition.errorString()));
            exit->setParent(sheet);
            QVERIFY(sheet->setProperty("exit", QVariant::fromValue(exit)));
            QVERIFY(sheet->setProperty("closePolicy", 0));
        }
        QVERIFY(QMetaObject::invokeMethod(sheet, "open"));
        QVERIFY(sheet->property("visible").toBool());
        if (mode == 2) {
            QVERIFY(!sheet->property("opened").toBool());
            QVERIFY(!drag->property("enabled").toBool());
            const auto openingCenter = map->center();
            const QPoint inside(195, 40);
            QTest::touchEvent(window, touch).press(0, inside, window);
            for (int step = 1; step <= 4; ++step) {
                QTest::qWait(30);
                QTest::touchEvent(window, touch).move(0, inside + QPoint(0, -step * 20), window);
                QVERIFY(sheet->property("visible").toBool());
                QVERIFY(!sheet->property("opened").toBool());
                QCOMPARE(map->center(), openingCenter);
            }
            QTest::touchEvent(window, touch).release(0, inside + QPoint(0, -80), window);
        }
        QTRY_VERIFY_WITH_TIMEOUT(sheet->property("opened").toBool(), 5000);
        const auto before = map->center();
        const auto priorLocation = panel->property("location");
        const QPoint outside(195, 40);
        QTest::touchEvent(window, touch).press(0, outside, window);
        if (mode == 2) {
            QVERIFY(QMetaObject::invokeMethod(sheet, "close"));
            QVERIFY(sheet->property("visible").toBool());
            QVERIFY(!sheet->property("opened").toBool());
            QVERIFY(!drag->property("enabled").toBool());
        }
        for (int step = 1; step <= 8; ++step) {
            QTest::qWait(30);
            QTest::touchEvent(window, touch).move(0, outside + QPoint(0, step * 20), window);
            if (mode == 2) {
                QVERIFY(sheet->property("visible").toBool());
                QVERIFY(!sheet->property("opened").toBool());
                QCOMPARE(map->center(), before);
            }
        }
        QTest::touchEvent(window, touch).release(0, outside + QPoint(0, 160), window);
        QTRY_VERIFY(!drag->property("active").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(!sheet->property("visible").toBool(), 5000);
        QTest::qWait(800);
        QCOMPARE(map->center(), before);
        QCOMPARE(panel->property("location"), priorLocation);
        QVERIFY(panel->property("opened").toBool());
    }
}

void MediaNotesTest::placeActionsHeldGesture_data()
{
    QTest::addColumn<bool>("pinching");
    QTest::addColumn<bool>("dismissFirst");
    QTest::addColumn<bool>("move");
    QTest::newRow("drag-idle-open") << false << false << false;
    QTest::newRow("drag-move-open") << false << false << true;
    QTest::newRow("drag-idle-dismissed") << false << true << false;
    QTest::newRow("drag-move-dismissed") << false << true << true;
    QTest::newRow("pinch-idle-open") << true << false << false;
    QTest::newRow("pinch-move-open") << true << false << true;
    QTest::newRow("pinch-idle-dismissed") << true << true << false;
    QTest::newRow("pinch-move-dismissed") << true << true << true;
}

void MediaNotesTest::placeActionsHeldGesture()
{
    QFETCH(bool, pinching);
    QFETCH(bool, dismissFirst);
    QFETCH(bool, move);
    PlaceActionsFixture fixture;
    auto &[engine, window, map, panel, sheet, drag] = fixture;
    QVERIFY(window);
    auto *pinch = window->findChild<QObject *>(QStringLiteral("testMapPinchHandler"));
    QVERIFY(map && panel && sheet && drag && pinch);
    QSignalSpy showSpy(sheet, SIGNAL(aboutToShow()));
    QVERIFY(showSpy.isValid());
    fixture.restoreMap();
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    auto *touch = QTest::createTouchDevice();
    const QPoint center(195, 360), origin(195, 150);
    selectPlaceWithHold(window, map, touch, center);
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(panel->property("opened").toBool());
    QTest::qWait(500);
    if (pinching) {
        beginHeldPinch(window, touch, origin);
        QTRY_VERIFY(pinch->property("active").toBool());
    } else {
        QTest::touchEvent(window, touch).press(0, origin, window);
        for (int step = 1; step <= 5; ++step) {
            QTest::qWait(30);
            QTest::touchEvent(window, touch).move(0, origin + QPoint(0, step * 20), window);
        }
        QTRY_VERIFY(drag->property("active").toBool());
    }
    QVERIFY(QMetaObject::invokeMethod(sheet, "open"));
    QTRY_VERIFY(sheet->property("visible").toBool());
    QTRY_VERIFY(sheet->property("opened").toBool());
    QCOMPARE(showSpy.size(), 1);
    if (dismissFirst) {
        QVERIFY(QMetaObject::invokeMethod(sheet, "close"));
        QTRY_VERIFY(!sheet->property("visible").toBool());
    }
    // Fixed wait only; this does not prove the asynchronous renderer is settled.
    QTest::qWait(1000);
    const auto before = map->center();
    const auto zoomBefore = map->zoom();
    for (int step = 6; step <= 10; ++step) {
        QTest::qWait(30);
        if (move) {
            if (pinching)
                QTest::touchEvent(window, touch).move(0, origin - QPoint(30 + step * 8, 0), window)
                        .move(1, origin + QPoint(30 + step * 8, 0), window);
            else
                QTest::touchEvent(window, touch).move(0, origin + QPoint(0, step * 20), window);
        }
    }
    const int last = move ? 10 : 5;
    if (pinching)
        QTest::touchEvent(window, touch).release(0, origin - QPoint(30 + last * 8, 0), window)
                .release(1, origin + QPoint(30 + last * 8, 0), window);
    else
        QTest::touchEvent(window, touch).release(0, origin + QPoint(0, last * 20), window);
    QTRY_VERIFY(!drag->property("active").toBool());
    QTRY_VERIFY(!pinch->property("active").toBool());
    QTest::qWait(800);
    const auto after = map->center();
    const auto zoomAfter = map->zoom();
    if (!dismissFirst) {
        QVERIFY(sheet->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(sheet, "close"));
        QTRY_VERIFY(!sheet->property("visible").toBool());
    }
    QVERIFY(panel->setProperty("opened", false));
    QTRY_VERIFY(!panel->property("opened").toBool());
    QTRY_VERIFY(drag->property("enabled").toBool());
    QTest::qWait(800);
    const auto bareBefore = map->center();
    QTest::touchEvent(window, touch).press(0, origin, window);
    for (int step = 1; step <= 8; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, origin + QPoint(0, step * 20), window);
    }
    QTRY_VERIFY(drag->property("active").toBool());
    QTest::touchEvent(window, touch).release(0, origin + QPoint(0, 160), window);
    QTRY_VERIFY(!drag->property("active").toBool());
    QTRY_VERIFY(map->center() != bareBefore);
    QTest::qWait(800);
    const auto bareZoom = map->zoom();
    QTest::touchEvent(window, touch).press(0, origin - QPoint(30, 0), window)
            .press(1, origin + QPoint(30, 0), window);
    for (int step = 1; step <= 10; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, origin - QPoint(30 + step * 8, 0), window)
                .move(1, origin + QPoint(30 + step * 8, 0), window);
    }
    QTRY_VERIFY(pinch->property("active").toBool());
    QTest::touchEvent(window, touch).release(0, origin - QPoint(110, 0), window)
            .release(1, origin + QPoint(110, 0), window);
    QTRY_VERIFY(!pinch->property("active").toBool());
    QTRY_VERIFY(map->zoom() != bareZoom);
    QCOMPARE(after, before);
    QCOMPARE(zoomAfter, zoomBefore);
}

void MediaNotesTest::placeActionsPartialRelease_data()
{
    QTest::addColumn<int>("released");
    QTest::newRow("first") << 0;
    QTest::newRow("second") << 1;
}

void MediaNotesTest::placeActionsPartialRelease()
{
    QFETCH(int, released);
    PlaceActionsFixture fixture;
    auto &[engine, window, map, panel, sheet, drag] = fixture;
    QVERIFY(window);
    auto *pinch = window->findChild<QObject *>(QStringLiteral("testMapPinchHandler"));
    QVERIFY(map && panel && sheet && pinch && drag);
    fixture.restoreMap();
    QTRY_VERIFY(map->mapAvailable());
    auto *touch = QTest::createTouchDevice();
    const QPoint center(195, 360), origin(195, 150);
    selectPlaceWithHold(window, map, touch, center);
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(panel->property("opened").toBool());
    QTest::qWait(500);
    const QPoint first = origin - QPoint(70, 0), second = origin + QPoint(70, 0);
    beginHeldPinch(window, touch, origin);
    QTRY_VERIFY(pinch->property("active").toBool());
    QVERIFY(QMetaObject::invokeMethod(sheet, "open"));
    QTRY_VERIFY(sheet->property("opened").toBool());
    QTest::qWait(1000);
    MapLocation location;
    location.beginSimulation();
    map->setLocation(&location);
    location.recenter();
    QVERIFY(location.following());
    map->setDistanceByTap(true);
    map->measureTwoFingerTap(QPointF(120, 100), QPointF(260, 100));
    QTRY_VERIFY(map->rulerDistance() > 0);
    const auto ruler = map->rulerDistance();
    const auto before = map->center();
    const auto zoom = map->zoom();
    const int remaining = 1 - released;
    const QPoint releasePoint = released == 0 ? first : second;
    const QPoint remainingPoint = remaining == 0 ? first : second;
    QTest::touchEvent(window, touch).release(released, releasePoint, window)
            .stationary(remaining);
    QVERIFY(QMetaObject::invokeMethod(sheet, "close"));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    for (int step = 1; step <= 8; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(remaining, remainingPoint + QPoint(0, step * 15), window);
    }
    QTest::touchEvent(window, touch).release(remaining, remainingPoint + QPoint(0, 120), window);
    QTRY_VERIFY(!pinch->property("active").toBool());
    QTRY_VERIFY(!drag->property("active").toBool());
    QTest::qWait(800);
    QCOMPARE(map->center(), before);
    QCOMPARE(map->zoom(), zoom);
    QCOMPARE(map->rulerDistance(), ruler);
    QVERIFY(location.following());
    map->setLocation(nullptr);
    QVERIFY(panel->setProperty("opened", false));
    QTRY_VERIFY(!panel->property("opened").toBool());
    const auto freshBefore = map->center();
    QTest::touchEvent(window, touch).press(0, origin, window);
    for (int step = 1; step <= 8; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, origin + QPoint(0, step * 20), window);
    }
    QTest::touchEvent(window, touch).release(0, origin + QPoint(0, 160), window);
    QTRY_VERIFY(map->center() != freshBefore);
}

void MediaNotesTest::placeActionsFreshSheetPinch()
{
    PlaceActionsFixture fixture;
    auto &[engine, window, map, panel, sheet, drag] = fixture;
    QVERIFY(window);
    auto *scroll = window->findChild<QQuickItem *>(QStringLiteral("placeActionsScroll"));
    auto *pinch = window->findChild<QObject *>(QStringLiteral("testMapPinchHandler"));
    QVERIFY(map && panel && sheet && scroll && pinch);
    fixture.restoreMap();
    QTRY_VERIFY(map->mapAvailable());
    auto *touch = QTest::createTouchDevice();
    const QPoint center(195, 360);
    selectPlaceWithHold(window, map, touch, center);
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(panel->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(sheet, "open"));
    QTRY_VERIFY(sheet->property("opened").toBool());
    QVERIFY(scroll->isVisible());
    MapLocation location;
    location.beginSimulation();
    map->setLocation(&location);
    location.recenter();
    QVERIFY(location.following());
    map->setDistanceByTap(true);
    map->measureTwoFingerTap(QPointF(120, 100), QPointF(260, 100));
    QTRY_VERIFY(map->rulerDistance() > 0);
    const auto ruler = map->rulerDistance();
    const auto before = map->center();
    const auto zoom = map->zoom();
    const auto origin = scroll->mapToScene(QPointF(scroll->width() / 2, scroll->height() / 2)).toPoint();
    QVERIFY(origin.x() > 100 && origin.x() < window->width() - 100);
    QVERIFY(origin.y() > 0 && origin.y() < window->height());
    QTest::touchEvent(window, touch).press(0, origin - QPoint(30, 0), window)
            .press(1, origin + QPoint(30, 0), window);
    for (int step = 1; step <= 7; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, origin - QPoint(30 + step * 8, 0), window)
                .move(1, origin + QPoint(30 + step * 8, 0), window);
    }
    QTest::touchEvent(window, touch).release(0, origin - QPoint(86, 0), window)
            .release(1, origin + QPoint(86, 0), window);
    QTest::qWait(500);
    QVERIFY(sheet->property("visible").toBool());
    QCOMPARE(map->rulerDistance(), ruler);
    QCOMPARE(map->center(), before);
    QCOMPARE(map->zoom(), zoom);
    QVERIFY(location.following());
    map->setLocation(nullptr);
}

void MediaNotesTest::placeActionsTouchCancel()
{
    PlaceActionsFixture fixture;
    auto &[engine, window, map, panel, sheet, drag] = fixture;
    QVERIFY(window);
    auto *pinch = window->findChild<QObject *>(QStringLiteral("testMapPinchHandler"));
    QVERIFY(map && panel && sheet && pinch && drag);
    fixture.restoreMap();
    QTRY_VERIFY(map->mapAvailable());
    auto *touch = QTest::createTouchDevice();
    const QPoint center(195, 360), origin(195, 150);
    selectPlaceWithHold(window, map, touch, center);
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(panel->property("opened").toBool());
    QTest::qWait(500);
    beginHeldPinch(window, touch, origin);
    QTRY_VERIFY(pinch->property("active").toBool());
    // Touch updates can be compressed until the next frame. Before injecting a
    // cancel directly into the window, observe the final sample in both
    // passive touch handlers rather than canceling with an update still queued.
    const QPointF finalFirst = origin - QPoint(70, 0);
    const QPointF finalSecond = origin + QPoint(70, 0);
    QTRY_VERIFY((map->property("rulerFirst").toPointF() == finalFirst
                 && map->property("rulerSecond").toPointF() == finalSecond)
                || (map->property("rulerFirst").toPointF() == finalSecond
                    && map->property("rulerSecond").toPointF() == finalFirst));
    QVERIFY(pinch->property("active").toBool());
    QVERIFY(QMetaObject::invokeMethod(sheet, "open"));
    QTRY_VERIFY(sheet->property("opened").toBool());
    QTouchEvent cancel(QEvent::TouchCancel, touch);
    QCoreApplication::sendEvent(window, &cancel);
    QTRY_VERIFY(!pinch->property("active").toBool());
    QTRY_VERIFY(!drag->property("active").toBool());
    QVERIFY(QMetaObject::invokeMethod(sheet, "close"));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QVERIFY(panel->setProperty("opened", false));
    QTRY_VERIFY(!panel->property("opened").toBool());
    QTest::qWait(800);
    QVERIFY(!drag->property("active").toBool());
    QVERIFY(!map->property("mapGestureBegun").toBool());
    const auto fresh = map->center();
    QTest::touchEvent(window, touch).press(0, origin, window);
    const auto pressed = map->center();
    for (int step = 1; step <= 8; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, origin + QPoint(0, step * 20), window);
    }
    const bool dragging = drag->property("active").toBool() && map->property("mapGestureBegun").toBool();
    const auto dragged = map->center();
    QTest::touchEvent(window, touch).release(0, origin + QPoint(0, 160), window);
    QCOMPARE(pressed, fresh);
    QVERIFY(dragging);
    QVERIFY(dragged != fresh);
    QTRY_VERIFY(!drag->property("active").toBool() && !map->property("mapGestureBegun").toBool());
    QTRY_VERIFY(map->center() != fresh);
}

void MediaNotesTest::placeActionsDragPinchHandoff()
{
    PlaceActionsFixture fixture;
    auto &[engine, window, map, panel, sheet, drag] = fixture;
    QVERIFY(window);
    auto *pinch = window->findChild<QObject *>(QStringLiteral("testMapPinchHandler"));
    QVERIFY(map && drag && pinch);
    fixture.restoreMap();
    QTRY_VERIFY(map->mapAvailable());
    MapLocation location;
    location.beginSimulation();
    map->setLocation(&location);
    location.recenter();
    QVERIFY(location.following());
    map->setDistanceByTap(true);
    map->measureTwoFingerTap(QPointF(120, 100), QPointF(260, 100));
    QTRY_VERIFY(map->rulerDistance() > 0);
    auto *touch = QTest::createTouchDevice();
    const QPoint start(140, 180);
    QTest::touchEvent(window, touch).press(0, start, window);
    for (int step = 1; step <= 5; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, start + QPoint(0, step * 12), window);
    }
    QTRY_VERIFY(drag->property("active").toBool());
    QCOMPARE(map->rulerDistance(), 0.0);
    QVERIFY(!location.following());
    const QPoint first = start + QPoint(0, 60), second = first + QPoint(80, 0);
    QTest::touchEvent(window, touch).stationary(0).press(1, second, window);
    for (int step = 1; step <= 5; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, first - QPoint(step * 6, 0), window)
                .move(1, second + QPoint(step * 6, 0), window);
    }
    QTRY_VERIFY(pinch->property("active").toBool());
    QTest::touchEvent(window, touch).stationary(0).release(1, second + QPoint(30, 0), window);
    QTRY_VERIFY(!pinch->property("active").toBool());
    for (int step = 1; step <= 8; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, first - QPoint(30, 0) + QPoint(0, step * 12), window);
    }
    QTest::touchEvent(window, touch).release(0, first - QPoint(30, 0) + QPoint(0, 96), window);
    QTRY_VERIFY(!drag->property("active").toBool());
    map->setLocation(nullptr);
}

static void verifyDesktopChooser(QQuickWindow *window, QObject *chooser, QObject *sheet)
{
    const QStringList expected{
        QStringLiteral("saveWaypointAtPlace"), QStringLiteral("recordAudioNoteAtPlace"),
        QStringLiteral("takePhotoNoteAtPlace"), QStringLiteral("recordVideoNoteAtPlace"),
        QStringLiteral("addOsmNote"), QStringLiteral("editOsmPoi"),
        QStringLiteral("deleteOsmPoi"), QStringLiteral("measureFromPlace"),
        QStringLiteral("routeFromPlace"), QStringLiteral("searchNearbyPlace"),
        QStringLiteral("addRouteStop"), QStringLiteral("avoidRoadAtPlace")};
    QCOMPARE(chooser->property("desktopActionOrder").toString().split(','), expected);
    QVERIFY(window->findChild<QObject *>(QStringLiteral("saveWaypointAtPlace")));
    QVERIFY(QMetaObject::invokeMethod(chooser, "open"));
    QTRY_VERIFY(sheet->property("opened").toBool());
    QTRY_VERIFY(sheet->property("activeFocus").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!sheet->property("opened").toBool());
}

static void clickAboveChooser(QQuickWindow *window, QObject *sheet)
{
    const int popupY = qRound(sheet->property("y").toReal());
    QVERIFY(popupY > 0);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, QPoint(10, popupY - 4));
    QTRY_VERIFY(!sheet->property("opened").toBool());
}

void MediaNotesTest::placeActionsDesktopChooserLifecycle()
{
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 1100},
                                           {QStringLiteral("height"), 720}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *panel = window->findChild<QObject *>(QStringLiteral("placePanel"));
    auto *chooser = window->findChild<QObject *>(QStringLiteral("placeActionChooser"));
    auto *sheet = window->findChild<QObject *>(QStringLiteral("placeActionsSheet"));
    auto *insertStopDialog = window->findChild<QObject *>(QStringLiteral("insertStopDialog"));
    QVERIFY(map && panel && chooser && sheet && insertStopDialog);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());

    auto *touch = QTest::createTouchDevice();
    const QPoint position = sceneCenter(map) + QPoint(40, 35);
    selectPlaceWithHold(window, map, touch, position);
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(panel->property("opened").toBool());
    QVERIFY(!panel->property("compactLayout").toBool());

    verifyDesktopChooser(window, chooser, sheet);
    if (QTest::currentTestFailed())
        return;
    panel->setProperty("compactLayout", true);
    QTRY_VERIFY(panel->property("compactLayout").toBool());
    QVERIFY(QMetaObject::invokeMethod(chooser, "open"));
    QTRY_VERIFY(sheet->property("opened").toBool());
    QImage loadedGlyph;
    QVERIFY2(loadedGlyph.load(QStringLiteral(":/qt/qml/Osmlin/place-waypoint.svg")),
             "The bundled waypoint chooser glyph must be loadable");
    QVERIFY(!loadedGlyph.isNull());
    QVERIFY(QMetaObject::invokeMethod(sheet, "close"));
    QTRY_VERIFY(!sheet->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(chooser, "open"));
    QTRY_VERIFY(sheet->property("opened").toBool());
    auto *closeButton = window->findChild<QObject *>(QStringLiteral("closePlaceActions"));
    QVERIFY(closeButton);
    QVERIFY(QMetaObject::invokeMethod(closeButton, "click"));
    QTRY_VERIFY(!sheet->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(chooser, "open"));
    QTRY_VERIFY(sheet->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(panel, "dismiss"));
    QTRY_VERIFY(!sheet->property("opened").toBool());
    QTRY_VERIFY(!insertStopDialog->property("opened").toBool());
    panel->setProperty("compactLayout", false);
    QTRY_VERIFY(!panel->property("compactLayout").toBool());

    const auto replacement = QVariant::fromValue(QVariantMap{});
    QVERIFY(QMetaObject::invokeMethod(panel, "show", Q_ARG(QPointF, QPointF(24.1601, 56.9265)),
                                      Q_ARG(QString, QStringLiteral("replacement")),
                                      Q_ARG(QString, QStringLiteral("replacement")),
                                      Q_ARG(bool, false), Q_ARG(QVariant, replacement)));
    QTRY_VERIFY(!sheet->property("opened").toBool());
    QCOMPARE(panel->property("placeName").toString(), QStringLiteral("replacement"));
    QCOMPARE(panel->property("location").toPointF(), QPointF(24.1601, 56.9265));

    QVERIFY(QMetaObject::invokeMethod(chooser, "open"));
    QTRY_VERIFY(sheet->property("opened").toBool());
    clickAboveChooser(window, sheet);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QMetaObject::invokeMethod(chooser, "open"));
    QTRY_VERIFY(sheet->property("opened").toBool());
    QSignalSpy desktopSelectionClosed(sheet, SIGNAL(closed()));
    QVERIFY(QMetaObject::invokeMethod(panel, "show", Q_ARG(QPointF, QPointF(24.1601, 56.9265)),
                                      Q_ARG(QString, QStringLiteral("replacement")),
                                      Q_ARG(QString, QStringLiteral("replacement")),
                                      Q_ARG(bool, false), Q_ARG(QVariant, replacement)));
    QTRY_VERIFY(panel->property("opened").toBool());
    QCOMPARE(panel->property("placeName").toString(), QStringLiteral("replacement"));
    QCOMPARE(panel->property("location").toPointF(), QPointF(24.1601, 56.9265));
    QTRY_VERIFY(desktopSelectionClosed.count() > 0);
    QTRY_VERIFY(!sheet->property("opened").toBool());
    QTRY_VERIFY(!insertStopDialog->property("opened").toBool());

    QObject *routeStopAction = window->findChild<QObject *>(QStringLiteral("addRouteStop"));
    QVERIFY(routeStopAction);
    QVERIFY(QMetaObject::invokeMethod(chooser, "open"));
    QTRY_VERIFY(sheet->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(sheet, "close"));
    QVERIFY(QMetaObject::invokeMethod(routeStopAction, "trigger"));
    QTRY_VERIFY(insertStopDialog->property("opened").toBool());
    QCOMPARE(insertStopDialog->property("selectedLocation").toPointF(),
             panel->property("location").toPointF());
    QSignalSpy routeStopRequested(chooser, SIGNAL(routeStopPositionRequested(QPointF,int)));
    QVERIFY(QMetaObject::invokeMethod(insertStopDialog, "requestPosition", Q_ARG(int, 1)));
    QCOMPARE(routeStopRequested.size(), 1);
    QCOMPARE(routeStopRequested.takeFirst().at(0).toPointF(), panel->property("location").toPointF());
    QTRY_VERIFY(!insertStopDialog->property("opened").toBool());

    QVERIFY(QMetaObject::invokeMethod(chooser, "open"));
    QTRY_VERIFY(sheet->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(routeStopAction, "trigger"));
    QTRY_VERIFY(insertStopDialog->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(panel, "show", Q_ARG(QPointF, QPointF(24.162, 56.928)),
                                      Q_ARG(QString, QStringLiteral("next")),
                                      Q_ARG(QString, QStringLiteral("next")),
                                      Q_ARG(bool, false), Q_ARG(QVariant, replacement)));
    QTRY_VERIFY(!sheet->property("opened").toBool());
    QTRY_VERIFY(!insertStopDialog->property("opened").toBool());
    QCOMPARE(panel->property("location").toPointF(), QPointF(24.162, 56.928));
}
