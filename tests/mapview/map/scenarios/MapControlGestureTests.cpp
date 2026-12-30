#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/CheckedTouch.h"
#include "map/MapView.h"

#include <QQuickItem>
#include <QSignalSpy>
#include <QStyleHints>
#include <QtTest>
#include <algorithm>
#include <cmath>
#include <limits>

using namespace MapViewTestSupport;

void StartupSearchScenariosTest::pinchPanHandoff_data()
{
    QTest::addColumn<int>("lifted");
    QTest::addColumn<bool>("cancel");
    QTest::newRow("lift-first") << 0 << false;
    QTest::newRow("lift-second") << 1 << false;
    QTest::newRow("cancel-first") << 0 << true;
    QTest::newRow("cancel-second") << 1 << true;
}

void StartupSearchScenariosTest::pinchPanHandoff()
{
    QFETCH(int, lifted);
    QFETCH(bool, cancel);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *pinch = window->findChild<QObject *>(QStringLiteral("testMapPinchHandler"));
    QVERIFY(map && pinch);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    auto *touch = QTest::createTouchDevice();
    auto *tilt = sceneItem(window->contentItem(), QStringLiteral("mapTilt"));
    QVERIFY(tilt);
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("mapZoomPanel"));
    QVERIFY(panel);
    const auto reportHud = [&](const char *stage) {
        qInfo() << "HUD" << stage << "tilt" << tilt->isVisible() << "panel" << panel->isVisible()
                << "placeVisible" << panel->property("placeVisible")
                << "navigationInfoEnabled" << panel->property("navigationInfoEnabled");
    };
    QTRY_VERIFY(tilt->isVisible());
    reportHud("initial");
    QVERIFY(tilt->isVisible());
    QVERIFY(!panel->property("placeVisible").toBool());
    reportHud("before-pinch-clean");
    auto sequence = QTest::touchEvent(window, touch, false);
    QPoint points[] = {QPoint(150, 300), QPoint(240, 300)};
    sequence.press(0, points[0], window).press(1, points[1], window).commit();
    for (int step = 0; step < 8; ++step) {
        points[0].rx() -= 6;
        points[1].rx() += 6;
        sequence.move(0, points[0], window).move(1, points[1], window).commit();
        QTest::qWait(35);
    }
    QTRY_VERIFY(pinch->property("active").toBool());
    QTest::qWait(500);
    const int held = 1 - lifted;
    sequence.release(lifted, points[lifted], window).stationary(held).commit();
    QTRY_VERIFY(!pinch->property("active").toBool());
    reportHud("after-lift");
    QTest::qWait(500);
    const auto before = map->center();
    const auto distance = [](QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); };
    QPointF previous = before;
    double smallest = std::numeric_limits<double>::max(), largest = 0;
    for (int step = 0; step < 15; ++step) {
        points[held].ry() += 3;
        sequence.move(held, points[held], window).commit();
        QTest::qWait(35);
        const auto current = map->center();
        const double movement = distance(previous, current);
        qInfo() << "handoff step" << lifted << step << "movement" << movement << "center" << current;
        if (movement > 0)
            smallest = std::min(smallest, movement);
        largest = std::max(largest, movement);
        previous = current;
    }
    reportHud("after-handoff");
    QTest::qWait(500);
    if (!cancel)
        QVERIFY2(distance(before, map->center()) > 0, "Surviving pinch contact must pan the map");
    if (cancel) {
        QTouchEvent touchCancel(QEvent::TouchCancel, touch);
        QVERIFY(QCoreApplication::sendEvent(window, &touchCancel));
        QTest::qWait(100);
        const auto beforeFreshDrag = map->center();
        const QPoint fresh(190, 350);
        QTest::touchEvent(window, touch).press(0, fresh, window);
        for (int step = 1; step <= 8; ++step) {
            QTest::touchEvent(window, touch).move(0, fresh + QPoint(0, step * 6), window);
            QTest::qWait(35);
        }
        QTest::touchEvent(window, touch).release(0, fresh + QPoint(0, 48), window);
        QTest::qWait(500);
        QVERIFY2(distance(beforeFreshDrag, map->center()) > 0, "A fresh drag must work after cancellation");
    } else {
        sequence.release(held, points[held], window).commit();
        QTest::qWait(500);
        qInfo() << "handoff range" << smallest << largest;
        auto matched = QTest::touchEvent(window, touch, false);
        QPoint point = points[held] - QPoint(0, 45);
        matched.press(held, point, window).commit();
        QPointF freshPrevious = map->center();
        for (int step = 0; step < 15; ++step) {
            point.ry() += 3;
            matched.move(held, point, window).commit();
            QTest::qWait(35);
            const auto current = map->center();
            qInfo() << "matched fresh step" << lifted << step << "movement" << distance(freshPrevious, current);
            freshPrevious = current;
        }
        matched.release(held, point, window).commit();
    }
    for (int drag = 0; drag < 4; ++drag) {
        const QPoint start(190, 350);
        const int direction = drag % 2 ? -1 : 1;
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 8; ++step) {
            QTest::touchEvent(window, touch).move(0, start + QPoint(direction * step * 6, 0), window);
            QTest::qWait(35);
        }
        QTest::touchEvent(window, touch).release(0, start + QPoint(direction * 48, 0), window);
        QTest::qWait(100);
    }
    reportHud("before-tap");
    QTRY_VERIFY_WITH_TIMEOUT(tilt->isVisible(), 5000);
    reportHud("naturally-visible");
    QSignalSpy tiltClicks(tilt, SIGNAL(clicked()));
    QVERIFY(tiltClicks.isValid());
    const auto initialElevation = map->elevation();
    QVERIFY(CheckedTouch::tapControl(window, touch, tilt));
    QTRY_COMPARE(tiltClicks.size(), 1);
    QTRY_VERIFY(map->elevation() != initialElevation);
    QVERIFY(CheckedTouch::tapControl(window, touch, tilt));
    QTRY_COMPARE(tiltClicks.size(), 2);
    QTRY_COMPARE(map->elevation(), initialElevation);
}

void StartupSearchScenariosTest::pinchHandoffIdReuse_data()
{
    QTest::addColumn<int>("lifted");
    QTest::addColumn<bool>("cancel");
    for (int lifted : {0, 1})
        for (bool cancel : {false, true})
            QTest::newRow(qPrintable(QStringLiteral("lift%1-cancel%2").arg(lifted).arg(cancel))) << lifted << cancel;
}

void StartupSearchScenariosTest::pinchHandoffIdReuse()
{
    QFETCH(int, lifted);
    QFETCH(bool, cancel);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *pinch = window->findChild<QObject *>(QStringLiteral("testMapPinchHandler"));
    QVERIFY(map && pinch);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    auto *touch = QTest::createTouchDevice();
    auto sequence = QTest::touchEvent(window, touch, false);
    QPoint points[] = {QPoint(150, 300), QPoint(240, 300)};
    sequence.press(0, points[0], window).press(1, points[1], window).commit();
    for (int step = 0; step < 8; ++step) {
        points[0].rx() -= 6;
        points[1].rx() += 6;
        sequence.move(0, points[0], window).move(1, points[1], window).commit();
        QTest::qWait(35);
    }
    QTRY_VERIFY(pinch->property("active").toBool());
    const int held = 1 - lifted;
    sequence.release(lifted, points[lifted], window).stationary(held).commit();
    QTRY_VERIFY(!pinch->property("active").toBool());
    points[held].ry() += 15;
    sequence.move(held, points[held], window).commit();
    if (cancel) {
        QTouchEvent touchCancel(QEvent::TouchCancel, touch);
        QVERIFY(QCoreApplication::sendEvent(window, &touchCancel));
    } else {
        sequence.release(held, points[held], window).commit();
    }
    QTest::qWait(500);
    const auto before = map->center();
    const QPoint fresh(190, 400);
    auto freshSequence = QTest::touchEvent(window, touch, false);
    freshSequence.press(held, fresh, window).commit();
    QTest::qWait(100);
    const auto after = map->center();
    QVERIFY2(std::hypot(before.x() - after.x(), before.y() - after.y()) < 1e-8,
             "Reusing a contact ID on a new press must not move the map");
    freshSequence.release(held, fresh, window).commit();
}

void StartupSearchScenariosTest::pinchHandoffImmediateReuse_data()
{
    pinchHandoffIdReuse_data();
}

void StartupSearchScenariosTest::pinchHandoffImmediateReuse()
{
    QFETCH(int, lifted);
    QFETCH(bool, cancel);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *pinch = window->findChild<QObject *>(QStringLiteral("testMapPinchHandler"));
    QVERIFY(map && pinch);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    auto *touch = QTest::createTouchDevice();
    auto sequence = QTest::touchEvent(window, touch, false);
    QPoint points[] = {QPoint(150, 300), QPoint(240, 300)};
    sequence.press(0, points[0], window).press(1, points[1], window).commit();
    for (int step = 0; step < 8; ++step) {
        points[0].rx() -= 6;
        points[1].rx() += 6;
        sequence.move(0, points[0], window).move(1, points[1], window).commit();
        QTest::qWait(35);
    }
    QTRY_VERIFY(pinch->property("active").toBool());
    const int held = 1 - lifted;
    sequence.release(lifted, points[lifted], window).stationary(held).commit();
    QTRY_VERIFY(!pinch->property("active").toBool());
    QTest::qWait(500);
    const QPointF before = map->center();
    points[held].ry() += 15;
    sequence.move(held, points[held], window).commit();
    if (cancel) {
        QTouchEvent touchCancel(QEvent::TouchCancel, touch);
        QVERIFY(QCoreApplication::sendEvent(window, &touchCancel));
    } else {
        sequence.release(held, points[held], window).commit();
    }
    auto fresh = QTest::touchEvent(window, touch, false);
    const QPoint freshPosition(190, 400);
    fresh.press(held, freshPosition, window).commit();
    QTest::qWait(500);
    const QPointF after = map->center();
    QVERIFY2(std::hypot(before.x() - after.x(), before.y() - after.y()) < 1e-8,
             "An old queued movement must not affect a reused contact");
    fresh.release(held, freshPosition, window).commit();
}

void StartupSearchScenariosTest::panPinchHandoff_data()
{
    QTest::addColumn<int>("firstId");
    QTest::addColumn<bool>("rotate");
    QTest::newRow("first-zero-zoom") << 0 << false;
    QTest::newRow("first-one-zoom") << 1 << false;
    QTest::newRow("first-zero-rotate") << 0 << true;
    QTest::newRow("first-one-rotate") << 1 << true;
}

void StartupSearchScenariosTest::panPinchHandoff()
{
    QFETCH(int, firstId);
    QFETCH(bool, rotate);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *pinch = window->findChild<QObject *>(QStringLiteral("testMapPinchHandler"));
    QVERIFY(map && pinch);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    auto *touch = QTest::createTouchDevice();
    const int secondId = 1 - firstId;
    QPoint first(160, 300), second(250, 300);
    const auto initialCenter = map->center();
    QTest::touchEvent(window, touch).press(firstId, first, window);
    for (int step = 1; step <= 8; ++step) {
        QTest::touchEvent(window, touch).move(firstId, first + QPoint(step * 6, 0), window);
        QTest::qWait(35);
    }
    first += QPoint(48, 0);
    QTRY_VERIFY2(map->center() != initialCenter, "Initial single-finger pan must work");
    QTest::touchEvent(window, touch).stationary(firstId).press(secondId, second, window);
    const auto initialZoom = map->zoom(), initialAzimuth = map->azimuth();
    for (int step = 1; step <= 12; ++step) {
        const QPoint delta = rotate ? QPoint(0, step * 5) : QPoint(step * 6, 0);
        QTest::touchEvent(window, touch).stationary(firstId).move(secondId, second + delta, window);
        QTest::qWait(35);
    }
    QTRY_VERIFY2(pinch->property("active").toBool(), "Pinch must take over an active pan");
    if (rotate)
        QTRY_VERIFY2(std::abs(map->azimuth() - initialAzimuth) > 1, "Rotation must respond after panning");
    else
        QTRY_VERIFY2(map->zoom() > initialZoom, "Pinch must zoom after panning");
    const QPoint delta = rotate ? QPoint(0, 60) : QPoint(72, 0);
    QTest::touchEvent(window, touch).stationary(firstId).release(secondId, second + delta, window);
    QTest::qWait(300);
    const auto beforeResume = map->center();
    for (int step = 1; step <= 8; ++step) {
        QTest::touchEvent(window, touch).move(firstId, first + QPoint(0, step * 6), window);
        QTest::qWait(35);
    }
    QTest::touchEvent(window, touch).release(firstId, first + QPoint(0, 48), window);
    QTRY_VERIFY2(map->center() != beforeResume, "Pan must resume after lifting the second finger");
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
