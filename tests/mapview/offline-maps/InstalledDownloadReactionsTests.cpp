#include "OfflineMapsTest.h"

#include "map/MapView.h"

#include <QMetaObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QJSValue>
#include <QUrl>
#include <QtTest>

#include <memory>

void OfflineMapsTest::installedDownloadReactionsTrackServiceLifecycle()
{
    QQmlEngine engine;
    QQmlComponent fixture(&engine);
    fixture.setData(R"(
        import QtQuick
        import QtQml
        import Osmlin

        Item {
            id: fixture
            property var events: []
            property var sources: ({})
            property var activations: []
            property var deactivations: []
            property int fontInstalls: 0
            property int fontRemovals: 0

            QtObject {
                id: firstDownloads
                signal mapInstalled(url file)
                signal mapRemoved(url file)
            }
            QtObject {
                id: secondDownloads
                signal mapInstalled(url file)
                signal mapRemoved(url file)
            }
            QtObject {
                id: mapView
                objectName: "mapView"
                function localRasterSource(role) { return fixture.sources[role] ?? "" }
                function setSource(role, path) { fixture.sources[role] = path }
                function setLocalRasterSource(role, file) {
                    fixture.events.push("raster:" + role + ":" + file)
                    fixture.sources[role] = file.toString()
                }
                function activateInstalledMap(file) {
                    fixture.events.push("activate:" + file)
                    fixture.activations.push(file.toString())
                }
                function deactivateInstalledMap(file) {
                    fixture.events.push("deactivate:" + file)
                    fixture.deactivations.push(file.toString())
                }
            }
            InstalledDownloadReactions {
                id: reactions
                downloads: null
                mapView: mapView
                onFontInstalled: {
                    fixture.events.push("font-installed")
                    fixture.fontInstalls++
                }
                onFontRemoved: {
                    fixture.events.push("font-removed")
                    fixture.fontRemovals++
                }
            }
            function useFirstDownloads() { reactions.downloads = firstDownloads }
            function useSecondDownloads() { reactions.downloads = secondDownloads }
            function clearDownloads() { reactions.downloads = null }
            function firstInstalled(path) { firstDownloads.mapInstalled(path) }
            function firstRemoved(path) { firstDownloads.mapRemoved(path) }
            function secondInstalled(path) { secondDownloads.mapInstalled(path) }
            function secondRemoved(path) { secondDownloads.mapRemoved(path) }
        }
    )", QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/")));
    std::unique_ptr<QObject> object(fixture.create());
    QVERIFY2(object, qPrintable(fixture.errorString()));

    const auto invoke = [object = object.get()](const char *method, const QString &path) {
        return QMetaObject::invokeMethod(object, method, Qt::DirectConnection,
                                         Q_ARG(QVariant, QVariant(path)));
    };
    const auto call = [object = object.get()](const char *method) {
        return QMetaObject::invokeMethod(object, method, Qt::DirectConnection);
    };
    const auto strings = [object = object.get()](const char *name) {
        QStringList result;
        QVariant value = object->property(name);
        if (value.metaType() == QMetaType::fromType<QJSValue>())
            value = value.value<QJSValue>().toVariant();
        for (const auto &entry : value.toList())
            result.push_back(entry.toString());
        return result;
    };
    QObject *mapView = object->findChild<QObject *>(QStringLiteral("mapView"));
    QVERIFY(mapView);
    const auto setSource = [mapView](int role, const QString &path) {
        return QMetaObject::invokeMethod(mapView, "setSource", Qt::DirectConnection,
                                         Q_ARG(QVariant, QVariant(role)),
                                         Q_ARG(QVariant, QVariant(path)));
    };

    QVERIFY(invoke("firstInstalled", QStringLiteral("file:///maps/ignored-before-bind.obf")));
    QVERIFY(strings("events").isEmpty());
    QVERIFY(call("useFirstDownloads"));
    const QString raster(QStringLiteral("file:///maps/tiles.SQLITEDB"));
    QVERIFY(setSource(MapView::BaseRaster, raster));
    QVERIFY(setSource(MapView::OverlayRaster, QStringLiteral("file:///maps/other.sqlitedb")));
    QVERIFY(setSource(MapView::UnderlayRaster, raster));

    QVERIFY(invoke("firstInstalled", raster));
    QStringList events = strings("events");
    QCOMPARE(events, (QStringList{
        QStringLiteral("raster:0:file:///maps/tiles.SQLITEDB"),
        QStringLiteral("raster:2:file:///maps/tiles.SQLITEDB")}));
    QVERIFY(invoke("firstRemoved", raster));
    events = strings("events");
    QCOMPARE(events.mid(2), (QStringList{
        QStringLiteral("raster:0:"),
        QStringLiteral("raster:2:")}));

    QVERIFY(invoke("firstInstalled", QStringLiteral("file:///maps/AREA.OBF")));
    QVERIFY(invoke("firstRemoved", QStringLiteral("file:///maps/AREA.OBF")));
    QVERIFY(invoke("firstInstalled", QStringLiteral("file:///maps/AREA.TRAVEL.OBF")));
    QVERIFY(invoke("firstRemoved", QStringLiteral("file:///maps/AREA.TRAVEL.OBF")));
    QCOMPARE(strings("activations"), QStringList{QStringLiteral("file:///maps/AREA.OBF")});
    QCOMPARE(strings("deactivations"), QStringList{QStringLiteral("file:///maps/AREA.OBF")});

    QVERIFY(invoke("firstInstalled", QStringLiteral("file:///fonts/Map.OTF")));
    QVERIFY(invoke("firstRemoved", QStringLiteral("file:///fonts/Map.OTF")));
    events = strings("events");
    QCOMPARE(events.at(6), QStringLiteral("font-installed"));
    QCOMPARE(events.at(7), QStringLiteral("font-removed"));
    QCOMPARE(object->property("fontInstalls").toInt(), 1);
    QCOMPARE(object->property("fontRemovals").toInt(), 1);

    // Replace a live service directly. Signals from the detached first service
    // must no longer reach the map reactions.
    QVERIFY(call("useSecondDownloads"));
    QVERIFY(invoke("firstInstalled", QStringLiteral("file:///maps/old-after-replace.obf")));
    QVERIFY(invoke("firstRemoved", QStringLiteral("file:///maps/old-after-replace.obf")));
    events = strings("events");
    QVERIFY(!events.contains(QStringLiteral("activate:file:///maps/old-after-replace.obf")));
    QVERIFY(!events.contains(QStringLiteral("deactivate:file:///maps/old-after-replace.obf")));
    QVERIFY(invoke("firstInstalled", QStringLiteral("file:///maps/old-after-replace.obf")));
    QVERIFY(invoke("secondInstalled", QStringLiteral("file:///maps/current.obf")));
    events = strings("events");
    QVERIFY(!events.contains(QStringLiteral("activate:file:///maps/old-after-replace.obf")));
    QCOMPARE(events.count(QStringLiteral("activate:file:///maps/current.obf")), 1);
    QVERIFY(invoke("firstRemoved", QStringLiteral("file:///maps/old-after-replace.obf")));
    events = strings("events");
    QVERIFY(!events.contains(QStringLiteral("deactivate:file:///maps/old-after-replace.obf")));
    QVERIFY(invoke("secondRemoved", QStringLiteral("file:///maps/current.obf")));
    events = strings("events");
    QCOMPARE(events.count(QStringLiteral("deactivate:file:///maps/current.obf")), 1);

    QVERIFY(call("clearDownloads"));
    QVERIFY(invoke("secondInstalled", QStringLiteral("file:///maps/old-after-disconnect.obf")));
    QVERIFY(invoke("secondRemoved", QStringLiteral("file:///maps/old-after-disconnect.obf")));
    events = strings("events");
    QVERIFY(!events.contains(QStringLiteral("activate:file:///maps/old-after-disconnect.obf")));
    QVERIFY(!events.contains(QStringLiteral("deactivate:file:///maps/old-after-disconnect.obf")));
}
