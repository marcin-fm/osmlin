#include "MapMarkerTest.h"

#include "map/MapView.h"
#include "mapview/MainWindow.h"

#include <QJSValue>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QtTest>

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
