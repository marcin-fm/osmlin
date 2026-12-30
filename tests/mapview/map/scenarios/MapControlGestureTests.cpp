#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"

#include <QQuickItem>
#include <QSignalSpy>
#include <QtTest>

using namespace MapViewTestSupport;

void StartupSearchScenariosTest::slidingOffMapControls_data()
{
    QTest::addColumn<QString>("control");
    QTest::addColumn<int>("direction");
    QTest::newRow("3d") << QStringLiteral("mapTilt") << -1;
    QTest::newRow("menu") << QStringLiteral("compactMapMenu") << -1;
    QTest::newRow("directions") << QStringLiteral("compactAction-routeAction") << -1;
    QTest::newRow("search") << QStringLiteral("compactAction-searchAction") << 1;
    QTest::newRow("zoom") << QStringLiteral("mapZoomIn") << -1;
}

void StartupSearchScenariosTest::slidingOffMapControls()
{
    QFETCH(QString, control);
    QFETCH(int, direction);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 360}, {QStringLiteral("height"), 580}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *button = sceneItem(window->contentItem(), control);
    QVERIFY(map && button);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable() && button->isVisible());
    QTRY_COMPARE(map->zoom(), 16);
    QTest::qWait(500);
    QSignalSpy clicks(button, SIGNAL(clicked()));
    QVERIFY(clicks.isValid());
    auto *touch = QTest::createTouchDevice();
    const auto slide = [&](const QPoint &start) {
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 16; ++step) {
            QTest::qWait(20);
            QTest::touchEvent(window, touch).move(0, start + QPoint(0, direction * step * 7), window);
        }
        QTest::touchEvent(window, touch).release(0, start + QPoint(0, direction * 112), window);
        QTest::qWait(500);
    };
    const auto before = map->center();
    slide(sceneCenter(button));
    QCOMPARE(clicks.size(), 0);
    QCOMPARE(map->center(), before);
    QCOMPARE(map->zoom(), 16);
    slide(sceneCenter(map));
    QTRY_VERIFY(map->center() != before);
    QTest::qWait(500);
    const auto location = sceneCenter(button);
    QTest::touchEvent(window, touch).press(0, location, window);
    QTest::touchEvent(window, touch).release(0, location, window);
    QTRY_COMPARE(clicks.size(), 1);
}

void StartupSearchScenariosTest::zoomControlRejectsMapPinch()
{
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *button = sceneItem(window->contentItem(), QStringLiteral("mapZoomIn"));
    auto *pinch = window->findChild<QObject *>(QStringLiteral("testMapPinchHandler"));
    QVERIFY(map && button && pinch);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable() && button->isVisible());
    QTRY_COMPARE(map->zoom(), 16);
    const QPoint center = sceneCenter(button);
    const QPoint first = center - QPoint(7, 0), second = center + QPoint(7, 0);
    QVERIFY(button->contains(button->mapFromScene(first)));
    QVERIFY(button->contains(button->mapFromScene(second)));
    QSignalSpy activation(pinch, SIGNAL(activeChanged()));
    QSignalSpy clicks(button, SIGNAL(clicked()));
    QVERIFY(activation.isValid());
    QVERIFY(clicks.isValid());
    auto *touch = QTest::createTouchDevice();
    QTest::touchEvent(window, touch).press(0, first, window).press(1, second, window);
    for (int step = 1; step <= 8; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, first - QPoint(step * 2, 0), window)
                .move(1, second + QPoint(step * 2, 0), window);
    }
    QTest::touchEvent(window, touch).release(0, first - QPoint(16, 0), window)
            .release(1, second + QPoint(16, 0), window);
    QTest::qWait(500);
    QCOMPARE(activation.size(), 0);
    QVERIFY(clicks.size() <= 1);
    QCOMPARE(map->zoom(), 16 + clicks.size());

    const auto zoomBefore = map->zoom();
    const QPoint exposed = sceneCenter(map);
    QTest::touchEvent(window, touch).press(0, exposed - QPoint(30, 0), window)
            .press(1, exposed + QPoint(30, 0), window);
    for (int step = 1; step <= 8; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, exposed - QPoint(30 + step * 6, 0), window)
                .move(1, exposed + QPoint(30 + step * 6, 0), window);
    }
    QTest::touchEvent(window, touch).release(0, exposed - QPoint(78, 0), window)
            .release(1, exposed + QPoint(78, 0), window);
    QTRY_VERIFY(activation.size() >= 2);
    QTRY_VERIFY(map->zoom() > zoomBefore);
}
void StartupSearchScenariosTest::controlsRemainUsableAfterBrowsing_data()
{
    QTest::addColumn<int>("remainingMovement");
    QTest::newRow("without-pinch") << -1;
    QTest::newRow("pinch-zero-pixel") << 0;
    QTest::newRow("pinch-one-pixel") << 1;
    QTest::newRow("pinch-45-pixels") << 45;
}

void StartupSearchScenariosTest::controlsRemainUsableAfterBrowsing()
{
    QFETCH(int, remainingMovement);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 360}, {QStringLiteral("height"), 620}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *tilt = sceneItem(window->contentItem(), QStringLiteral("mapTilt"));
    auto *menu = sceneItem(window->contentItem(), QStringLiteral("compactMapMenu"));
    auto *drag = window->findChild<QObject *>(QStringLiteral("testMapDragHandler"));
    auto *pinch = window->findChild<QObject *>(QStringLiteral("testMapPinchHandler"));
    QVERIFY(map && tilt && menu && drag && pinch);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable() && tilt->isVisible() && menu->isVisible());
    QSignalSpy tiltClicks(tilt, SIGNAL(clicked()));
    QSignalSpy menuClicks(menu, SIGNAL(clicked()));
    QVERIFY(tiltClicks.isValid() && menuClicks.isValid());
    auto *touch = QTest::createTouchDevice();
    const QPoint center = sceneCenter(map);
    auto tap = [&](QQuickItem *item) {
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window).commit();
        QTest::qWait(50);
        QTest::touchEvent(window, touch).release(0, point, window).commit();
        QTest::qWait(200);
    };
    if (remainingMovement >= 0) {
        const QPoint left = center - QPoint(30, 0), right = center + QPoint(30, 0);
        auto pair = QTest::touchEvent(window, touch, false);
        pair.press(0, left, window).press(1, right, window).commit();
        for (int step = 1; step <= 8; ++step) {
            pair.move(0, left - QPoint(step * 6, 0), window)
                .move(1, right + QPoint(step * 6, 0), window).commit();
            QTest::qWait(30);
        }
        const QPoint spreadLeft = left - QPoint(48, 0), spreadRight = right + QPoint(48, 0);
        pair.release(0, spreadLeft, window).stationary(1).commit();
        const int steps = remainingMovement == 45 ? 5 : remainingMovement;
        for (int step = 1; step <= steps; ++step) {
            pair.move(1, spreadRight + QPoint(0, step * remainingMovement / steps), window).commit();
            QTest::qWait(30);
        }
        pair.release(1, spreadRight + QPoint(0, remainingMovement), window).commit();
    }
    for (int iteration = 0; iteration < 4; ++iteration) {
        const int direction = iteration % 2 ? -1 : 1;
        const QPoint end = center + QPoint(direction * 50, 0);
        QTest::touchEvent(window, touch).press(0, center, window).commit();
        for (int step = 1; step <= 5; ++step) {
            QTest::touchEvent(window, touch).move(0, center + QPoint(direction * step * 10, 0), window).commit();
            QTest::qWait(15);
        }
        QTest::touchEvent(window, touch).release(0, end, window).commit();
        QTRY_VERIFY(!drag->property("active").toBool());
        QTRY_VERIFY(!pinch->property("active").toBool());
    }
    tap(tilt);
    tap(tilt);
    tap(menu);
    QCOMPARE(tiltClicks.size(), 2);
    QCOMPARE(menuClicks.size(), 1);
}
