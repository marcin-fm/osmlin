#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "mapview/CheckedTouch.h"
#include "location/MapLocation.h"
#include "map/MapView.h"
#include "settings/ApplicationProfiles.h"
#include "map/MapSession.h"

#include <QAccessible>
#include <QDir>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QQuickItem>
#include <QScopeGuard>
#include <QScreen>
#include <QSettings>
#include <QSignalSpy>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QtTest>
#include <cmath>

using namespace MapViewTestSupport;

void MapViewTest::selectionPinAppearsAfterZoom()
{
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("location"), QVariant::fromValue(static_cast<MapLocation *>(nullptr))}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16.0f);
    QTRY_VERIFY_WITH_TIMEOUT(hasMapDetail(mapImage(window)), 15000);
    auto *touch = QTest::createTouchDevice();
    QSignalSpy selected(map, &MapView::mapPointSelected);
    const auto hasBluePin = [window](const QPoint &point) {
        const QImage image = window->grabWindow();
        const qreal factor = image.devicePixelRatio();
        const QRect area(qRound((point.x() - 24) * factor), qRound((point.y() - 50) * factor),
                         qRound(48 * factor), qRound(50 * factor));
        int blue = 0;
        for (int y = qMax(0, area.top()); y < qMin(image.height(), area.bottom()); ++y)
            for (int x = qMax(0, area.left()); x < qMin(image.width(), area.right()); ++x) {
                const QColor c = image.pixelColor(x, y);
                if (qAbs(c.red() - 33) < 15 && qAbs(c.green() - 102) < 15 && qAbs(c.blue() - 202) < 15)
                    ++blue;
            }
        return blue > 20;
    };
    for (int attempt = 0; attempt < 4; ++attempt) {
        const QPoint point = map->mapToScene({map->width() * (attempt % 2 ? 0.65 : 0.35), map->height() * 0.27}).toPoint();
        const auto oldZoom = map->zoom();
        const auto center = map->mapToScene({map->width() / 2, map->height() * 0.48}).toPoint();
        if (attempt < 2) {
            auto *zoomButton = sceneItem(window->contentItem(),
                                         attempt == 0 ? QStringLiteral("mapZoomIn") : QStringLiteral("mapZoomOut"));
            QVERIFY(zoomButton && zoomButton->isVisible());
            QSignalSpy clicked(zoomButton, SIGNAL(clicked()));
            QVERIFY(clicked.isValid());
            const QPoint button = zoomButton->mapToScene({zoomButton->width() / 2, zoomButton->height() / 2}).toPoint();
            QTest::touchEvent(window, touch).press(0, button, window);
            QTest::qWait(65);
            QTest::touchEvent(window, touch).release(0, button, window);
            QCOMPARE(clicked.size(), 1);
            QTest::qWait(50);
        } else {
            QTest::touchEvent(window, touch).press(0, center - QPoint(30, 0), window)
                                       .press(1, center + QPoint(30, 0), window);
            QTest::qWait(100);
            QTest::touchEvent(window, touch).move(0, center - QPoint(60, 0), window)
                                       .move(1, center + QPoint(60, 0), window);
            QTest::qWait(50);
            QTest::touchEvent(window, touch).move(0, center - QPoint(110, 0), window)
                                       .move(1, center + QPoint(110, 0), window);
            QTest::touchEvent(window, touch).release(0, center - QPoint(110, 0), window)
                                       .release(1, center + QPoint(110, 0), window);
            QTRY_VERIFY(map->zoom() > oldZoom);
        }
        QVERIFY(!hasBluePin(point));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTRY_COMPARE_WITH_TIMEOUT(selected.size(), attempt + 1,
                                  QGuiApplication::styleHints()->mousePressAndHoldInterval() + 3000);
        QTest::touchEvent(window, touch).release(0, point, window);
        if (attempt == 1)
            QTRY_VERIFY(map->zoom() < oldZoom);
        else
            QTRY_VERIFY(map->zoom() > oldZoom);
        auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
        QTRY_VERIFY(panel && panel->isVisible());
        saveScreenshot(window, QStringLiteral("selection-pin-%1.png").arg(attempt));
        QTRY_VERIFY_WITH_TIMEOUT(hasBluePin(point), 5000);
        QVERIFY(QMetaObject::invokeMethod(panel, "dismiss"));
        QTRY_VERIFY(!panel->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(!hasBluePin(point), 5000);
    }
}

static void checkDoubleTapZoomsWithoutSelecting()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("doubletap.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    auto *device = new TestPositionSource;
    MapLocation location(device);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QVERIFY2(map->property("pendingTapValid").isValid(), "combined recognizer is not loaded");
    MapSession session(*map, settings, &profiles);
    map->setPoiCategories({QStringLiteral("tourism")});
    const QPointF initialCenter(24.159547, 56.92607);
    map->restoreMaps({testMap()}, initialCenter, 16);
    QVERIFY(location.startUpdates());
    device->report(initialCenter, 1);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16.0f);
    QTRY_VERIFY_WITH_TIMEOUT(hasMapDetail(mapImage(window)), 15000);
    const QPoint position = map->mapToScene({map->width() * 0.3, map->height() * 0.35}).toPoint();
    auto *touch = QTest::createTouchDevice();
    QSignalSpy pointSelected(map, &MapView::mapPointSelected);
    QSignalSpy poiSelected(map, &MapView::poiSelected);
    QSignalSpy rulerChanged(map, &MapView::rulerChanged);
    map->setDistanceByTap(true);

    auto *firstTouchHandler = map->findChild<QObject *>(QStringLiteral("testMapFirstTouchHandler"));
    auto *secondTouchHandler = map->findChild<QObject *>(QStringLiteral("testMapSecondTouchHandler"));
    QVERIFY(firstTouchHandler && secondTouchHandler);
    for (auto *handler : {firstTouchHandler, secondTouchHandler}) {
        auto *other = handler == firstTouchHandler ? secondTouchHandler : firstTouchHandler;
        QVERIFY(other->setProperty("enabled", false));
        map->showLinkedPlace(initialCenter, 16);
        QTRY_COMPARE(map->zoom(), 16.0f);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTRY_VERIFY(handler->property("active").toBool());
        QTest::touchEvent(window, touch).release(0, position, window);
        QTest::qWait(80);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTRY_VERIFY(handler->property("active").toBool());
        QTest::touchEvent(window, touch).release(0, position, window);
        QTRY_COMPARE(map->zoom(), 17.0f);
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100);
        QCOMPARE(map->rulerDistance(), 0.0);
        QCOMPARE(pointSelected.size(), 0);
        QCOMPARE(poiSelected.size(), 0);
        map->showLinkedPlace(initialCenter, 16);
        QTRY_COMPARE(map->zoom(), 16.0f);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
        QTest::qWait(80);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTRY_VERIFY(handler->property("active").toBool());
        QTouchEvent cancel(QEvent::TouchCancel, touch);
        QVERIFY(QCoreApplication::sendEvent(window, &cancel));
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100);
        QCOMPARE(map->zoom(), 16.0f);
        QCOMPARE(map->rulerDistance(), 0.0);
        QCOMPARE(pointSelected.size(), 0);
        QCOMPARE(poiSelected.size(), 0);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTRY_VERIFY(handler->property("active").toBool());
        QTest::touchEvent(window, touch).release(0, position, window);
        QTRY_VERIFY_WITH_TIMEOUT(map->rulerDistance() > 0.0, 5000);
        QCOMPARE(map->zoom(), 16.0f);
        map->clearRuler();
        map->clearSelectedPlace();
        pointSelected.clear();
        poiSelected.clear();
        rulerChanged.clear();
        QVERIFY(other->setProperty("enabled", true));
    }

    QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, position, 80);
    QTRY_COMPARE(map->zoom(), 17.0f);
    QCOMPARE(map->rulerDistance(), 0.0);
    QCOMPARE(pointSelected.size(), 0);
    QCOMPARE(poiSelected.size(), 0);
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100);
    QCOMPARE(pointSelected.size(), 0);
    QCOMPARE(poiSelected.size(), 0);
    QCOMPARE(map->rulerDistance(), 0.0);
    QCOMPARE(rulerChanged.size(), 0);
    QVERIFY(QLineF(initialCenter, map->center()).length() > 0.00001);

    // Android starts drag zoom after movement in either axis exceeds slop.
    // Its detector rounds physical pixels to dp and scales by a quarter of
    // the display height. Here logical DPI is the provisional density input.
    const qreal dpr = window->devicePixelRatio();
    const qreal dpi = window->screen()->logicalDotsPerInchX() * window->screen()->devicePixelRatio();
    const int displayHeight = int(map->height() * dpr);
    QVERIFY(dpi > 0 && displayHeight >= 4);
    for (const QPoint movement : {QPoint(80, 60), QPoint(80, -60), QPoint(80, 0)}) {
        map->showLinkedPlace(initialCenter, 16);
        QTRY_COMPARE(map->zoom(), 16.0f);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
        QTest::qWait(80);
        QTest::touchEvent(window, touch).press(0, position, window);
        QVERIFY(map->property("secondTapEligible").toBool());
        QTest::touchEvent(window, touch).move(0, position + movement, window);
        QTRY_VERIFY_WITH_TIMEOUT(map->property("doubleTapDragging").toBool(), 2000);
        const int physicalDy = int(-movement.y() * dpr);
        const qreal dp = std::floor(physicalDy / (dpi / 160.0) + 0.5);
        const qreal expected = 16.0 - 4.0 * dp / (displayHeight / 4);
        QTRY_VERIFY_WITH_TIMEOUT(std::abs(map->zoom() - expected) < 0.02, 5000);
        QTest::touchEvent(window, touch).release(0, position + movement, window);
        QTRY_VERIFY(!map->property("secondTapEligible").toBool());
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 200);
        QVERIFY(std::abs(map->zoom() - expected) < 0.02);
        QCOMPARE(map->rulerDistance(), 0.0);
        QCOMPARE(pointSelected.size(), 0);
        QCOMPARE(poiSelected.size(), 0);
    }
    map->showLinkedPlace(initialCenter, 16);
    QTRY_COMPARE(map->zoom(), 16.0f);

    // Do not wait between movement and release: the final motion must not
    // turn into an ordinary double tap or be lost.
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTest::qWait(80);
    QTest::touchEvent(window, touch).press(0, position, window);
    QVERIFY(map->property("secondTapEligible").toBool());
    QTest::touchEvent(window, touch).move(0, position + QPoint(80, 60), window);
    QTest::touchEvent(window, touch).release(0, position + QPoint(80, 60), window);
    const qreal releaseDp = std::floor(int(-60 * dpr) / (dpi / 160.0) + 0.5);
    const qreal releaseExpected = 16.0 - 4.0 * releaseDp / (displayHeight / 4);
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 200);
    QVERIFY(std::abs(map->zoom() - releaseExpected) < 0.02);
    QCOMPARE(map->rulerDistance(), 0.0);
    QCOMPARE(pointSelected.size(), 0);
    QCOMPARE(poiSelected.size(), 0);
    map->showLinkedPlace(initialCenter, 16);
    QTRY_COMPARE(map->zoom(), 16.0f);

    // A second press outside the double-tap slop must not start drag zoom.
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTest::qWait(80);
    const QPoint outside = position + QPoint(100, 0);
    QTest::touchEvent(window, touch).press(0, outside, window);
    QVERIFY(!map->property("secondTapEligible").toBool());
    QTest::touchEvent(window, touch).move(0, outside + QPoint(0, 60), window);
    QVERIFY(!map->property("doubleTapDragging").toBool());
    QTest::touchEvent(window, touch).release(0, outside + QPoint(0, 60), window);
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 200);
    QCOMPARE(map->zoom(), 16.0f);
    QCOMPARE(map->rulerDistance(), 0.0);
    QCOMPARE(pointSelected.size(), 0);
    QCOMPARE(poiSelected.size(), 0);

    // A second finger invalidates a pending single without leaking a ruler
    // or selection, even if both contacts are subsequently canceled.
    auto normalPair = QTest::touchEvent(window, touch, false);
    normalPair.press(0, position, window).commit();
    normalPair.stationary(0).press(1, position + QPoint(100, 0), window).commit();
    QTRY_VERIFY(firstTouchHandler->property("active").toBool());
    QTRY_VERIFY(secondTouchHandler->property("active").toBool());
    normalPair.release(0, position, window).release(1, position + QPoint(100, 0), window).commit();
    QTRY_VERIFY_WITH_TIMEOUT(map->rulerDistance() > 0.0, 1000);
    map->clearRuler();
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTest::qWait(80);
    auto multiSequence = QTest::touchEvent(window, touch, false);
    multiSequence.press(0, position, window).commit();
    multiSequence.stationary(0).press(1, position + QPoint(100, 0), window).commit();
    QTRY_VERIFY(firstTouchHandler->property("active").toBool());
    QTRY_VERIFY(secondTouchHandler->property("active").toBool());
    QTouchEvent multiCancel(QEvent::TouchCancel, touch);
    QCOMPARE(map->rulerDistance(), 0.0);
    QVERIFY(QCoreApplication::sendEvent(window, &multiCancel));
    QCOMPARE(map->rulerDistance(), 0.0);
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 200);
    QCOMPARE(map->zoom(), 16.0f);
    QCOMPARE(map->rulerDistance(), 0.0);
    QCOMPARE(pointSelected.size(), 0);
    QCOMPARE(poiSelected.size(), 0);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY_WITH_TIMEOUT(map->rulerDistance() > 0.0, 5000);
    map->clearRuler();
    map->clearSelectedPlace();
    pointSelected.clear();
    poiSelected.clear();

    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, position, 20);
    QTest::qWait(80);
    QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, position + QPoint(50, 0), 20);
    QTRY_COMPARE(pointSelected.size(), 1);
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 200);
    QCOMPARE(pointSelected.size(), 1);
    QCOMPARE(poiSelected.size(), 0);
    QCOMPARE(map->rulerDistance(), 0.0);
    map->clearSelectedPlace();
    pointSelected.clear();

    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTest::qWait(80);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTRY_VERIFY(firstTouchHandler->property("active").toBool() || secondTouchHandler->property("active").toBool());
    QTouchEvent touchCancel(QEvent::TouchCancel, touch);
    const bool cancelDelivered = QCoreApplication::sendEvent(window, &touchCancel);
    QVERIFY(cancelDelivered);
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 200);
    QCOMPARE(map->zoom(), 16.0f);
    QCOMPARE(map->rulerDistance(), 0.0);
    QCOMPARE(pointSelected.size(), 0);
    QCOMPARE(poiSelected.size(), 0);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY_WITH_TIMEOUT(map->rulerDistance() > 0.0, 5000);
    map->clearRuler();
    map->clearSelectedPlace();
    pointSelected.clear();
    poiSelected.clear();
    rulerChanged.clear();

    // Cancel and start a fresh contact immediately, before the original deadline.
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTest::qWait(80);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTRY_VERIFY(firstTouchHandler->property("active").toBool() || secondTouchHandler->property("active").toBool());
    QTouchEvent immediateCancel(QEvent::TouchCancel, touch);
    QVERIFY(QCoreApplication::sendEvent(window, &immediateCancel));
    QTest::touchEvent(window, touch).press(0, position + QPoint(40, 0), window);
    QTest::touchEvent(window, touch).release(0, position + QPoint(40, 0), window);
    QTRY_VERIFY_WITH_TIMEOUT(map->rulerDistance() > 0.0, 5000);
    QCOMPARE(map->zoom(), 16.0f);
    map->clearRuler();
    map->clearSelectedPlace();
    pointSelected.clear();
    poiSelected.clear();
    rulerChanged.clear();

    map->showLinkedPlace(initialCenter, 16);
    QTRY_COMPARE(map->zoom(), 16.0f);
    map->clearSelectedPlace();
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, position, 20);
    QTest::qWait(80);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, position, 20);
    QTRY_COMPARE(map->zoom(), 17.0f);
    QCOMPARE(map->rulerDistance(), 0.0);
    QCOMPARE(pointSelected.size(), 0);
    QCOMPARE(poiSelected.size(), 0);
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100);
    QCOMPARE(map->rulerDistance(), 0.0);
    QCOMPARE(pointSelected.size(), 0);
    QCOMPARE(poiSelected.size(), 0);

    // A distinct third tap after a double is a new single, not another zoom.
    map->showLinkedPlace(initialCenter, 16);
    QTRY_COMPARE(map->zoom(), 16.0f);
    QTest::mouseDClick(window, Qt::LeftButton, Qt::NoModifier, position, 20);
    QTRY_COMPARE(map->zoom(), 17.0f);
    const QPoint third = position + QPoint(100, 40);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, third, 20);
    QCOMPARE(map->rulerDistance(), 0.0);
    QTRY_VERIFY_WITH_TIMEOUT(map->rulerDistance() > 0.0, 5000);
    QCOMPARE(map->zoom(), 17.0f);
    map->clearRuler();
    rulerChanged.clear();
    pointSelected.clear();
    poiSelected.clear();
    map->clearSelectedPlace();

    map->showLinkedPlace(initialCenter, 16);
    QTRY_COMPARE(map->zoom(), 16.0f);
    map->clearSelectedPlace();
    saveScreenshot(window, QStringLiteral("doubletap-before.png"));
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTest::qWait(80);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_COMPARE(map->zoom(), 17.0f);
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100);
    QCOMPARE(pointSelected.size(), 0);
    QCOMPARE(poiSelected.size(), 0);
    QCOMPARE(map->rulerDistance(), 0.0);
    QCOMPARE(rulerChanged.size(), 0);
    QVERIFY(QLineF(initialCenter, map->center()).length() > 0.00001);
    saveScreenshot(window, QStringLiteral("doubletap-after.png"));

    map->showLinkedPlace(initialCenter, 31);
    QTRY_VERIFY(map->zoom() > 17.0f);
    map->clearSelectedPlace();
    const auto maximum = map->zoom();
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTest::qWait(80);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 300);
    QCOMPARE(map->zoom(), maximum);
    QCOMPARE(pointSelected.size(), 0);
    QCOMPARE(poiSelected.size(), 0);

    map->showLinkedPlace(initialCenter, 16);
    QTRY_COMPARE(map->zoom(), 16.0f);
    map->clearSelectedPlace();
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY_WITH_TIMEOUT(map->rulerDistance() > 0, 5000);
    QCOMPARE(map->zoom(), 16.0f);

    map->setDistanceByTap(false);
    map->showLinkedPlace(initialCenter, 16);
    QTRY_COMPARE(map->zoom(), 16.0f);
    map->clearSelectedPlace();
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 150);
    pointSelected.clear();
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 150);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_COMPARE(pointSelected.size(), 1);
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 150);
    QCOMPARE(pointSelected.size(), 1);
    map->clearSelectedPlace();

    QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, position);
    QTRY_COMPARE(pointSelected.size(), 2);
    map->clearSelectedPlace();
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 150);
    const auto zoomBeforeTwoFinger = map->zoom();
    QTest::touchEvent(window, touch).press(0, position - QPoint(40, 0), window)
                                   .press(1, position + QPoint(40, 0), window);
    QTest::touchEvent(window, touch).release(0, position - QPoint(40, 0), window)
                                   .release(1, position + QPoint(40, 0), window);
    QTRY_COMPARE(map->zoom(), zoomBeforeTwoFinger - 1);
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 150);
    QCOMPARE(pointSelected.size(), 2);
    QCOMPARE(poiSelected.size(), 0);
}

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

void StartupSearchScenariosTest::opensMapAndKeepsItAfterInvalidInput()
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

void StartupSearchScenariosTest::rendersAndRespondsToInput()
{
    checkDoubleTapZoomsWithoutSelecting();
    QVERIFY(!QTest::currentTestFailed());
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

void StartupSearchScenariosTest::tiltsMapWithTouchAndRestoresProfile()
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

void StartupSearchScenariosTest::restoresMapAndCamera()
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
