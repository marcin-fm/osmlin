#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/CheckedTouch.h"
#include "map/MapView.h"
#include "settings/ApplicationProfiles.h"
#include "map/MapSession.h"

#include <QAccessible>
#include <QDir>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QQuickItem>
#include <QScopeGuard>
#include <QSettings>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QtTest>

using namespace MapViewTestSupport;

namespace {

void panMapAndVerifyRendered(QQuickWindow *window, MapView *map)
{
    const auto start = map->mapToScene(QPointF(map->width() / 2, map->height() / 2)).toPoint();
    const QPoint end = start + QPoint(110, 20);
    const auto previous = mapImage(window);
    QVERIFY(hasMapDetail(previous));
    const auto previousCenter = map->center();
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(window, start + QPoint(40, 4));
    QTest::mouseMove(window, end);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, end);
    QTRY_VERIFY(map->center() != previousCenter);
    QTRY_VERIFY(hasMapDetail(changedMapImage(window, {previous})));
}

}

void MapViewTest::opensMapAndKeepsItAfterInvalidInput()
{
    QQmlApplicationEngine engine(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *chromeLayout = window->findChild<QObject *>(QStringLiteral("mapChromeLayout"));
    QVERIFY(chromeLayout);
    auto *compactActions = window->findChild<QQuickItem *>(QStringLiteral("compactMapActions"));
    auto *topActions = window->findChild<QQuickItem *>(QStringLiteral("compactMapTopActions"));
    QVERIFY(compactActions && topActions);
    QCOMPARE(compactActions->isVisible(), chromeLayout->property("compactActionsVisible").toBool());
    QCOMPARE(topActions->isVisible(), chromeLayout->property("topActionsVisible").toBool());
    QCOMPARE(chromeLayout->property("compassAvailable").toBool(), true);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QVERIFY(map->mapName().isEmpty());

    QTemporaryFile invalid(QDir::temp().filePath(QStringLiteral("osmlin-XXXXXX.obf")));
    QVERIFY(invalid.open());
    QCOMPARE(invalid.write("invalid map"), 11);
    QVERIFY(invalid.flush());
    const auto badMap = QUrl::fromLocalFile(invalid.fileName());
    map->openMaps({badMap});
    QTRY_VERIFY(!map->error().isEmpty());
    QVERIFY(map->mapName().isEmpty());

    map->openMaps({testMap()});
    const auto expected = QFileInfo(testMap().toLocalFile()).completeBaseName();
    QTRY_COMPARE(map->mapName(), expected);
    QVERIFY(map->error().isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(hasMapDetail(mapImage(window)), 15000);

    map->openMaps({badMap});
    QTRY_VERIFY(!map->error().isEmpty());
    QCOMPARE(map->mapName(), expected);
    panMapAndVerifyRendered(window, map);
}

void MapViewTest::rendersAndRespondsToInput()
{
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("startupMaps"), QVariantList{testMap()}}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_VERIFY(!map->mapName().isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(hasMapDetail(mapImage(window)), 15000);
    saveScreenshot(window, QStringLiteral("desktop.png"));

    panMapAndVerifyRendered(window, map);
    if (QTest::currentTestFailed())
        return;

    window->resize(390, 720);
    QTRY_COMPARE(window->width(), 390);
    QTRY_VERIFY(hasMapDetail(mapImage(window)));
    const auto center = map->mapToScene(QPointF(map->width() / 2, map->height() / 2)).toPoint();
    auto *touch = QTest::createTouchDevice();
    const auto previousZoom = map->zoom();
    saveScreenshot(window, QStringLiteral("phone.png"));
    QTest::touchEvent(window, touch).press(0, center - QPoint(30, 0), window)
                                   .press(1, center + QPoint(30, 0), window);
    QTest::touchEvent(window, touch).move(0, center - QPoint(55, 0), window)
                                   .move(1, center + QPoint(55, 0), window);
    QTest::touchEvent(window, touch).move(0, center - QPoint(110, 0), window)
                                   .move(1, center + QPoint(110, 0), window);
    QTest::touchEvent(window, touch).release(0, center - QPoint(110, 0), window)
                                   .release(1, center + QPoint(110, 0), window);
    QTRY_VERIFY(map->zoom() > previousZoom);
    QVERIFY(map->error().isEmpty());
    saveScreenshot(window, QStringLiteral("phone-after-pinch.png"));

    QSignalSpy pointSelected(map, &MapView::mapPointSelected);
    QTest::touchEvent(window, touch).press(0, center, window);
    QTest::qWait(50);
    QTest::touchEvent(window, touch).release(0, center, window);
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100);
    QCOMPARE(pointSelected.size(), 0);
    QTest::touchEvent(window, touch).press(0, center, window);
    QTRY_COMPARE_WITH_TIMEOUT(pointSelected.size(), 1, QGuiApplication::styleHints()->mousePressAndHoldInterval() + 3000);
    QTest::touchEvent(window, touch).release(0, center, window);
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(panel);
    QVERIFY(QMetaObject::invokeMethod(panel, "dismiss"));
    QTRY_VERIFY(!panel->isVisible());
    pointSelected.clear();
    QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, center, 50);
    QTRY_COMPARE(pointSelected.size(), 1);
}

static void verifyZoomControls(QQuickWindow *window, MapView *map, QPointingDevice *touch,
                               const QPointF &initialCenter)
{
    auto *zoomIn = sceneItem(window->contentItem(), QStringLiteral("mapZoomIn"));
    auto *zoomOut = sceneItem(window->contentItem(), QStringLiteral("mapZoomOut"));
    QVERIFY(zoomIn && zoomOut);
    auto *accessibleZoom = QAccessible::queryAccessibleInterface(zoomIn);
    QVERIFY(accessibleZoom);
    QCOMPARE(accessibleZoom->text(QAccessible::Name), QStringLiteral("Zoom in"));
    QCOMPARE(accessibleZoom->role(), QAccessible::Button);
    zoomIn->forceActiveFocus();
    QTRY_VERIFY(zoomIn->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(map->zoom(), 17);
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(map->zoom(), 18);
    map->zoomAt(QPointF(map->width() / 2, map->height() / 2), -2);
    QTRY_COMPARE(map->zoom(), 16);
    QCOMPARE(zoomIn->width(), 48);
    QCOMPARE(zoomIn->height(), 48);
    QVERIFY(sceneCenter(zoomIn).y() < sceneCenter(zoomOut).y());
    const auto previousDirection = QGuiApplication::layoutDirection();
    for (const auto direction : {Qt::LeftToRight, Qt::RightToLeft}) {
        const auto restore = qScopeGuard([previousDirection] {
            QGuiApplication::setLayoutDirection(previousDirection);
        });
        QGuiApplication::setLayoutDirection(direction);
        QTRY_VERIFY(zoomIn->isVisible() && zoomOut->isVisible());
        QVERIFY(QRect(QPoint(), window->size()).contains(sceneCenter(zoomIn)));
        QVERIFY(QRect(QPoint(), window->size()).contains(sceneCenter(zoomOut)));
        QVERIFY(CheckedTouch::tapControl(window, touch, zoomIn));
        QTRY_COMPARE(map->zoom(), 17);
        QVERIFY(QLineF(initialCenter, map->center()).length() < 0.00005);
        QVERIFY(CheckedTouch::tapControl(window, touch, zoomOut));
        QTRY_COMPARE(map->zoom(), 16);
        QVERIFY(QLineF(initialCenter, map->center()).length() < 0.00005);
    }
}

static void dragTiltGesture(QQuickWindow *window, MapView *map, QPointingDevice *touch)
{
    const auto center = sceneCenter(map);
    const auto first = center - QPoint(56, 0);
    const auto second = center + QPoint(56, 0);
    const QPoint motion(0, -160);
    QTest::touchEvent(window, touch).press(0, first, window).press(1, second, window);
    QTest::touchEvent(window, touch).move(0, first + motion / 4, window)
        .move(1, second + motion / 4, window);
    QTest::touchEvent(window, touch).move(0, first + motion, window).move(1, second + motion, window);
    QTest::touchEvent(window, touch).release(0, first + motion, window)
        .release(1, second + motion, window);
}

static void loadFlatMap(QQuickWindow *window, MapView *map, const QUrl &fixture,
                        const QPointF &location, QImage &flatMap)
{
    map->restoreMaps({fixture}, location, 16);
    QTRY_COMPARE(map->zoom(), 16);
    QTRY_VERIFY_WITH_TIMEOUT(hasMapDetail(flatMap = mapImage(window)), 15000);
}

void MapViewTest::tiltsMapWithTouchAndRestoresProfile()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("map.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setActive(QStringLiteral("car"));
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF location(24.159547, 56.92607);
    {
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *map = window->findChild<MapView *>();
        QVERIFY(map);
        MapSession session(*map, settings, &profiles);
        QImage flatMap;
        loadFlatMap(window, map, fixture, location, flatMap);
        if (QTest::currentTestFailed())
            return;
        const auto initialCenter = map->center();
        auto *touch = QTest::createTouchDevice();
        verifyZoomControls(window, map, touch, initialCenter);
        if (QTest::currentTestFailed())
            return;
        auto *button = sceneItem(window->contentItem(), QStringLiteral("mapTilt"));
        QVERIFY(button);
        QCOMPARE(map->elevation(), 90);
        QVERIFY(CheckedTouch::tapControl(window, touch, button));
        QTRY_COMPARE(map->elevation(), 20);
        QTRY_VERIFY_WITH_TIMEOUT(hasMapDetail(changedMapImage(window, {flatMap})), 15000);
        QVERIFY(CheckedTouch::tapControl(window, touch, button));
        QTRY_COMPARE(map->elevation(), 90);
        dragTiltGesture(window, map, touch);
        QTRY_COMPARE(map->elevation(), 70);
        QCOMPARE(map->preferredTilt(), 70);
        QCOMPARE(map->zoom(), 16);
        QCOMPARE(map->azimuth(), 0);
        QVERIFY(QLineF(initialCenter, map->center()).length() < 0.00005);
        saveScreenshot(window, QStringLiteral("phone-map-tilt.png"));

        profiles.setActive(QStringLiteral("bicycle"));
        QCOMPARE(map->elevation(), 90);
        QCOMPARE(map->preferredTilt(), 90);
        profiles.setActive(QStringLiteral("car"));
        QCOMPARE(map->elevation(), 70);
        QVERIFY(CheckedTouch::tapControl(window, touch, button));
        QCOMPARE(map->elevation(), 90);
        QVERIFY(CheckedTouch::tapControl(window, touch, button));
        QCOMPARE(map->elevation(), 70);
        QCOMPARE(settings.value(QStringLiteral("map/appearance/car/elevation")).toFloat(), 70);
    }

    MapView reopened;
    MapSession session(reopened, settings, &profiles);
    QCOMPARE(reopened.elevation(), 70);
    QCOMPARE(reopened.preferredTilt(), 70);
    reopened.restoreTilt(-100, 120);
    QCOMPARE(reopened.elevation(), 10);
    QCOMPARE(reopened.preferredTilt(), 90);
    reopened.restoreTilt(qQNaN(), qQNaN());
    QCOMPARE(reopened.elevation(), 90);
    QCOMPARE(reopened.preferredTilt(), 90);
}

void MapViewTest::restoresMapAndCamera()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    QPointF center;
    float zoom = 0;
    {
        QQmlApplicationEngine engine(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *map = window->findChild<MapView *>();
        QVERIFY(map);
        MapSession session(*map, settings);
        map->openMaps({testMap()});
        QTRY_VERIFY(map->zoom() > 0);
        const auto initialZoom = map->zoom();
        map->beginGesture({map->width() / 2, map->height() / 2});
        map->moveGesture({map->width() / 2 + 60, map->height() / 2}, 1);
        map->endGesture();
        QTRY_VERIFY(map->zoom() > initialZoom);
        center = map->center();
        zoom = map->zoom();
    }

    QQmlApplicationEngine engine(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings);
    session.restore();
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{testMap()});
    QTRY_COMPARE(map->zoom(), zoom);
    QTRY_VERIFY(QLineF(map->center(), center).length() < 0.00001);
}
