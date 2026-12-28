#include "MapActionTest.h"
#include "tracks/Tracks.h"

#include <QFile>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QJSValue>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

void MapActionTest::quickAddressRequestLifecycle()
{
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        Window {
            id: harness
            width: 600; height: 400; visible: true
            property int count: 0
            property var result: null
            property string resultName: ""
            property bool resultEditor: false
            property int lastRequest: 0
            QtObject {
                id: fakeSearch
                signal quickActionAddressReady(int requestId, string address)
                function lookupQuickActionAddress(location, requestId) {
                    harness.lastRequest = requestId
                }
            }
            QuickAddressDialog {
                id: dialog
                search: fakeSearch
                onCompleted: (pending, name, forceEditor) => {
                    harness.result = pending
                    harness.resultName = name
                    harness.resultEditor = forceEditor
                    harness.count++
                }
            }
            function requestA() { dialog.lookup("add.favorite", { category: "A" }, Qt.point(1, 2)) }
            function requestB() { dialog.lookup("add.waypoint", { category: "B" }, Qt.point(3, 4)) }
            function respond(id, address) { fakeSearch.quickActionAddressReady(id, address) }
        }
    )", QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/QuickAddressTest.qml")));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    auto *window = qobject_cast<QQuickWindow *>(object.get());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto request = [&](const char *method) {
        return QMetaObject::invokeMethod(object.get(), method);
    };
    auto respond = [&](int id, const QString &address) {
        return QMetaObject::invokeMethod(object.get(), "respond",
                                        Q_ARG(QVariant, id), Q_ARG(QVariant, address));
    };
    auto click = [&](const char *name) {
        auto *dialog = object->findChild<QObject *>(QStringLiteral("quickAddressDialog"));
        if (!dialog || !QTest::qWaitFor([&] { return dialog->property("opened").toBool(); }))
            return false;
        auto *button = object->findChild<QQuickItem *>(QString::fromLatin1(name));
        if (!button || !button->isVisible() || !button->isEnabled() || button->width() <= 0 || button->height() <= 0)
            return false;
        const QPoint point = button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point);
        return true;
    };

    QVERIFY(request("requestA"));
    const int first = object->property("lastRequest").toInt();
    QVERIFY(request("requestB"));
    const int second = object->property("lastRequest").toInt();
    QVERIFY(second > first);
    QVERIFY(respond(first, QStringLiteral("Late A")));
    QCOMPARE(object->property("count").toInt(), 0);
    QVERIFY(respond(second, QStringLiteral("B address")));
    QCOMPARE(object->property("count").toInt(), 1);
    QCOMPARE(object->property("resultName").toString(), QStringLiteral("B address"));
    QVERIFY(!object->property("resultEditor").toBool());
    const auto pending = object->property("result").value<QJSValue>().toVariant().toMap();
    QCOMPARE(pending.value(QStringLiteral("action")).toString(), QStringLiteral("add.waypoint"));
    QCOMPARE(pending.value(QStringLiteral("id")).toInt(), second);
    QCOMPARE(pending.value(QStringLiteral("options")).toMap().value(QStringLiteral("category")).toString(),
             QStringLiteral("B"));
    QCOMPARE(pending.value(QStringLiteral("location")).toPointF(), QPointF(3, 4));
    QVERIFY(respond(second, QStringLiteral("Duplicate")));
    QCOMPARE(object->property("count").toInt(), 1);

    QVERIFY(request("requestA"));
    QVERIFY(click("quickAddressSkip"));
    QTRY_COMPARE(object->property("count").toInt(), 2);
    QCOMPARE(object->property("resultName").toString(), QStringLiteral("Favorite"));
    QVERIFY(!object->property("resultEditor").toBool());
    QVERIFY(respond(object->property("lastRequest").toInt(), QStringLiteral("After skip")));
    QCOMPARE(object->property("count").toInt(), 2);

    QVERIFY(request("requestB"));
    QVERIFY(click("quickAddressSkip"));
    QTRY_COMPARE(object->property("count").toInt(), 3);
    QCOMPARE(object->property("resultName").toString(), QStringLiteral("Waypoint"));
    QVERIFY(!object->property("resultEditor").toBool());

    QVERIFY(request("requestB"));
    QVERIFY(click("quickAddressEnterName"));
    QTRY_COMPARE(object->property("count").toInt(), 4);
    QCOMPARE(object->property("resultName").toString(), QString());
    QVERIFY(object->property("resultEditor").toBool());
    QVERIFY(respond(object->property("lastRequest").toInt(), QStringLiteral("After enter")));
    QCOMPARE(object->property("count").toInt(), 4);

    QVERIFY(request("requestA"));
    QVERIFY(respond(object->property("lastRequest").toInt(), QString()));
    QCOMPARE(object->property("count").toInt(), 5);
    QCOMPARE(object->property("resultName").toString(), QString());
    QVERIFY(object->property("resultEditor").toBool());
}

void MapActionTest::quickPlaceCreationUsesCurrentCenter()
{
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQuick
        QtObject {
            id: harness
            property point center: Qt.point(1, 2)
            property point recorded: Qt.point(0, 0)
            property string recordedName: ""
            property var profiles: QtObject {
                function savedQuickActionOptions(action) {
                    harness.center = Qt.point(3, 4)
                    return {name: "Named", dialog: false}
                }
            }
            property var favorites: QtObject {
                property string error: "failure"
                function addFavorite(name, category, location, a, b, appearance) {
                    harness.recordedName = name
                    harness.recorded = location
                    return true
                }
            }
            property var actions: QuickPlaceActions {
                mapView: harness
                profiles: harness.profiles
                favorites: harness.favorites
                search: null
                favoriteDialog: null
                waypointDialog: null
            }
            function create() { actions.create("add.favorite") }
        }
    )", QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/QuickPlaceActionsTest.qml")));
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    QVERIFY(QMetaObject::invokeMethod(object.get(), "create"));
    QCOMPARE(object->property("recordedName").toString(), QStringLiteral("Named"));
    QCOMPARE(object->property("recorded").toPointF(), QPointF(3, 4));
}

static void writePresentTrack(const QTemporaryDir &directory)
{
    QFile file(directory.filePath(QStringLiteral("present.gpx")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write("<gpx version=\"1.1\" creator=\"test\" xmlns=\"http://www.topografix.com/GPX/1/1\"><trk><trkseg><trkpt lat=\"51\" lon=\"13\"/><trkpt lat=\"51.1\" lon=\"13.1\"/></trkseg></trk></gpx>") > 0);
    file.close();
}

static void loadAddressHarness(QQmlComponent &component)
{
    component.setData(R"(
        import QtQuick
        Window {
            id: harness
            width: 600; height: 400; visible: true
            property point center: Qt.point(1, 2)
            property point recorded: Qt.point(0, 0)
            property string recordedName: ""
            property string destination: ""
            property var options: ({dialog: false})
            QtObject {
                id: fakeSearch
                property int request: 0
                signal quickActionAddressReady(int requestId, string address)
                function lookupQuickActionAddress(location, requestId) { request = requestId }
            }
            QtObject {
                id: fakeProfiles
                function savedQuickActionOptions(action) { return harness.options }
            }
            QtObject {
                id: fakeFavorites
                function addFavorite(name, category, location, a, b, appearance) {
                    harness.recordedName = name
                    harness.recorded = location
                    harness.destination = "favorite"
                    return true
                }
            }
            TrackWaypointDialog {
                id: waypoint
                tracks: testTracks
            }
            QuickPlaceActions {
                id: actions
                mapView: harness
                profiles: fakeProfiles
                favorites: fakeFavorites
                search: fakeSearch
                favoriteDialog: null
                waypointDialog: waypoint
            }
            function requestFavorite() { actions.create("add.favorite") }
            function resolve() {
                center = Qt.point(9, 10)
                fakeSearch.quickActionAddressReady(fakeSearch.request, "Resolved")
            }
            function requestWaypoint() {
                options = {predefined: true, track: "missing.gpx", name: "Spring"}
                actions.create("gpx.add")
            }
        }
    )", QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/QuickPlaceResolvedTest.qml")));
}

void MapActionTest::quickPlaceResolvedAddressAndWaypointFallback()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    writePresentTrack(directory);
    if (QTest::currentTestFailed())
        return;
    Tracks tracks(directory.path());
    QCOMPARE(tracks.rowCount(), 1);
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("testTracks"), &tracks);
    QQmlComponent component(&engine);
    loadAddressHarness(component);
    std::unique_ptr<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));
    auto *window = qobject_cast<QQuickWindow *>(object.get());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    QVERIFY(QMetaObject::invokeMethod(object.get(), "requestFavorite"));
    auto *dialog = object->findChild<QObject *>(QStringLiteral("quickAddressDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(object.get(), "resolve"));
    QCOMPARE(object->property("destination").toString(), QStringLiteral("favorite"));
    QCOMPARE(object->property("recordedName").toString(), QStringLiteral("Resolved"));
    // QML retains a reference to the source point property in the pending request.
    QCOMPARE(object->property("recorded").toPointF(), QPointF(9, 10));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(object.get(), "requestWaypoint"));
    auto *waypoint = object->findChild<QObject *>(QStringLiteral("trackWaypointDialog"));
    QVERIFY(waypoint);
    QTRY_VERIFY(waypoint->property("opened").toBool());
    QVERIFY(waypoint->property("predefinedAutomatic").toBool());
    auto *name = object->findChild<QObject *>(QStringLiteral("trackWaypointName"));
    QVERIFY(name);
    QCOMPARE(name->property("text").toString(), QStringLiteral("Spring"));
    QCOMPARE(waypoint->property("location").toPointF(), QPointF(9, 10));
}

namespace {
struct QuickWaypointFixture {
    QTemporaryDir directory;
    QFile file{directory.filePath(QStringLiteral("present.gpx"))};
    std::unique_ptr<Tracks> tracks;
    QQmlEngine engine;
    QQmlComponent component{&engine};
    std::unique_ptr<QObject> object;

    void defineWaypointHarness()
    {
        engine.rootContext()->setContextProperty(QStringLiteral("testTracks"), tracks.get());
        component.setData(R"(
        import QtQuick
        Window {
            id: harness
            width: 600; height: 400; visible: true
            property point center: Qt.point(1, 2)
            property var options: ({})
            property int requestId: 0
            property string favoriteName: ""
            property point favoriteLocation
            property string notice: ""
            QtObject {
                id: fakeSearch
                signal quickActionAddressReady(int requestId, string address)
                function lookupQuickActionAddress(location, requestId) { harness.requestId = requestId }
            }
            QtObject {
                id: fakeProfiles
                function savedQuickActionOptions(action) { return harness.options }
            }
            QtObject {
                id: fakeFavorites
                function addFavorite(name, category, location, a, b, appearance) {
                    harness.favoriteName = name
                    harness.favoriteLocation = location
                    return true
                }
            }
            TrackWaypointDialog {
                id: waypoint
                tracks: testTracks
                onNotificationRequested: message => harness.notice = message
            }
            QuickPlaceActions {
                id: actions
                mapView: harness
                profiles: fakeProfiles
                favorites: fakeFavorites
                search: fakeSearch
                favoriteDialog: null
                waypointDialog: waypoint
            }
            function startFavorite() { options = {dialog: false}; actions.create("add.favorite") }
            function startWaypoint() { options = {predefined: true, track: "present.gpx", category: "Water"}; actions.create("gpx.add") }
            function namedWaypoint(color) {
                options = {predefined: true, track: "present.gpx", name: "Spring", address: "Named address", color: color}
                actions.create("gpx.add")
            }
            function respond(id, value) { fakeSearch.quickActionAddressReady(id, value) }
        }
    )", QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/QuickWaypointOwnerTest.qml")));
    }

    void open()
    {
        QVERIFY(directory.isValid());
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write("<gpx version=\"1.1\" creator=\"test\" xmlns=\"http://www.topografix.com/GPX/1/1\"><trk><trkseg><trkpt lat=\"51\" lon=\"13\"/><trkpt lat=\"51.1\" lon=\"13.1\"/></trkseg></trk></gpx>") > 0);
        file.close();
        tracks = std::make_unique<Tracks>(directory.path());
        QCOMPARE(tracks->rowCount(), 1);
        defineWaypointHarness();
        object.reset(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *window = qobject_cast<QQuickWindow *>(object.get());
        QVERIFY(window && QTest::qWaitForWindowExposed(window));
    }
};
}

void MapActionTest::quickWaypointLookupAndDirectSave()
{
    QuickWaypointFixture fixture;
    fixture.open();
    if (QTest::currentTestFailed())
        return;
    auto &object = fixture.object;
    auto &tracks = *fixture.tracks;
    QVERIFY(QMetaObject::invokeMethod(object.get(), "startFavorite"));
    const int first = object->property("requestId").toInt();
    QVERIFY(QMetaObject::invokeMethod(object.get(), "startWaypoint"));
    const int second = object->property("requestId").toInt();
    QVERIFY(second > first);
    QVERIFY(QMetaObject::invokeMethod(object.get(), "respond", Q_ARG(QVariant, first),
                                      Q_ARG(QVariant, QStringLiteral("stale"))));
    QVERIFY(object->property("favoriteName").toString().isEmpty());
    QCOMPARE(tracks.waypoints(0).size(), 0);
    QVERIFY(object->setProperty("center", QPointF(9, 10)));
    QVERIFY(QMetaObject::invokeMethod(object.get(), "respond", Q_ARG(QVariant, second),
                                      Q_ARG(QVariant, QStringLiteral("Resolved"))));
    QCOMPARE(tracks.waypoints(0).size(), 1);
    QCOMPARE(tracks.waypoints(0).first().name, QStringLiteral("Resolved"));
    QCOMPARE(tracks.waypoints(0).first().category, QStringLiteral("Water"));
    QCOMPARE(tracks.waypoints(0).first().location, QPointF(9, 10));
}

void MapActionTest::namedWaypointDoesNotCancelPendingFavoriteLookup()
{
    QuickWaypointFixture fixture;
    fixture.open();
    if (QTest::currentTestFailed())
        return;
    auto &object = fixture.object;
    auto &tracks = *fixture.tracks;
    auto &file = fixture.file;
    QVERIFY(QMetaObject::invokeMethod(object.get(), "startWaypoint"));
    QVERIFY(object->setProperty("center", QPointF(9, 10)));
    QVERIFY(QMetaObject::invokeMethod(object.get(), "respond",
                                      Q_ARG(QVariant, object->property("requestId")),
                                      Q_ARG(QVariant, QStringLiteral("Resolved"))));
    QCOMPARE(tracks.waypoints(0).size(), 1);
    QVERIFY(QMetaObject::invokeMethod(object.get(), "startFavorite"));
    const int pending = object->property("requestId").toInt();
    QVERIFY(QMetaObject::invokeMethod(object.get(), "namedWaypoint", Q_ARG(QVariant, QStringLiteral("#123456"))));
    QCOMPARE(tracks.waypoints(0).size(), 2);
    QCOMPARE(tracks.waypoints(0).last().name, QStringLiteral("Spring"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray saved = file.readAll();
    file.close();
    QVERIFY(saved.contains("Named address"));
    QCOMPARE(saved.count("Named address"), 1);
    QVERIFY(QMetaObject::invokeMethod(object.get(), "respond", Q_ARG(QVariant, pending),
                                      Q_ARG(QVariant, QStringLiteral("Favorite address"))));
    QCOMPARE(object->property("favoriteName").toString(), QStringLiteral("Favorite address"));
    QCOMPARE(object->property("favoriteLocation").toPointF(), QPointF(9, 10));
}

void MapActionTest::invalidQuickWaypointReportsFailure()
{
    QuickWaypointFixture fixture;
    fixture.open();
    if (QTest::currentTestFailed())
        return;
    auto &object = fixture.object;
    auto &tracks = *fixture.tracks;
    auto &file = fixture.file;
    QVERIFY(QMetaObject::invokeMethod(object.get(), "startWaypoint"));
    QVERIFY(object->setProperty("center", QPointF(9, 10)));
    QVERIFY(QMetaObject::invokeMethod(object.get(), "respond",
                                      Q_ARG(QVariant, object->property("requestId")),
                                      Q_ARG(QVariant, QStringLiteral("Resolved"))));
    QVERIFY(QMetaObject::invokeMethod(object.get(), "namedWaypoint",
                                      Q_ARG(QVariant, QStringLiteral("#123456"))));
    QCOMPARE(tracks.waypoints(0).size(), 2);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray before = file.readAll();
    file.close();
    QVERIFY(QMetaObject::invokeMethod(object.get(), "namedWaypoint", Q_ARG(QVariant, QStringLiteral("invalid-color"))));
    QCOMPARE(tracks.waypoints(0).size(), 2);
    QVERIFY(!object->property("notice").toString().isEmpty());
    QCOMPARE(object->property("notice").toString(), tracks.error());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), before);
    file.close();
    Tracks reopened(fixture.directory.path());
    QCOMPARE(reopened.rowCount(), 1);
    QCOMPARE(reopened.waypoints(0).size(), 2);
}
