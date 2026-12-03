#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "plugins/BundledPlugins.h"
#include "places/MapMarkers.h"
#include "location/MapLocation.h"
#include "map/MapView.h"
#include "tracks/TrackRecorder.h"
#include "tracks/Tracks.h"

#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QSettings>
#include <QDateTime>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void MapViewTest::selectsAisTargetWithTouch()
{
    QTemporaryDir directory;
    QSettings settings(directory.filePath(QStringLiteral("ais.ini")), QSettings::IniFormat);
    BundledPlugins plugins(settings);
    AisReceiver receiver(settings);
    receiver.setHost(QStringLiteral("127.0.0.1"));
    QByteArray sentence("!AIVDM,1,1,,A,15Muq?P0000G?t@E>4p@0?wT0<0u,0");
    unsigned char checksum = 0;
    for (qsizetype i = 1; i < sentence.size(); ++i)
        checksum ^= sentence.at(i);
    sentence += '*' + QByteArray::number(checksum, 16).rightJustified(2, '0');
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("aisReceiver"), QVariant::fromValue(&receiver)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    auto *action = window->findChild<QObject *>(QStringLiteral("aisReceiverAction"));
    QVERIFY(map && action);
    QVERIFY(!action->property("visible").toBool());
    QVERIFY(!receiver.enabled());
    const auto pluginId = QStringLiteral("osmand.aistracker");
    QVERIFY(plugins.setEnabled(pluginId, true));
    QTRY_VERIFY(action->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    const auto control = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("aisConnection"));
    };
    QTRY_VERIFY(control() && control()->isVisible() && control()->isEnabled());
    window->grabWindow();
    auto *touch = QTest::createTouchDevice();
    const auto switchCenter = sceneCenter(control());
    QTest::touchEvent(window, touch).press(0, switchCenter, window);
    QTest::touchEvent(window, touch).release(0, switchCenter, window);
    QTRY_VERIFY(receiver.enabled());
    receiver.ingest(sentence, QDateTime::currentMSecsSinceEpoch());
    QCOMPARE(receiver.mapTargets().size(), 1);
    const auto target = receiver.mapTargets().first();
    auto *layers = window->property("pageStack").value<QObject *>()->property("layers").value<QObject *>();
    QVERIFY(layers);
    QVERIFY(QMetaObject::invokeMethod(layers, "clear"));
    QTRY_VERIFY(!control() || !control()->isVisible());
    map->restoreMaps({testMap()}, target.location, 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    window->grabWindow();
    QSignalSpy selected(map, &MapView::aisTargetSelected);
    const auto center = sceneCenter(map);
    QTest::touchEvent(window, touch).press(0, center, window);
    QTest::touchEvent(window, touch).release(0, center, window);
    QTRY_COMPARE(selected.size(), 1);
    QCOMPARE(selected.first().at(1).toMap().value(QStringLiteral("mmsi")), target.details.value(QStringLiteral("mmsi")));
    QVERIFY(plugins.setEnabled(pluginId, false));
    QTRY_VERIFY(!receiver.enabled());
    QVERIFY(!action->property("visible").toBool());
    QVERIFY(receiver.mapTargets().isEmpty());
}

namespace {
const auto trackName = QStringLiteral("River.gpx");
const QByteArray source = R"(<g:gpx version="1.1" xmlns:g="http://www.topografix.com/GPX/1/1" xmlns:extra="urn:tests">
    <g:metadata><g:name>River</g:name></g:metadata>
    <g:wpt lat="56.926" lon="24.159">
        <g:name>Bridge</g:name><g:cmt>Old comment</g:cmt><g:type>Walk</g:type>
        <g:extensions><extra:sample extra:kind="example"><![CDATA[A < B]]></extra:sample>
          <color extra:source="original">#ff336699</color></g:extensions>
    </g:wpt>
    <g:trk><g:trkseg><g:trkpt lat="56.926" lon="24.159"/><g:trkpt lat="56.927" lon="24.16"/>
        <g:extensions><extra:data>keep</extra:data></g:extensions>
    </g:trkseg></g:trk>
</g:gpx>)";

bool writeFixture(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size() && file.flush();
}

QByteArray readTrack(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QVariantList trackWaypoints(const Tracks &tracks)
{
    return tracks.overview(tracks.rowForFile(trackName)).value(QStringLiteral("waypoints")).toList();
}
}

void MapViewTest::editsSavedTrackWaypoints()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(trackName);
    QVERIFY(writeFixture(path, source));
    Tracks tracks(directory.path());
    QCOMPARE(tracks.count(), 1);
    QCOMPARE(trackWaypoints(tracks).size(), 1);
    const auto bridge = trackWaypoints(tracks).first().toMap();
    QCOMPARE(bridge.value(QStringLiteral("name")).toString(), QStringLiteral("Bridge"));

    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")), nullptr, &tracks);
    QVERIFY(markers.setWaypointCategories(trackName, {QStringLiteral("Walk")}));
    QCOMPARE(markers.activeMarkers().size(), 1);
    QSignalSpy waypointsChanged(&tracks, &Tracks::waypointsChanged);
    QVERIFY2(tracks.updateWaypoint(trackName, bridge, QStringLiteral("Crossing & bridge"),
                                  QStringLiteral("Walk"), QStringLiteral("At <river>")),
             qPrintable(tracks.error()));
    QCOMPARE(waypointsChanged.size(), 1);
    QCOMPARE(markers.activeMarkers().first().name, QStringLiteral("Crossing & bridge"));
    const auto edited = readTrack(path);
    QVERIFY(edited.contains("<g:name>Crossing &amp; bridge</g:name>"));
    QVERIFY(edited.contains("<g:desc>At &lt;river&gt;</g:desc>"));
    QVERIFY(edited.contains("<g:cmt>Old comment</g:cmt>"));
    QVERIFY(edited.contains("extra:kind=\"example\""));
    QVERIFY(edited.contains("<![CDATA[A < B]]>"));
    QVERIFY(edited.contains("extra:source=\"original\""));
    QVERIFY(edited.contains("#ff336699"));
    QVERIFY(edited.contains("<extra:data>keep</extra:data>"));

    QVERIFY(!tracks.removeWaypoint(trackName, bridge));
    QCOMPARE(readTrack(path), edited);
    QCOMPARE(waypointsChanged.size(), 1);
    QVERIFY(!tracks.addWaypoint(trackName, QPointF(0, 360), {}, {}, {}));
    QCOMPARE(readTrack(path), edited);

    // A malformed external edit must not be replaced by a partial GPX rewrite.
    const auto currentWaypoint = trackWaypoints(tracks).first().toMap();
    const QByteArray malformed = "<gpx><wpt lat=\"56.926\" lon=\"24.159\"><name>broken";
    QVERIFY(writeFixture(path, malformed));
    QVERIFY(!tracks.removeWaypoint(trackName, currentWaypoint));
    QCOMPARE(readTrack(path), malformed);
    QVERIFY(writeFixture(path, edited));

    const QPointF spring(24.160021, 56.927008);
    const QVariantMap style{{QStringLiteral("color"), QStringLiteral("#ff336699")},
                            {QStringLiteral("icon"), QStringLiteral("special_star")},
                            {QStringLiteral("background"), QStringLiteral("square")}};
    QVERIFY(tracks.addWaypoint(trackName, spring, QStringLiteral("Spring"), QStringLiteral("Walk"), {}, style));
    QCOMPARE(trackWaypoints(tracks).size(), 2);
    QCOMPARE(markers.activeMarkers().size(), 2);
    const auto content = readTrack(path);
    QVERIFY(content.indexOf(">Spring<") < content.indexOf("<g:trk>"));
    QVERIFY(tracks.setShown(0, false));
    QVERIFY(tracks.setAppearance(0, QStringLiteral("#80665544"), QStringLiteral("12")));
    const auto crossing = trackWaypoints(tracks).first().toMap();
    QVERIFY(tracks.removeWaypoint(trackName, crossing));
    QCOMPARE(waypointsChanged.size(), 3);
    QCOMPARE(trackWaypoints(tracks).size(), 1);

    Tracks reopened(directory.path());
    QCOMPARE(reopened.count(), 1);
    QVERIFY(!reopened.isShown(0));
    QCOMPARE(trackWaypoints(reopened).size(), 1);
    QCOMPARE(trackWaypoints(reopened).first().toMap().value(QStringLiteral("location")).toPointF(), spring);
    const auto styled = trackWaypoints(reopened).first().toMap();
    QCOMPARE(styled.value(QStringLiteral("color")).toString(), QStringLiteral("#ff336699"));
    QCOMPARE(styled.value(QStringLiteral("icon")).toString(), QStringLiteral("special_star"));
    QCOMPARE(styled.value(QStringLiteral("background")).toString(), QStringLiteral("square"));
    QVERIFY(reopened.updateWaypoint(trackName, styled, QStringLiteral("Spring 2"), QStringLiteral("Walk"), {}));
    QVERIFY(!reopened.updateWaypoint(trackName, styled, QStringLiteral("stale"), {}, {}));
    QVERIFY(readTrack(path).contains("<extra:data>keep</extra:data>"));

    QVERIFY(reopened.setShown(0, true));
    QCOMPARE(reopened.visibleWaypointPins().size(), 1);
    QVERIFY2(reopened.setWaypointGroupVisible(trackName, QStringLiteral("Walk"), false), qPrintable(reopened.error()));
    QVERIFY(reopened.visibleWaypointPins().isEmpty());
    Tracks hidden(directory.path());
    QVERIFY(hidden.setShown(0, true));
    QVERIFY(hidden.visibleWaypointPins().isEmpty());
    QVERIFY(hidden.setWaypointGroupVisible(trackName, QStringLiteral("Walk"), true));
    QCOMPARE(hidden.visibleWaypointPins().size(), 1);
    QVERIFY(hidden.setWaypointGroupVisible(trackName, QStringLiteral("Walk"), false));
    QVERIFY2(hidden.updateWaypointGroup(trackName, QStringLiteral("Walk"),
        {{QStringLiteral("category"), QStringLiteral("Hike")},
         {QStringLiteral("color"), QStringLiteral("#123456")},
         {QStringLiteral("icon"), QStringLiteral("special_star")}}), qPrintable(hidden.error()));
    QCOMPARE(trackWaypoints(hidden).first().toMap().value(QStringLiteral("category")).toString(), QStringLiteral("Hike"));
    QVERIFY(readTrack(path).contains("color=\"#123456\""));
    QVERIFY(readTrack(path).contains("icon=\"special_star\""));
    QVERIFY(readTrack(path).contains("hidden=\"true\""));
    QVERIFY(hidden.visibleWaypointPins().isEmpty());
    Tracks renamed(directory.path());
    QVERIFY(renamed.setShown(0, true));
    QVERIFY(renamed.visibleWaypointPins().isEmpty());
    QVERIFY(renamed.setWaypointGroupVisible(trackName, QStringLiteral("Hike"), true));
    QCOMPARE(renamed.visibleWaypointPins().size(), 1);
    QVERIFY(readTrack(path).contains("<extra:data>keep</extra:data>"));
    const auto unchanged = readTrack(path);
    QVERIFY(!hidden.updateWaypointGroup(trackName, QStringLiteral("Hike"),
                                       {{QStringLiteral("color"), QStringLiteral("invalid-color")}}));
    QCOMPARE(readTrack(path), unchanged);
}

void MapViewTest::addsTrackWaypointWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFixture(directory.filePath(trackName), source));
    Tracks tracks(directory.path());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) {
        auto *control = item(name);
        QVERIFY(control && control->isVisible());
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    map->restoreMaps({testMap()}, QPointF(24.1601, 56.9272), 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    window->grabWindow();
    const QPoint center(window->width() / 2, window->height() / 2);
    QTest::touchEvent(window, touch).press(0, center, window);
    QTRY_VERIFY(item("saveWaypointAtPlace") && item("saveWaypointAtPlace")->isVisible());
    QTest::touchEvent(window, touch).release(0, center, window);
    const auto location = item("placePanel")->property("location").toPointF();
    window->grabWindow();
    tap("saveWaypointAtPlace");
    QTRY_VERIFY(item("trackWaypointName") && item("trackWaypointName")->isVisible());
    tap("trackWaypointName");
    QTRY_VERIFY(item("trackWaypointName")->hasActiveFocus());
    for (const char key : QByteArray("field report"))
        QTest::keyClick(window, key);
    QTRY_COMPARE(item("trackWaypointName")->property("text").toString(), QStringLiteral("field report"));
    saveScreenshot(window, QStringLiteral("phone-add-track-waypoint.png"));
    tap("saveTrackWaypoint");
    QTRY_COMPARE(trackWaypoints(tracks).size(), 2);
    const auto appended = trackWaypoints(tracks).last().toMap();
    QCOMPARE(appended.value(QStringLiteral("name")).toString(), QStringLiteral("field report"));
    const auto stored = appended.value(QStringLiteral("location")).toPointF();
    QVERIFY(QLineF(location, stored).length() < 1e-7);
}

void MapViewTest::selectsTrackWaypointPinsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFixture(directory.filePath(trackName), source));
    const auto hiddenTrack = QStringLiteral("Hidden.gpx");
    const auto hiddenSource = QByteArray(source).replace("</g:gpx>",
        "<g:extensions><points_groups><group name=\"Walk\" hidden=\"true\"/></points_groups></g:extensions></g:gpx>");
    QVERIFY(writeFixture(directory.filePath(hiddenTrack), hiddenSource));
    Tracks tracks(directory.path());
    const QPointF bridge(24.159, 56.926);
    QVERIFY(tracks.setShown(tracks.rowForFile(trackName), true));
    QVERIFY(tracks.setShown(tracks.rowForFile(hiddenTrack), true));
    QCOMPARE(tracks.visibleWaypointPins().size(), 1);
    QCOMPARE(tracks.visibleWaypointPins().first().location, bridge);

    MapLocation location(new TestPositionSource);
    TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("recording.sqlite")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                                 {QStringLiteral("recorder"), QVariant::fromValue(&recorder)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &position) {
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    map->restoreMaps({testMap()}, bridge, 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    window->grabWindow();
    const QPoint center = sceneCenter(map);
    QSignalSpy selected(map, &MapView::trackWaypointSelected);
    tap(center);
    QTRY_COMPARE(selected.size(), 1);
    QCOMPARE(selected.first().at(0).toString(), trackName);
    QCOMPARE(selected.first().at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Bridge"));

    auto *edit = sceneItem(window->contentItem(), QStringLiteral("saveWaypointAtPlace"));
    QTRY_VERIFY(edit && edit->isVisible());
    QCOMPARE(edit->property("text").toString(), QStringLiteral("Edit waypoint"));
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(panel && QMetaObject::invokeMethod(panel, "dismiss"));

    QVERIFY(tracks.setShown(tracks.rowForFile(trackName), false));
    QVERIFY(tracks.visibleWaypointPins().isEmpty());
    recorder.start();
    QVERIFY(recorder.addWaypoint(bridge, QStringLiteral("Draft bridge"), {}, {}));
    window->grabWindow();
    tap(center);
    QTRY_COMPARE(selected.size(), 2);
    QVERIFY(selected.last().at(0).toString().isEmpty());
    QCOMPARE(selected.last().at(1).toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Draft bridge"));
    QTRY_VERIFY(edit->isVisible());
    window->grabWindow();
    tap(sceneCenter(edit));
    auto *name = sceneItem(window->contentItem(), QStringLiteral("trackWaypointName"));
    QTRY_VERIFY(name && name->isVisible());
    QCOMPARE(name->property("text").toString(), QStringLiteral("Draft bridge"));
    saveScreenshot(window, QStringLiteral("phone-edit-waypoint-pin.png"));
}
