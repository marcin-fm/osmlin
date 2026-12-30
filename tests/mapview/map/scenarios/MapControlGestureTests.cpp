#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"

#include <QQuickItem>
#include <QSignalSpy>
#include <QtTest>

using namespace MapViewTestSupport;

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
