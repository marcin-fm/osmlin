#include "MapViewTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/location/TestPositionSource.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "location/MapLocation.h"
#include "settings/ApplicationProfiles.h"
#include "map/MapSession.h"
#include "settings/UnitFormatter.h"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void MapViewTest::radiusRulerLabelContrast()
{
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        import QtQuick.Window
        Window {
            width: 400; height: 600; visible: true; color: "#61bdda"
            RadiusRuler {
                anchors.fill: parent
                location: null
                mapView: QtObject { property real metersPerPixel: 1.6666667 }
                profiles: QtObject {
                    property int radiusRulerMode: 0
                    property int distanceUnit: 0
                    signal unitsChanged()
                }
            }
        }
    )", QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/RadiusRulerTest.qml")));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    auto *window = qobject_cast<QQuickWindow *>(object.get());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QTest::qWait(500);
    auto *ruler = window->findChild<QObject *>(QStringLiteral("radiusRulerLayer"));
    QVERIFY(ruler);
    QCOMPARE(ruler->property("roundedDistance").toDouble(), 200.0);
    auto *profiles = ruler->property("profiles").value<QObject *>();
    QVERIFY(profiles);
    for (int mode : {0, 1}) {
        QVERIFY(profiles->setProperty("radiusRulerMode", mode));
        QTest::qWait(300);
        const QImage image = window->grabWindow();
        QVERIFY(!image.isNull());
        int dark = 0, light = 0;
        // The label is above the first ring; exclude the ring itself.
        for (int y = 160; y < 179; ++y) {
            for (int x = 170; x < 230; ++x) {
                const QColor color = image.pixelColor(x, y);
                if (color.red() < 70 && color.green() < 70 && color.blue() < 70)
                    ++dark;
                if (color.red() > 225 && color.green() > 225 && color.blue() > 225)
                    ++light;
            }
        }
        QVERIFY2(dark > 5 && light > 5, "Label must contain both ink and contrasting halo");
        saveScreenshot(window, QStringLiteral("synthetic-radius-label-%1.png").arg(mode));
    }
}

template<typename Item, typename Tap>
static void enableRadiusWidget(QQuickWindow *window, const Item &item, const Tap &tap)
{
    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    QVERIFY(tap(QStringLiteral("configureMapWidgets")));
    QVERIFY(layersReady(window));
    QQuickItem *page = item(QStringLiteral("widgetsPage"));
    QVERIFY(page);
    auto *scroll = page->property("flickable").value<QObject *>();
    QVERIFY(scroll);
    auto *check = item(QStringLiteral("showWidget-radius_ruler"));
    QVERIFY(check);
    const auto y = check->mapToItem(qobject_cast<QQuickItem *>(scroll), QPointF()).y();
    QVERIFY(scroll->setProperty("contentY", scroll->property("contentY").toReal() + y - 100));
    QVERIFY(tap(QStringLiteral("showWidget-radius_ruler")));
    QTRY_VERIFY(item(QStringLiteral("showWidget-radius_ruler"))
                && item(QStringLiteral("showWidget-radius_ruler"))->property("checked").toBool());
    QVERIFY(QMetaObject::invokeMethod(page, "closeRequested"));
    QVERIFY(layersReady(window));
    auto *profilesPage = item(QStringLiteral("profilesPage"));
    QVERIFY(profilesPage);
    QVERIFY(QMetaObject::invokeMethod(profilesPage, "closeRequested"));
    QVERIFY(layersReady(window));
}

static void checkRulerScale(MapView *map, QQuickItem *layer, ApplicationProfiles &profiles)
{
    const auto originalUnit = profiles.distanceUnit();
    const auto referenceDistance = layer->property("referenceDistance").toDouble();
    const auto initialRoundedDistance = layer->property("roundedDistance").toDouble();
    QVERIFY(referenceDistance > 0);
    QCOMPARE(initialRoundedDistance, UnitFormatter::roundedDistance(referenceDistance, originalUnit));
    const auto expectedRoundedDistance = UnitFormatter::roundedDistance(referenceDistance, UnitFormatter::MilesFeet);
    QVERIFY(expectedRoundedDistance != initialRoundedDistance);
    profiles.setDistanceUnit(UnitFormatter::MilesFeet);
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::MilesFeet);
    QCOMPARE(layer->property("referenceDistance").toDouble(), referenceDistance);
    QTRY_COMPARE(layer->property("roundedDistance").toDouble(), expectedRoundedDistance);
    profiles.setDistanceUnit(originalUnit);

    // At the same latitude, two zoom levels quadruple the distance covered
    // by the ruler's fixed reference width.
    QTRY_COMPARE(map->zoom(), 16.0f);
    map->showLinkedPlace(map->center(), 14);
    QTRY_COMPARE(map->zoom(), 14.0f);
    QTRY_VERIFY(qAbs(layer->property("referenceDistance").toDouble() / referenceDistance - 4.0) < 0.1);
}

template<typename Item, typename Tap>
static void cycleRadiusModes(QQuickWindow *window, ApplicationProfiles &profiles,
                             const Item &item, const Tap &tap)
{
    auto *mapPage = item(QStringLiteral("mainMapPage"));
    QVERIFY(mapPage);
    if (mapPage->property("compactMapChrome").toBool()) {
        auto *rulerButton = item(QStringLiteral("mapWidget-radius_ruler"));
        auto *compass = item(QStringLiteral("mapCompass"));
        QVERIFY(rulerButton && compass && compass->isVisible());
        QVERIFY(rulerButton->mapToScene(QPointF()).y()
                >= compass->mapToScene(QPointF(0, compass->height())).y());
    }
    QVERIFY(tap(QStringLiteral("mapWidget-radius_ruler")));
    QTRY_COMPARE(profiles.radiusRulerMode(), 1);
    QVERIFY(tap(QStringLiteral("mapWidget-radius_ruler")));
    QTRY_COMPARE(profiles.radiusRulerMode(), 2);
    auto *rulerCenter = item(QStringLiteral("radiusRulerCenter"));
    QVERIFY(rulerCenter);
    QVERIFY(rulerCenter->isVisible());
    QVERIFY(tap(QStringLiteral("mapWidget-radius_ruler")));
    QTRY_COMPARE(profiles.radiusRulerMode(), 0);
    profiles.setRadiusRulerMode(1);
    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(profiles.radiusRulerMode(), 0);
    profiles.setActive(QStringLiteral("default"));
    QCOMPARE(profiles.radiusRulerMode(), 1);
    saveScreenshot(window, QStringLiteral("phone-radius-ruler.png"));
}

void MapViewTest::radiusRulerTouchAndState()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("radius.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                          {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    map->restoreMaps({testMap()}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    const auto item = [window](const QString &name) { return sceneItem(window->contentItem(), name); };
    const auto touch = QTest::createTouchDevice();
    const auto tap = [&, touch](const QString &name) {
        if (!QTest::qWaitFor([&] { return item(name) && item(name)->isVisible(); }, 5000))
            return false;
        if (window->grabWindow().isNull())
            return false;
        if (!QTest::qWaitFor([&] { return item(name) && item(name)->isVisible(); }, 5000))
            return false;
        return CheckedTouch::tapControl(window, touch, item(name));
    };
    enableRadiusWidget(window, item, tap);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(item(QStringLiteral("radiusRulerLayer")) && item(QStringLiteral("radiusRulerLayer"))->isVisible());
    auto *layer = item(QStringLiteral("radiusRulerLayer"));
    QVERIFY(layer->property("spacing").toDouble() > 0);
    QVERIFY(layer->property("roundedDistance").toDouble() > 0);
    auto *measureAction = window->findChild<QObject *>(QStringLiteral("measureRouteAction"));
    QVERIFY(measureAction && QMetaObject::invokeMethod(measureAction, "trigger"));
    QTRY_VERIFY(window->property("measuring").toBool());
    QTRY_VERIFY(!layer->isVisible());
    QVERIFY(QMetaObject::invokeMethod(window, "stopMeasurement"));
    QTRY_VERIFY(!window->property("measuring").toBool());
    QTRY_VERIFY(layer->isVisible());
    saveScreenshot(window, QStringLiteral("phone-radius-ruler-before-touch.png"));
    cycleRadiusModes(window, profiles, item, tap);
    if (QTest::currentTestFailed())
        return;
    checkRulerScale(map, layer, profiles);
}

namespace {
template<typename Item, typename Tap>
void enableTapRuler(QQuickWindow *window, MapView *map, QPointingDevice *touch,
                    const Item &item, const Tap &tap, bool initiallyVisible)
{
    auto *action = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(item("mapConfigurationList"));
    auto *list = item("mapConfigurationList");
    const auto initialY = list->property("contentY").toReal();
    const auto inViewport = [&] {
        auto *target = item("distanceByTap");
        if (!target || !target->isVisible())
            return false;
        const auto rect = target->mapRectToScene(target->boundingRect());
        return list->mapRectToScene(list->boundingRect()).contains(rect)
            && QRectF(QPointF(), QSizeF(window->size())).contains(rect);
    };
    QTRY_COMPARE(inViewport(), initiallyVisible);
    const QPoint bottom = list->mapToScene({list->width() * 0.6, list->height() * 0.8}).toPoint();
    const QPoint top = list->mapToScene({list->width() * 0.6, list->height() * 0.3}).toPoint();
    qInfo() << "Distance swipe initial" << initiallyVisible << "viewport"
            << list->mapRectToScene(list->boundingRect()) << "target"
            << (item("distanceByTap") ? item("distanceByTap")->mapRectToScene(item("distanceByTap")->boundingRect()) : QRectF())
            << "contentY" << initialY << "touch" << bottom << top;
    for (int swipe = 0; swipe < 10 && !inViewport(); ++swipe) {
        const auto previousY = list->property("contentY").toReal();
        auto sequence = QTest::touchEvent(window, touch);
        sequence.press(0, bottom, window).commit();
        for (int step = 1; step <= 12; ++step) {
            QTest::qWait(20);
            sequence.move(0, bottom + (top - bottom) * step / 12, window).commit();
        }
        sequence.release(0, top, window).commit();
        QTRY_VERIFY(list->property("contentY").toReal() > previousY
                    && !list->property("moving").toBool());
    }
    if (!initiallyVisible)
        QVERIFY(list->property("contentY").toReal() > initialY);
    QVERIFY(inViewport());
    qInfo() << "Distance swipe final" << "viewport" << list->mapRectToScene(list->boundingRect())
            << "target" << item("distanceByTap")->mapRectToScene(item("distanceByTap")->boundingRect())
            << "contentY" << list->property("contentY");
    QSignalSpy rowClicked(item("distanceByTap"), SIGNAL(clicked()));
    QSignalSpy rowPressed(item("distanceByTap"), SIGNAL(pressed()));
    tap(sceneCenter(item("distanceByTap")));
    QTRY_COMPARE(rowPressed.count(), 1);
    QTRY_COMPARE(rowClicked.count(), 1);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("distanceByTapDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("showDistanceByTap"));
    QVERIFY(!item("distanceByTapTextSize")->isEnabled());
    tap(sceneCenter(item("showDistanceByTap")));
    QTRY_VERIFY(map->distanceByTap());
    QVERIFY(item("distanceByTapTextSize")->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
    QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
    QVERIFY(layersReady(window));
}
}

void MapViewTest::measuresDistanceByTap()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("ruler.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    auto *device = new TestPositionSource;
    MapLocation location(device);
    {
        QQmlApplicationEngine engine;
        auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                               {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                               {QStringLiteral("location"), QVariant::fromValue(&location)}});
        QVERIFY(window);
        auto *map = window->findChild<MapView *>();
        QVERIFY(map);
        MapSession session(*map, settings, &profiles);
        QSignalSpy settingsChanged(map, &MapView::distanceByTapSettingsChanged);
        QVERIFY(settingsChanged.isValid());
        map->setDistanceByTap(false);
        map->setDistanceByTapLarge(false);
        QCOMPARE(settingsChanged.size(), 0);
        map->setDistanceByTap(true);
        QCOMPARE(settingsChanged.size(), 1);
        map->setDistanceByTap(true);
        QCOMPARE(settingsChanged.size(), 1);
        map->setDistanceByTap(false);
        QCOMPARE(settingsChanged.size(), 2);
        map->setDistanceByTapLarge(true);
        QCOMPARE(settingsChanged.size(), 3);
        map->setDistanceByTapLarge(true);
        QCOMPARE(settingsChanged.size(), 3);
        map->setDistanceByTapLarge(false);
        QCOMPARE(settingsChanged.size(), 4);
        const auto firstRevision = map->m_tapRuler.begin();
        map->clearRuler();
        const auto replacementRevision = map->m_tapRuler.begin();
        QVERIFY(replacementRevision != firstRevision);
        map->reportRuler(firstRevision, {{1, 2}, {3, 4}, 5, false});
        QCOMPARE(map->rulerDistance(), 0.0);
        map->reportRuler(replacementRevision, {{1, 2}, {3, 4}, 5, false});
        QCOMPARE(map->rulerDistance(), 5.0);
        map->clearRuler();
        QCOMPARE(map->rulerDistance(), 0.0);
        const QPointF center(24.159547, 56.92607);
        map->restoreMaps({testMap()}, center, 16);
        QTRY_COMPARE(map->zoom(), 16);
        QTRY_VERIFY_WITH_TIMEOUT(hasMapDetail(mapImage(window)), 15000);

        auto *touch = QTest::createTouchDevice();
        const auto tap = [&](const QPoint &point) {
            QTest::touchEvent(window, touch).press(0, point, window);
            QTest::touchEvent(window, touch).release(0, point, window);
        };
        const auto twoFingerTap = [&](const QPoint &first, const QPoint &second) {
            QTest::touchEvent(window, touch).press(0, first, window).press(1, second, window);
            QTest::touchEvent(window, touch).release(0, first, window).release(1, second, window);
        };
        const auto item = [window](const char *name) {
            return sceneItem(window->contentItem(), QString::fromLatin1(name));
        };
        const auto screenCenter = sceneCenter(map);
        const auto first = screenCenter - QPoint(72, 10);
        const auto second = screenCenter + QPoint(76, 24);
        QVERIFY(!map->distanceByTap());
        twoFingerTap(first, second);
        QTRY_COMPARE(map->zoom(), 15);
        QCOMPARE(map->rulerDistance(), 0.0);

        enableTapRuler(window, map, touch, item, tap, true);
        if (QTest::currentTestFailed())
            return;
        map->setDistanceByTap(false);
        window->resize(390, 380);
        QTRY_COMPARE(window->height(), 380);
        enableTapRuler(window, map, touch, item, tap, false);
        if (QTest::currentTestFailed())
            return;
        window->resize(390, 720);
        QTRY_COMPARE(window->height(), 720);

        // A single tap without a location is a normal map tap.
        tap(first);
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
        QCOMPARE(map->rulerDistance(), 0.0);
        twoFingerTap(first, second);
        QTRY_VERIFY(map->rulerDistance() > 0);
        const double twoFingerDistance = map->rulerDistance();
        const auto sceneStart = map->mapToScene(map->rulerStart());
        const auto sceneEnd = map->mapToScene(map->rulerEnd());
        QVERIFY((QLineF(sceneStart, first).length() < 3 && QLineF(sceneEnd, second).length() < 3)
                || (QLineF(sceneStart, second).length() < 3 && QLineF(sceneEnd, first).length() < 3));
        QCOMPARE(map->zoom(), 15);
        QTRY_VERIFY(item("tapDistanceRuler") && item("tapDistanceRuler")->isVisible());
        QCOMPARE(item("tapDistanceLabel")->property("text").toString(),
                 UnitFormatter::distance(twoFingerDistance, profiles.distanceUnit()));
        saveScreenshot(window, QStringLiteral("phone-distance-by-tap.png"));
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
        const auto previousStart = map->rulerStart();
        const auto previousEnd = map->rulerEnd();
        const auto previousRevision = map->m_tapRuler.revision();
        QSignalSpy rulerChanged(map, &MapView::rulerChanged);
        auto sequence = QTest::touchEvent(window, touch);
        sequence.press(0, first + QPoint(15, 20), window).commit();
        sequence.stationary(0).press(1, second + QPoint(15, 20), window).commit();
        QTouchEvent cancel(QEvent::TouchCancel, touch);
        QCoreApplication::sendEvent(window, &cancel);
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100);
        QCOMPARE(rulerChanged.size(), 0);
        QCOMPARE(map->rulerDistance(), twoFingerDistance);
        QCOMPARE(map->rulerStart(), previousStart);
        QCOMPARE(map->rulerEnd(), previousEnd);
        QCOMPARE(map->m_tapRuler.revision(), previousRevision);
        QVERIFY(item("tapDistanceRuler")->isVisible());
        QCOMPARE(item("tapDistanceLabel")->property("text").toString(),
                 UnitFormatter::distance(twoFingerDistance, profiles.distanceUnit()));
        saveScreenshot(window, QStringLiteral("phone-distance-after-cancel.png"));
        twoFingerTap(first + QPoint(15, 20), second + QPoint(15, 20));
        QTRY_VERIFY(map->m_tapRuler.revision() != previousRevision);
        QTRY_VERIFY(map->rulerDistance() > 0);
        QTRY_COMPARE_WITH_TIMEOUT(map->rulerDistance(), 0.0, 5000);

        QVERIFY(location.startUpdates());
        device->report(center, 1);
        tap(second);
        QTRY_VERIFY(map->rulerDistance() > 0 && map->rulerDistance() < twoFingerDistance);
        const auto pinchCenter = sceneCenter(map) - QPoint(0, 100);
        QTest::touchEvent(window, touch).press(0, pinchCenter - QPoint(30, 0), window)
                                       .press(1, pinchCenter + QPoint(30, 0), window);
        QTest::touchEvent(window, touch).move(0, pinchCenter - QPoint(55, 0), window)
                                       .move(1, pinchCenter + QPoint(55, 0), window);
        QTest::touchEvent(window, touch).move(0, pinchCenter - QPoint(110, 0), window)
                                        .move(1, pinchCenter + QPoint(110, 0), window);
        QTRY_COMPARE_WITH_TIMEOUT(map->rulerDistance(), 0.0, 1500);
        QTest::touchEvent(window, touch).release(0, pinchCenter - QPoint(110, 0), window)
                                        .release(1, pinchCenter + QPoint(110, 0), window);
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 50);
        QCOMPARE(map->rulerDistance(), 0.0);

        map->setDistanceByTapLarge(true);
        profiles.setActive(QStringLiteral("bicycle"));
        QVERIFY(!map->distanceByTap());
        QVERIFY(!map->distanceByTapLarge());
        profiles.setActive(QStringLiteral("default"));
        QVERIFY(map->distanceByTap());
        QVERIFY(map->distanceByTapLarge());
    }

    MapView restored;
    MapSession session(restored, settings, &profiles);
    QVERIFY(restored.distanceByTap());
    QVERIFY(restored.distanceByTapLarge());
}
