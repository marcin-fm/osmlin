#include <OsmAndCore/QtExtensions.h>

#include "mapview/map/MapScenariosTest.h"

#include <QQmlComponent>
#include <QQmlEngine>
#include <QtTest>

void MapScenariosTest::mapControlQuickActionWorkflow()
{
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        QtObject {
            id: harness
            property string events: ""
            property var map: QtObject {
                property int width: 400
                property int height: 600
                property var location: QtObject {
                    function recenter() { harness.events += "location;" }
                }
                function beginGesture(p) { harness.events += "begin:" + p.x + "," + p.y + ";" }
                function moveGesture(p) { harness.events += "move:" + p.x + "," + p.y + ";" }
                function endGesture() { harness.events += "end;" }
                function toggleDayNight() { harness.events += "daynight;" }
                function toggleTilt() { harness.events += "tilt;" }
                function zoomAt(p, delta) { harness.events += "zoom:" + p.x + "," + p.y + "," + delta + ";" }
            }
            property var actions: MapControlQuickActions { mapView: harness.map }
            function run() {
                if (actions.dispatch("search", "search") || actions.keyboardPan("zoomIn"))
                    events += "unexpected;"
                for (const id of ["map.scroll.up", "map.scroll.down", "map.scroll.left", "map.scroll.right"])
                    if (!actions.dispatch(id, id)) events += "unhandled;"
                for (const id of ["scrollUp", "scrollDown", "scrollLeft", "scrollRight"])
                    if (!actions.keyboardPan(id)) events += "unhandled;"
                for (const id of ["daynight.switch", "tilt", "zoomIn", "zoomOut", "myLocation"])
                    if (!actions.dispatch(id, id)) events += "unhandled;"
                map.location = null
                if (!actions.dispatch("myLocation", "myLocation")) events += "unhandled;"
                if (actions.dispatch("map.zoom.in", "map.zoom.in")) events += "alias;"
            }
        }
    )", QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/MapControlQuickActionsTest.qml")));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QVERIFY(QMetaObject::invokeMethod(object.get(), "run"));
    QCOMPARE(object->property("events").toString(), QStringLiteral(
        "begin:200,200;move:200,400;end;begin:200,400;move:200,200;end;"
        "begin:100,300;move:300,300;end;begin:300,300;move:100,300;end;"
        "begin:200,300;move:200,450;end;begin:200,300;move:200,150;end;"
        "begin:200,300;move:300,300;end;begin:200,300;move:100,300;end;"
        "daynight;tilt;zoom:200,300,1;zoom:200,300,-1;location;"));
}
