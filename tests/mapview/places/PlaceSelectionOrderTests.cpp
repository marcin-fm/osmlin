#include <OsmAndCore/QtExtensions.h>

#include "MapMarkerTest.h"

#include "map/MapView.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"

#include <QLineF>
#include <QJSValue>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QtTest>
#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Utilities.h>
#include <QScopeGuard>
#include <mutex>
#include <condition_variable>
#include <chrono>

namespace {
QVariant plainValue(const QVariant &value)
{
    return value.metaType() == QMetaType::fromType<QJSValue>()
        ? value.value<QJSValue>().toVariant() : value;
}

QObject *observeSelection(QQmlApplicationEngine &engine, QObject *panel, MapView *map)
{
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        QtObject {
            required property var panel
            required property var map
            property var events: []
            property bool replaceOnClose: false
            property var observer: Connections {
                target: panel
                function onOpenedChanged() {
                    events = events.concat([{
                        event: panel.opened ? "opened" : "closing",
                        name: panel.placeName,
                        wikipedia: panel.wikipedia,
                        poi: panel.osmPoi.id || "",
                        x: panel.location.x
                    }])
                    if (!panel.opened && replaceOnClose) {
                        replaceOnClose = false
                        map.mapPointSelected(Qt.point(30, 40))
                    }
                }
                function onClosed() {
                    events = events.concat([{event: "closed", opened: panel.opened, x: panel.location.x}])
                }
            }
        }
    )", QUrl(QStringLiteral("qrc:/PlaceSelectionObserver.qml")));
    if (!QTest::qWaitFor([&component] { return component.status() != QQmlComponent::Loading; }, 5000)
        || !component.isReady()) {
        qWarning() << component.errors();
        return nullptr;
    }
    return component.createWithInitialProperties({{QStringLiteral("panel"), QVariant::fromValue(panel)},
                                                   {QStringLiteral("map"), QVariant::fromValue(map)}});
}
}

void MapMarkerTest::observesPlaceSelectionPublicationOrder()
{
    QQmlApplicationEngine engine;
    auto *window = MapViewTestSupport::loadMainWindow(engine, {{QStringLiteral("width"), 390},
                                                                {QStringLiteral("height"), 720}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *panel = window->findChild<QObject *>(QStringLiteral("placePanel"));
    QVERIFY(map);
    QVERIFY(panel);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    auto *baselineDrag = window->findChild<QObject *>(QStringLiteral("testMapDragHandler"));
    QVERIFY(baselineDrag);
    QSignalSpy baselineChanges(baselineDrag, SIGNAL(activeChanged()));
    auto *baselineTouch = QTest::createTouchDevice();
    const QPoint baselineStart(190, 250);
    const auto baselineCenter = map->center();
    QTest::touchEvent(window, baselineTouch).press(0, baselineStart, window);
    QTest::qWait(50);
    for (int step = 1; step <= 8; ++step) {
        QTest::qWait(20);
        QTest::touchEvent(window, baselineTouch).move(0, baselineStart + QPoint(100 * step / 8, 0), window);
    }
    QTest::touchEvent(window, baselineTouch).release(0, baselineStart + QPoint(100, 0), window);
    QTRY_VERIFY(!baselineChanges.isEmpty());
    QTRY_VERIFY(map->center() != baselineCenter);
    QScopedPointer<QObject> observer(observeSelection(engine, panel, map));
    QVERIFY(observer);

    map->poiSelected(QPointF(12, 34), QStringLiteral("Library"), QStringLiteral("Books"), true,
                     {{QStringLiteral("id"), QStringLiteral("poi-1")}});
    const auto events = plainValue(observer->property("events")).toList();
    QCOMPARE(events.size(), 1);
    const auto opened = events.at(0).toMap();
    QCOMPARE(opened.value(QStringLiteral("event")).toString(), QStringLiteral("opened"));
    QCOMPARE(opened.value(QStringLiteral("name")).toString(), QStringLiteral("Library"));
    QCOMPARE(opened.value(QStringLiteral("wikipedia")).toBool(), false);
    QCOMPARE(opened.value(QStringLiteral("poi")).toString(), QString());
    QCOMPARE(panel->property("wikipedia").toBool(), true);
    QCOMPARE(plainValue(panel->property("osmPoi")).toMap().value(QStringLiteral("id")).toString(),
             QStringLiteral("poi-1"));

    map->mapPointSelected(QPointF(15, 35));
    QCOMPARE(panel->property("location").toPointF(), QPointF(15, 35));
    QVERIFY(!panel->property("wikipedia").toBool());
    QVERIFY(plainValue(panel->property("osmPoi")).toMap().isEmpty());
    QCOMPARE(plainValue(observer->property("events")).toList().size(), 1);

    const QVariantMap first{{QStringLiteral("location"), QPointF(1, 2)},
                            {QStringLiteral("name"), QStringLiteral("First")},
                            {QStringLiteral("category"), QStringLiteral("Cafe")},
                            {QStringLiteral("wikipedia"), false},
                            {QStringLiteral("osmPoi"), QVariantMap{}}};
    QVariantMap second = first;
    second[QStringLiteral("location")] = QPointF(3, 4);
    second[QStringLiteral("name")] = QStringLiteral("Second");
    second[QStringLiteral("osmPoi")] = QVariantMap{{QStringLiteral("id"), QStringLiteral("poi-2")}};
    map->multiplePoisSelected({first, second});
    auto *chooser = window->findChild<QObject *>(QStringLiteral("multiplePoiChooser"));
    QVERIFY(chooser);
    QTRY_VERIFY(chooser->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(chooser, "reject"));
    QTRY_VERIFY(!chooser->property("opened").toBool());
    QCOMPARE(panel->property("location").toPointF(), QPointF(15, 35));
    map->multiplePoisSelected({first, second});
    QTRY_VERIFY(chooser->property("opened").toBool());
    QQuickItem *choice = nullptr;
    QTRY_VERIFY((choice = MapViewTestSupport::visibleItemWithText(window, QStringLiteral("Second — Cafe"))));
    const auto chooserLeft = choice->mapToScene(QPointF(0, 0)).x();
    QVERIFY(chooserLeft > 0);
    QVERIFY(choice->mapToScene(QPointF(choice->width(), 0)).x() < window->width());
    QVERIFY(choice->height() >= 32);
    const auto position = MapViewTestSupport::sceneCenter(choice);
    auto *touch = QTest::createTouchDevice();
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_COMPARE(panel->property("location").toPointF(), QPointF(3, 4));
    QTRY_VERIFY(!chooser->property("opened").toBool());
    QCOMPARE(panel->property("placeName").toString(), QStringLiteral("Second"));
    QCOMPARE(plainValue(panel->property("osmPoi")).toMap().value(QStringLiteral("id")).toString(),
             QStringLiteral("poi-2"));
    // Let the selected place's asynchronous reveal finish before checking that
    // scrolling the next chooser leaves the map stationary.
    QTRY_VERIFY_WITH_TIMEOUT(QLineF(map->center(), QPointF(3, 4)).length() < 0.02, 5000);

    QVariantList many;
    for (int i = 0; i < 30; ++i) {
        QVariantMap item = first;
        item[QStringLiteral("name")] = QStringLiteral("Place %1 with a deliberately long name for a narrow screen").arg(i);
        item[QStringLiteral("category")] = QStringLiteral("A long category that also needs wrapping");
        item[QStringLiteral("osmPoi")] = QVariantMap{{QStringLiteral("id"), QString::number(i)}};
        many.append(item);
    }
    QSignalSpy points(map, &MapView::mapPointSelected);
    QSignalSpy pois(map, &MapView::poiSelected);
    auto *drag = window->findChild<QObject *>(QStringLiteral("testMapDragHandler"));
    QVERIFY(drag);
    QSignalSpy dragChanges(drag, SIGNAL(activeChanged()));
    QVERIFY(dragChanges.isValid());
    const auto center = map->center();
    const auto zoom = map->zoom();
    map->multiplePoisSelected(many);
    QTRY_VERIFY(chooser->property("opened").toBool());
    auto *list = MapViewTestSupport::sceneItem(window->contentItem(), QStringLiteral("multiplePoiList"));
    QVERIFY(list);
    auto *outer = list->parentItem();
    QVERIFY(outer);
    const auto left = outer->mapToScene(QPointF(0, 0)).x();
    const auto right = window->width() - outer->mapToScene(QPointF(outer->width(), 0)).x();
    QVERIFY(left > 0 && right > 0);
    QVERIFY2(qAbs(left - right) <= 2,
             qPrintable(QStringLiteral("window=%1 left=%2 right=%3 width=%4 popupX=%5 popupWidth=%6 insets=%7,%8 margins=%9,%10,%11")
                            .arg(window->width()).arg(left).arg(right).arg(outer->width())
                            .arg(chooser->property("x").toReal()).arg(chooser->property("width").toReal())
                            .arg(chooser->property("leftInset").toReal()).arg(chooser->property("rightInset").toReal())
                            .arg(chooser->property("margins").toReal()).arg(chooser->property("leftMargin").toReal())
                            .arg(chooser->property("rightMargin").toReal())));
    QTRY_VERIFY(list->property("contentHeight").toReal() > list->height());
    const auto middle = MapViewTestSupport::sceneCenter(list);
    MapViewTestSupport::saveScreenshot(window, QStringLiteral("crowded-poi-overflow-start.png"));
    const auto initialY = list->property("contentY").toReal();
    QTest::qWait(500);
    auto *swipeTouch = QTest::createTouchDevice();
    for (int swipe = 0; swipe < 60; ++swipe) {
        QTest::touchEvent(window, swipeTouch).press(0, middle + QPoint(0, 100), window);
        QTest::qWait(50);
        for (int y = 80; y >= -100; y -= 20) {
            QTest::qWait(15);
            QTest::touchEvent(window, swipeTouch).move(0, middle + QPoint(0, y), window);
        }
        QTest::touchEvent(window, swipeTouch).release(0, middle + QPoint(0, -100), window);
        QTest::qWait(150);
        if (list->property("atYEnd").toBool()
            && list->property("contentY").toReal() > initialY)
            break;
    }
    QVERIFY(list->property("contentY").toReal() > initialY);
    QTRY_VERIFY(list->property("atYEnd").toBool());
    QTRY_VERIFY(!list->property("moving").toBool());
    QTRY_VERIFY(MapViewTestSupport::visibleItemWithText(
        window, QStringLiteral("Place 29 with a deliberately long name for a narrow screen — A long category that also needs wrapping")));
    MapViewTestSupport::saveScreenshot(window, QStringLiteral("crowded-poi-overflow.png"));
    QCOMPARE(map->center(), center);
    QCOMPARE(map->zoom(), zoom);
    QCOMPARE(dragChanges.size(), 0);
    auto *last = MapViewTestSupport::visibleItemWithText(
        window, QStringLiteral("Place 29 with a deliberately long name for a narrow screen — A long category that also needs wrapping"));
    const auto lastPosition = MapViewTestSupport::sceneCenter(last);
    QTest::touchEvent(window, swipeTouch).press(0, lastPosition, window);
    QTest::qWait(50);
    QTest::touchEvent(window, swipeTouch).release(0, lastPosition, window);
    QTRY_VERIFY(!chooser->property("opened").toBool());
    QCOMPARE(plainValue(panel->property("osmPoi")).toMap().value(QStringLiteral("id")).toString(), QStringLiteral("29"));
    map->multiplePoisSelected(many);
    QTRY_VERIFY(chooser->property("opened").toBool());
    auto *cancel = MapViewTestSupport::visibleItemWithText(window, QStringLiteral("Cancel"));
    QVERIFY(cancel);
    QVERIFY(cancel->mapToScene(QPointF(0, 0)).x() > 0);
    QVERIFY(cancel->mapToScene(QPointF(cancel->width(), 0)).x() < window->width());
    const auto cancelPosition = MapViewTestSupport::sceneCenter(cancel);
    QTest::touchEvent(window, touch).press(0, cancelPosition, window);
    QTest::touchEvent(window, touch).release(0, cancelPosition, window);
    QTRY_VERIFY(!chooser->property("opened").toBool());
    QCOMPARE(points.size(), 0);
    QCOMPARE(pois.size(), 0);
    QCOMPARE(plainValue(panel->property("osmPoi")).toMap().value(QStringLiteral("id")).toString(), QStringLiteral("29"));
    QCOMPARE(map->center(), center);
    QCOMPARE(map->zoom(), zoom);
    QCOMPARE(dragChanges.size(), 0);
    QVariantMap favorite = first;
    favorite[QStringLiteral("name")] = QStringLiteral("Favorite at end");
    favorite[QStringLiteral("favorite")] = true;
    favorite[QStringLiteral("favoriteIndex")] = 0;
    favorite[QStringLiteral("description")] = QStringLiteral("Saved place");
    favorite[QStringLiteral("address")] = QStringLiteral("Favorite address");
    many[29] = favorite;
    map->multiplePoisSelected(many);
    QTRY_VERIFY(chooser->property("opened").toBool());
    QTRY_VERIFY(list->property("contentHeight").toReal() > list->height());
    const auto mixedStartY = list->property("contentY").toReal();
    MapViewTestSupport::saveScreenshot(window, QStringLiteral("mixed-favorite-poi-overflow-start.png"));
    for (int swipe = 0; swipe < 60 && !list->property("atYEnd").toBool(); ++swipe) {
        QTest::touchEvent(window, swipeTouch).press(0, middle + QPoint(0, 100), window);
        QTest::qWait(50);
        for (int y = 80; y >= -100; y -= 20) {
            QTest::qWait(15);
            QTest::touchEvent(window, swipeTouch).move(0, middle + QPoint(0, y), window);
        }
        QTest::touchEvent(window, swipeTouch).release(0, middle + QPoint(0, -100), window);
        QTest::qWait(150);
    }
    QVERIFY(list->property("contentY").toReal() > mixedStartY);
    QTRY_VERIFY(list->property("atYEnd").toBool());
    QTRY_VERIFY(!list->property("moving").toBool());
    QTRY_VERIFY(MapViewTestSupport::visibleItemWithText(window, QStringLiteral("Favorite at end — Favorite 1 — Favorite address")));
    MapViewTestSupport::saveScreenshot(window, QStringLiteral("mixed-favorite-poi-overflow-end.png"));
    cancel = MapViewTestSupport::visibleItemWithText(window, QStringLiteral("Cancel"));
    QVERIFY(cancel);
    const auto mixedCancel = MapViewTestSupport::sceneCenter(cancel);
    QTest::touchEvent(window, swipeTouch).press(0, mixedCancel, window).commit();
    QTest::qWait(50);
    QTest::touchEvent(window, swipeTouch).release(0, mixedCancel, window).commit();
    QTRY_VERIFY(!chooser->property("opened").toBool());
    QCOMPARE(points.size(), 0);
    QCOMPARE(pois.size(), 0);
    QCOMPARE(plainValue(panel->property("osmPoi")).toMap().value(QStringLiteral("id")).toString(), QStringLiteral("29"));
    QCOMPARE(dragChanges.size(), 0);
    MapViewTestSupport::saveScreenshot(window, QStringLiteral("mixed-favorite-poi-cancel.png"));
    QVERIFY(QMetaObject::invokeMethod(panel, "dismiss"));
    QTRY_VERIFY(!panel->property("opened").toBool());
    QTRY_VERIFY(drag->property("enabled").toBool());
    const QPoint start(190, 250);
    QTest::touchEvent(window, swipeTouch).press(0, start, window);
    QTest::qWait(50);
    for (int step = 1; step <= 8; ++step) {
        QTest::qWait(20);
        QTest::touchEvent(window, swipeTouch).move(0, start + QPoint(100 * step / 8, 0), window);
    }
    QTest::touchEvent(window, swipeTouch).release(0, start + QPoint(100, 0), window);
    QTRY_VERIFY(!dragChanges.isEmpty());
    QTRY_VERIFY(map->center() != center);
}

void MapMarkerTest::chooserPreservesPendingRevealOnCancelAndReplacesItOnSelection()
{
    QQmlApplicationEngine engine;
    auto *window = MapViewTestSupport::loadMainWindow(engine,
        {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
        MapViewTestSupport::MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *panel = window->findChild<QObject *>(QStringLiteral("placePanel"));
    QVERIFY(map && panel);
    const QPointF center(24.159547, 56.92607);
    const QPointF a(24.159547, 56.9247);
    const QPointF b(24.159547, 56.9273);
    const auto fixture = MapViewTestSupport::testMap();
    map->restoreMaps({fixture}, center, 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_VERIFY(MapViewTestSupport::hasMapDetail(MapViewTestSupport::mapImage(window)));
    QTRY_VERIFY(QLineF(map->center(), center).length() < 0.00001);

    struct Barrier {
        std::mutex mutex;
        std::condition_variable changed;
        bool armed = false;
        bool entered = false;
        bool released = false;
        bool timedOut = false;
    };
    const auto barrier = std::make_shared<Barrier>();
    map->m_renderObserver = [barrier](OsmAnd::IMapRenderer *renderer, qreal) {
        if (!renderer)
            return;
        std::unique_lock lock(barrier->mutex);
        if (!barrier->armed)
            return;
        barrier->armed = false;
        barrier->entered = true;
        barrier->changed.notify_all();
        if (!barrier->changed.wait_for(lock, std::chrono::seconds(10), [&] { return barrier->released; }))
            barrier->timedOut = true;
    };
    const auto cleanup = qScopeGuard([map, barrier] {
        {
            std::lock_guard lock(barrier->mutex);
            barrier->released = true;
        }
        barrier->changed.notify_all();
        map->m_renderObserver = {};
    });
    const auto arm = [&] {
        std::lock_guard lock(barrier->mutex);
        barrier->armed = true;
        barrier->entered = false;
        barrier->released = false;
        barrier->timedOut = false;
    };
    const auto entered = [&] {
        std::lock_guard lock(barrier->mutex);
        return barrier->entered && !barrier->timedOut;
    };
    const auto release = [&] {
        {
            std::lock_guard lock(barrier->mutex);
            barrier->released = true;
        }
        barrier->changed.notify_all();
    };
    const auto queueA = [&] {
        arm();
        map->revealPlace(a, QRectF(40, 40, 310, 80));
    };
    QVariantMap first{{QStringLiteral("location"), a}, {QStringLiteral("name"), QStringLiteral("A")},
                      {QStringLiteral("category"), QStringLiteral("Cafe")}};
    QVariantMap second = first;
    second[QStringLiteral("location")] = b;
    second[QStringLiteral("name")] = QStringLiteral("B");
    map->multiplePoisSelected({first, second});
    auto *chooser = window->findChild<QObject *>(QStringLiteral("multiplePoiChooser"));
    QVERIFY(chooser);
    QTRY_VERIFY(chooser->property("opened").toBool());
    queueA();
    QTRY_VERIFY_WITH_TIMEOUT(entered(), 5000);
    QQuickItem *cancel = nullptr;
    QTRY_VERIFY((cancel = MapViewTestSupport::visibleItemWithText(window, QStringLiteral("Cancel"))));
    auto *touch = QTest::createTouchDevice();
    const auto cancelPosition = MapViewTestSupport::sceneCenter(cancel);
    QTest::touchEvent(window, touch).press(0, cancelPosition, window).commit();
    QTest::touchEvent(window, touch).release(0, cancelPosition, window).commit();
    QTRY_VERIFY(!chooser->property("opened").toBool());
    QVERIFY(!panel->property("opened").toBool());
    release();
    QTRY_VERIFY_WITH_TIMEOUT(QLineF(map->center(), center).length() > 0.00001, 5000);

    map->showPlace(center);
    QTRY_VERIFY(QLineF(map->center(), center).length() < 0.00001);
    map->multiplePoisSelected({first, second});
    QTRY_VERIFY(chooser->property("opened").toBool());
    queueA();
    QTRY_VERIFY_WITH_TIMEOUT(entered(), 5000);
    QQuickItem *choice = nullptr;
    QTRY_VERIFY((choice = MapViewTestSupport::visibleItemWithText(window, QStringLiteral("B — Cafe"))));
    const auto choicePosition = MapViewTestSupport::sceneCenter(choice);
    QTest::touchEvent(window, touch).press(0, choicePosition, window).commit();
    QTest::touchEvent(window, touch).release(0, choicePosition, window).commit();
    QTRY_VERIFY(!chooser->property("opened").toBool());
    QTRY_COMPARE(panel->property("location").toPointF(), b);
    release();
    QTRY_VERIFY_WITH_TIMEOUT(QLineF(map->center(), center).length() > 0.00001, 5000);
    QTest::qWait(700);
    QVERIFY2(map->center().y() > center.y(), "B reveal must replace the pending A reveal");
    QCOMPARE(panel->property("placeName").toString(), QStringLiteral("B"));
}

void MapMarkerTest::observesReentrantPlaceReplacementDuringDismissal()
{
    QQmlApplicationEngine engine;
    auto *window = MapViewTestSupport::loadMainWindow(engine, {});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *panel = window->findChild<QObject *>(QStringLiteral("placePanel"));
    QVERIFY(map);
    QVERIFY(panel);
    QScopedPointer<QObject> observer(observeSelection(engine, panel, map));
    QVERIFY(observer);

    map->mapPointSelected(QPointF(10, 20));
    QVERIFY(panel->property("opened").toBool());
    QVERIFY(observer->setProperty("events", QVariantList{}));
    // Inject a synchronous replacement to pin signal order, independent of rendering.
    QVERIFY(observer->setProperty("replaceOnClose", true));
    QVERIFY(QMetaObject::invokeMethod(panel, "dismiss"));

    const auto events = plainValue(observer->property("events")).toList();
    QCOMPARE(events.size(), 3);
    QCOMPARE(events.at(0).toMap().value(QStringLiteral("event")).toString(), QStringLiteral("closing"));
    QCOMPARE(events.at(1).toMap().value(QStringLiteral("event")).toString(), QStringLiteral("opened"));
    QCOMPARE(events.at(1).toMap().value(QStringLiteral("x")).toDouble(), 30.0);
    QCOMPARE(events.at(2).toMap().value(QStringLiteral("event")).toString(), QStringLiteral("closed"));
    QCOMPARE(events.at(2).toMap().value(QStringLiteral("opened")).toBool(), true);
    QCOMPARE(events.at(2).toMap().value(QStringLiteral("x")).toDouble(), 30.0);
    QVERIFY(panel->property("opened").toBool());
    QCOMPARE(panel->property("location").toPointF(), QPointF(30, 40));
}

void MapMarkerTest::revealsSelectedPlaceAboveCompactSheet()
{
    QQmlApplicationEngine engine;
    auto *window = MapViewTestSupport::loadMainWindow(engine,
        {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
        MapViewTestSupport::MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *panel = window->findChild<QObject *>(QStringLiteral("placePanel"));
    QVERIFY(map);
    QVERIFY(panel);
    const QPointF center(24.159547, 56.92607);
    const QPointF selected(24.159547, 56.9247);
    const auto fixture = MapViewTestSupport::testMap();
    map->restoreMaps({fixture}, center, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    QTRY_VERIFY(MapViewTestSupport::hasMapDetail(MapViewTestSupport::mapImage(window)));
    QTRY_VERIFY(QLineF(map->center(), center).length() < 0.00001);
    struct Projection { std::mutex mutex; QPointF point{-1, -1}; unsigned frame = 0; };
    auto projection = std::make_shared<Projection>();
    map->m_renderObserver = [projection, selected](OsmAnd::IMapRenderer *renderer, qreal scale) {
        if (!renderer)
            return;
        OsmAnd::PointI pixel;
        const auto location = OsmAnd::Utilities::convertLatLonTo31({selected.y(), selected.x()});
        if (renderer->obtainScreenPointFromPosition(location, pixel, true)) {
            std::lock_guard lock(projection->mutex);
            projection->point = QPointF(pixel.x / scale, pixel.y / scale);
            ++projection->frame;
        }
    };
    const auto cleanup = qScopeGuard([map] { map->m_renderObserver = {}; });
    const auto point = [projection] {
        std::lock_guard lock(projection->mutex);
        return projection->point;
    };
    map->update();
    QTRY_VERIFY(point().x() >= 0);
    const auto before = point();
    const float zoom = map->zoom();
    map->poiSelected(selected, QStringLiteral("Library"), QStringLiteral("Books"), false, {});
    QTRY_VERIFY(panel->property("opened").toBool());
    auto *panelItem = qobject_cast<QQuickItem *>(panel);
    QVERIFY(panelItem);
    const auto top = panelItem->mapToItem(map, QPointF()).y();
    QVERIFY(before.y() >= top);
    QTRY_VERIFY(point().y() <= top - 39);
    QCOMPARE(map->zoom(), zoom);
    const auto firstCenter = map->center();
    QVERIFY(panel->setProperty("detailsExpanded", true));
    QTRY_VERIFY(QLineF(map->center(), firstCenter).length() > 0.00001);
    QTRY_VERIFY(point().y() <= panelItem->mapToItem(map, QPointF()).y() - 39);
    QCOMPARE(map->zoom(), zoom);
    QVERIFY(panel->setProperty("fullDetails", true));
    QTest::qWait(500);
    const auto fullCenter = map->center();
    QTest::qWait(500);
    QCOMPARE(map->center(), fullCenter);
    QCOMPARE(map->zoom(), zoom);

    // Queue cancellation after an obstructed reveal in the same renderer batch.
    // The following frame must not resurrect the reveal after the newer input.
    const QList<MapRenderInput::Type> cancellations = {
        MapRenderInput::Begin, MapRenderInput::Move, MapRenderInput::Zoom, MapRenderInput::HidePlace
    };
    for (const auto type : cancellations) {
        const auto beforeCancel = map->center();
        MapRenderInput reveal{MapRenderInput::RevealPlace};
        reveal.position = selected;
        reveal.safeRect = QRectF(0, 0, 390, 40);
        map->m_inputs.append(reveal);
        MapRenderInput cancel{type};
        cancel.position = QPointF(195, 360);
        map->m_inputs.append(cancel);
        map->update();
        QTest::qWait(700);
        QVERIFY2(QLineF(map->center(), beforeCancel).length() < 0.00001,
                 qPrintable(QStringLiteral("camera moved after cancellation type %1").arg(type)));
    }
    // An empty reveal represents full-screen details and cancels the queued reveal.
    const auto beforeFullScreen = map->center();
    MapRenderInput reveal{MapRenderInput::RevealPlace};
    reveal.position = selected;
    reveal.safeRect = QRectF(0, 0, 390, 40);
    map->m_inputs.append(reveal);
    map->m_inputs.append(MapRenderInput{MapRenderInput::RevealPlace});
    map->update();
    QTest::qWait(700);
    QVERIFY(QLineF(map->center(), beforeFullScreen).length() < 0.00001);
}
