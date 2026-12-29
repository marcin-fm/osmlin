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
    auto *window = MapViewTestSupport::loadMainWindow(engine, {});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    auto *panel = window->findChild<QObject *>(QStringLiteral("placePanel"));
    QVERIFY(map);
    QVERIFY(panel);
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
