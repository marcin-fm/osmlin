#include "HelpTest.h"
#include "map/MapView.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/desktop/DesktopDrawer.h"
#include "location/MapLocation.h"
#include "mapview/location/TestPositionSource.h"

#include <QElapsedTimer>
#include <QStyleHints>
#include <QMetaEnum>
#include <QtTest>

using namespace MapViewTestSupport;

void HelpTest::pendingMapTapMenuTiming()
{
    auto *device = new TestPositionSource;
    MapLocation location(device);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 853},
                                           {QStringLiteral("height"), 480},
                                           {QStringLiteral("location"), QVariant::fromValue(&location)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(map && drawer);
    const QPointF center(24.159547, 56.92607);
    map->restoreMaps({testMap()}, center, 16);
    QVERIFY(location.startUpdates());
    device->report(center, 1);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16.0f);
    QTRY_VERIFY_WITH_TIMEOUT(hasMapDetail(mapImage(window)), 15000);
    QQuickItem *handle = nullptr;
    QTRY_VERIFY((handle = desktopDrawerHandle(window, drawer)));
    auto *menu = handle->property("menu").value<QObject *>();
    QVERIFY(menu);
    auto *touch = QTest::createTouchDevice();
    QSignalSpy selections(map, &MapView::mapPointSelected);
    QSignalSpy pois(map, &MapView::poiSelected);
    QSignalSpy ruler(map, &MapView::rulerChanged);
    map->setDistanceByTap(true);
    const auto tap = [&](QPoint p, int duration = 0) {
        QTest::touchEvent(window, touch).press(0, p, window);
        if (duration)
            QTest::qWait(duration);
        QTest::touchEvent(window, touch).release(0, p, window);
    };
    const QPoint a(650, 200);
    const int interval = QGuiApplication::styleHints()->mouseDoubleClickInterval();
    for (const auto &test : {qMakePair(a, 0), qMakePair(QPoint(730, 300), 0), qMakePair(a, 50)}) {
        const auto b = test.first;
        QElapsedTimer clock;
        clock.start();
        tap(a, test.second);
        QTRY_VERIFY(map->property("pendingTapValid").toBool());
        QVERIFY(QMetaObject::invokeMethod(menu, "open"));
        QTRY_VERIFY(menu->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(menu, "close"));
        QTRY_VERIFY(!menu->property("visible").toBool());
        QVERIFY2(clock.elapsed() < interval, "menu closed after original single-tap deadline");
        const auto revisionBeforeB = map->rulerRevision();
        tap(b, test.second);
        QVERIFY2(clock.elapsed() < interval, "fresh tap occurred after original deadline");
        QTRY_VERIFY_WITH_TIMEOUT(map->rulerDistance() > 0.0, 5000);
        QTRY_VERIFY(QLineF(map->rulerEnd(), map->mapFromScene(b)).length() < 3.0);
        QTest::qWait(interval + 200);
        QCOMPARE(map->zoom(), 16.0f);
        QCOMPARE(selections.size(), 0);
        QCOMPARE(pois.size(), 0);
        QCOMPARE(map->rulerRevision(), revisionBeforeB + 1);
        const auto endpoint = map->rulerEnd();
        const auto distance = map->rulerDistance();
        QTest::qWait(interval + 200);
        QCOMPARE(map->rulerRevision(), revisionBeforeB + 1);
        QCOMPARE(map->rulerEnd(), endpoint);
        QCOMPARE(map->rulerDistance(), distance);
        map->clearRuler();
        ruler.clear();
    }
    // A real multi-touch sequence needs distinct frames: activation and scale
    // updates are separate events and both must reach the map after dismissal.
    auto *pinch = map->findChild<QObject *>(QStringLiteral("testMapPinchHandler"));
    QVERIFY(pinch);
    const QPoint c(650, 250);
    QTest::touchEvent(window, touch).press(0, c - QPoint(30, 0), window)
                                   .press(1, c + QPoint(30, 0), window);
    QTest::qWait(40);
    QTest::touchEvent(window, touch).move(0, c - QPoint(55, 0), window)
                                   .move(1, c + QPoint(55, 0), window);
    QTRY_VERIFY(pinch->property("active").toBool());
    QTest::qWait(40);
    QTest::touchEvent(window, touch).move(0, c - QPoint(100, 0), window)
                                   .move(1, c + QPoint(100, 0), window);
    QTRY_VERIFY(pinch->property("activeScale").toReal() > 1.0);
    QTest::qWait(40);
    QTest::touchEvent(window, touch).release(0, c - QPoint(100, 0), window)
                                   .release(1, c + QPoint(100, 0), window);
    QTRY_VERIFY(map->zoom() > 16.0f);
}

void HelpTest::wideMenuScrollAndDismissalLeaveMapStill()
{
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 853},
                                           {QStringLiteral("height"), 480}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    auto *help = window->findChild<QObject *>(QStringLiteral("helpAction"));
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(map && drawer && help && panel);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_COMPARE(map->zoom(), 16);
    QTRY_VERIFY_WITH_TIMEOUT(hasMapDetail(mapImage(window)), 15000);
    QQuickItem *handle = nullptr;
    QTRY_VERIFY((handle = desktopDrawerHandle(window, drawer)));
    auto *menu = handle->property("menu").value<QObject *>();
    QVERIFY(menu);
    // The test runner's Fusion style fits all actions in the default window.
    // Constrain the viewport to exercise the same scrolling as a short display.
    QVERIFY(menu->setProperty("height", 180));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QPoint point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto dragAndRelease = [&](QPoint from, QPoint to) {
        for (int step = 1; step <= 10; ++step) {
            QTest::qWait(25);
            QTest::touchEvent(window, touch).move(0, from + (to - from) * step / 10, window);
        }
        QTest::touchEvent(window, touch).release(0, to, window);
    };
    const auto before = map->center();
    QSignalSpy selections(map, &MapView::mapPointSelected);
    QSignalSpy poiSelections(map, &MapView::poiSelected);
    const QPoint mapPoint(650, 200);
    tap(mapPoint);
    QTRY_VERIFY(map->property("pendingTapValid").toBool());
    QVERIFY(QMetaObject::invokeMethod(menu, "open"));
    QTRY_VERIFY(menu->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(menu, "close"));
    QTRY_VERIFY(!menu->property("visible").toBool());
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 200);
    QCOMPARE(selections.size(), 0);
    QCOMPARE(poiSelections.size(), 0);
    QVERIFY(!panel->isVisible());
    QVERIFY(menu->setProperty("height", 180));
    tap(sceneCenter(handle));
    QTRY_VERIFY(menu->property("opened").toBool());
    auto *list = menu->property("contentItem").value<QQuickItem *>();
    QVERIFY(list);
    QTRY_VERIFY(list->property("contentHeight").toReal() > list->height());
    const auto initialY = list->property("contentY").toReal();
    const auto start = list->mapToScene({list->width() / 2, list->height() - 50}).toPoint();
    for (int i = 0; i < 5 && !list->property("atYEnd").toBool(); ++i) {
        QTest::touchEvent(window, touch).press(0, start, window);
        dragAndRelease(start, QPoint(start.x(), 100));
        QTRY_VERIFY(!list->property("moving").toBool());
    }
    QVERIFY(list->property("contentY").toReal() > initialY);
    QVERIFY(list->property("atYEnd").toBool());
    auto *last = desktopDrawerAction(window, help);
    QVERIFY(last && list->contains(list->mapFromScene(sceneCenter(last))));
    QCOMPARE(map->center(), before);

    const QPoint outside(650, 200);
    QVERIFY(!list->contains(list->mapFromScene(outside)));
    tap(outside);
    QTRY_VERIFY(!menu->property("visible").toBool());
    QVERIFY(!panel->isVisible());
    tap(sceneCenter(handle));
    QTRY_VERIFY(menu->property("opened").toBool());
    QTest::touchEvent(window, touch).press(0, outside, window);
    QTRY_VERIFY(!menu->property("visible").toBool());
    const QPoint end(650, 350);
    dragAndRelease(outside, end);
    QVERIFY(!window->grabWindow().isNull());
    QCOMPARE(map->center(), before);
    QVERIFY(selections.isEmpty());
    QVERIFY(!panel->isVisible());

    // Cancel a second dismissal contact, then immediately start a fresh one.
    tap(sceneCenter(handle));
    QTRY_VERIFY(menu->property("opened").toBool());
    QTest::touchEvent(window, touch).press(0, outside, window);
    QTRY_VERIFY(!menu->property("visible").toBool());
    QTouchEvent cancel(QEvent::TouchCancel, touch);
    QCoreApplication::sendEvent(window, &cancel);

    // A new gesture may select a location, and its pane still allows panning.
    QTest::touchEvent(window, touch).press(0, outside, window);
    QTRY_VERIFY_WITH_TIMEOUT(panel->isVisible(), QGuiApplication::styleHints()->mousePressAndHoldInterval() + 3000);
    QTest::touchEvent(window, touch).release(0, outside, window);
    QCOMPARE(selections.count(), 1);
    const auto selectedCenter = map->center();
    QTest::touchEvent(window, touch).press(0, outside, window);
    dragAndRelease(outside, end);
    QTRY_VERIFY(map->center() != selectedCenter);
}

void HelpTest::modalDismissalHeldTouchLeavesMapStill()
{
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 853},
                                           {QStringLiteral("height"), 480}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *dialog = window->findChild<QObject *>(QStringLiteral("displayLanguageDialog"));
    QVERIFY(map && dialog);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    // Test the real dialog with the public close-on-outside policy used by
    // other application dialogs. Fusion closes it without an exit transition.
    const int closeOnPressOutside = dialog->metaObject()->enumerator(
        dialog->metaObject()->indexOfEnumerator("ClosePolicy")).keyToValue("CloseOnPressOutside");
    QVERIFY(closeOnPressOutside > 0);
    QVERIFY(dialog->setProperty("closePolicy", closeOnPressOutside));
    QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *content = dialog->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    const QPoint outside(820, 100), end(820, 300);
    QVERIFY(!content->contains(content->mapFromScene(outside)));
    auto *touch = QTest::createTouchDevice();
    const auto before = map->center();
    QTest::touchEvent(window, touch).press(0, outside, window);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    const auto moveAndRelease = [&] {
        for (int step = 1; step <= 8; ++step) {
            QTest::qWait(20);
            QTest::touchEvent(window, touch).move(0, outside + (end - outside) * step / 8, window);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
    };
    moveAndRelease();
    QVERIFY(!window->grabWindow().isNull());
    QCOMPARE(map->center(), before);
    QTest::touchEvent(window, touch).press(0, outside, window);
    moveAndRelease();
    QTRY_VERIFY(map->center() != before);
}
