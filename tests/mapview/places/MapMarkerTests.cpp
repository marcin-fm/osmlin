#include <OsmAndCore/QtExtensions.h>
#include "MapMarkerTest.h"

#include "settings/ApplicationProfiles.h"
#include "map/MapSession.h"
#include "location/MapLocation.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "routing/RouteProvider.h"
#include "fixtures/MapDownloadFixtures.h"

#include <OsmAndCore/GpxDocument.h>

#include <QAccessible>
#include <QByteArray>
#include <QDir>
#include <QDateTime>
#include <QLocale>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>

using namespace MapViewTestSupport;

void MapMarkerTest::markerSideWidgetBackend()
{
    const QTemporaryDir directory;
    QSettings settings(directory.filePath("profiles.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MapMarkers markers(directory.filePath("markers.json"));
    QVERIFY(markers.sideMarkers().isEmpty());
    QVERIFY(markers.sideMarkerDistance(0, {24, 56}, 0).isEmpty());
    QVERIFY(markers.add("First", {24, 56}));
    QVERIFY(markers.add("Second", {25, 56}));
    QCOMPARE(markers.sideMarkers().size(), 2);
    QCOMPARE(markers.sideMarkers().first().toMap().value("name").toString(), QStringLiteral("Second"));
    QVERIFY(!markers.sideMarkerDistance(0, {24, 56}, 0).isEmpty());
    const auto now = QDateTime::currentMSecsSinceEpoch();
    QVERIFY(markers.sideMarkerEta(0, {24, 56}, 0, now).isEmpty());
    QVERIFY(markers.sideMarkerEta(0, {24, 56}, qQNaN(), now).isEmpty());
    QVERIFY(markers.sideMarkerEta(2, {24, 56}, 10, now).isEmpty());
    const int distance = int(QGeoCoordinate(56, 24).distanceTo(QGeoCoordinate(56, 25)));
    QCOMPARE(markers.sideMarkerEta(0, {24, 56}, 10, now),
             QLocale().toString(QDateTime::fromMSecsSinceEpoch(now + (distance / 10) * 1000).time(), QLocale::ShortFormat));
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QVERIFY(std::isnan(location.averageSpeed(now)));
    source->report({24, 56}, 1, 20, -1, 0);
    source->report({24, 56}, 2, 20, -1, 10);
    QCOMPARE(location.averageSpeed(QDateTime::currentMSecsSinceEpoch()), 5.0);
    QVERIFY(std::isnan(location.averageSpeed(QDateTime::currentMSecsSinceEpoch() + 31 * 60 * 1000)));
    QVERIFY(markers.sideMarkerDistance(2, {24, 56}, 0).isEmpty());
    QVERIFY(markers.setPassed(0, true));
    QCOMPARE(markers.sideMarkers().size(), 1);
    QVERIFY(profiles.setMarkerWidgetOption("side_marker_1", "click", "location"));
    QVERIFY(!profiles.setMarkerWidgetOption("side_marker_1", "click", "invalid"));
    QVERIFY(!profiles.setMarkerWidgetOption("battery", "click", "location"));
    const auto option = [&profiles] {
        for (const auto &item : profiles.widgets()) {
            const auto widget = item.toMap();
            if (widget.value("id") == "side_marker_1")
                return widget.value("markerClick").toString();
        }
        return QString();
    };
    QCOMPARE(option(), QStringLiteral("location"));
    QVERIFY(profiles.setAvailable("car", true));
    profiles.setActive("car");
    QCOMPARE(option(), QStringLiteral("switch"));
    profiles.setActive("default");
    QCOMPARE(option(), QStringLiteral("location"));
}
void MapMarkerTest::markerSideWidgetTouch()
{
    const QTemporaryDir directory;
    QSettings settings(directory.filePath("profiles.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MapMarkers markers(directory.filePath("markers.json"));
    QVERIFY(markers.add("Target", {24.16, 56.93}));
    QVERIFY(profiles.setWidgetVisible("side_marker_1", true));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("markers"), QVariant::fromValue(&markers)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    const auto item = [window] { return sceneItem(window->contentItem(), QStringLiteral("mapWidget-side_marker_1")); };
    QTRY_VERIFY(item() && item()->isVisible());
    QVERIFY(item()->property("text").toString().contains("Target"));
    auto *touch = QTest::createTouchDevice();
    const auto position = sceneCenter(item());
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(item()->property("text").toString().contains("ETA"));
    QVERIFY(item()->property("text").toString().contains("—"));
    QVERIFY(profiles.setMarkerWidgetOption("side_marker_1", "click", "location"));
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(QLineF(map->center(), QPointF(24.16, 56.93)).length() < 0.00001);
    saveScreenshot(window, QStringLiteral("phone-marker-widget.png"));
}
void MapMarkerTest::storesMapMarkers()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("markers.json"));
    MapMarkers markers(path);
    QAbstractItemModelTester tester(&markers, QAbstractItemModelTester::FailureReportingMode::QtTest);
    const int createdRole = markers.roleNames().key("markerCreatedAt", -1);
    QVERIFY(createdRole >= Qt::UserRole);
    QVERIFY(!markers.add(QStringLiteral("Invalid"), {181, 30}));
    QCOMPARE(markers.rowCount(), 0);
    QVERIFY(markers.add(QStringLiteral("First"), {24, 56}));
    const auto createdAt = markers.data(markers.index(0), createdRole).toLongLong();
    QVERIFY(createdAt > 0);
    QVERIFY(markers.add(QStringLiteral("Second"), {25, 57}));
    QCOMPARE(markers.activeMarkers().constFirst().name, QStringLiteral("Second"));
    QCOMPARE(markers.activeMarkers().constFirst().color, 1);
    QVERIFY(markers.moveToTop(1));
    QCOMPARE(markers.activeMarkers().constFirst().name, QStringLiteral("First"));
    QVERIFY(markers.setPassed(0, true));
    QCOMPARE(markers.activeMarkers().size(), 1);
    QVERIFY(markers.canUndoMoveToHistory());
    QVERIFY(markers.undoMoveToHistory());
    QCOMPARE(markers.activeMarkers().size(), 2);
    QCOMPARE(markers.activeMarkers().at(0).name, QStringLiteral("First"));
    QVERIFY(markers.setPassed(1, true));
    QVERIFY(markers.undoMoveToHistory());
    QCOMPARE(markers.activeMarkers().at(1).name, QStringLiteral("Second"));
    QVERIFY(!markers.undoMoveToHistory());
    QVERIFY(markers.setPassed(0, true));

    MapMarkers restored(path);
    QCOMPARE(restored.activeMarkers(), markers.activeMarkers());
    QCOMPARE(restored.rowCount(), 2);
    QCOMPARE(restored.data(restored.index(1), createdRole).toLongLong(), createdAt);
    const auto activeBefore = restored.activeMarkers();
    QVERIFY(restored.moveActiveToHistory());
    QVERIFY(restored.canUndoMoveToHistory());
    QVERIFY(restored.activeMarkers().isEmpty());
    MapMarkers savedHistory(path);
    QVERIFY(savedHistory.activeMarkers().isEmpty());
    QCOMPARE(savedHistory.rowCount(), 2);
    QVERIFY(restored.undoMoveToHistory());
    QVERIFY(!restored.canUndoMoveToHistory());
    QCOMPARE(restored.activeMarkers(), activeBefore);
    QCOMPARE(restored.rowCount(), 2);
    QVERIFY(restored.clearStandaloneHistory());
    QCOMPARE(restored.rowCount(), 1);
    QVERIFY(!restored.clearStandaloneHistory());
    MapMarkers cleared(path);
    QCOMPARE(cleared.rowCount(), 1);
    QCOMPARE(cleared.activeMarkers().constFirst().name, QStringLiteral("Second"));
    QVERIFY(restored.setPassed(0, true));
    QCOMPARE(restored.rowCount(), 1);
    QVERIFY(restored.setPassed(0, false));
    QCOMPARE(restored.activeMarkers().constFirst().name, QStringLiteral("Second"));
    QVERIFY(restored.remove(0));
    QCOMPARE(restored.rowCount(), 0);

    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    const QByteArray legacy = R"([{"name":"Legacy","longitude":24,"latitude":56,"color":0}])";
    QCOMPARE(file.write(legacy), legacy.size());
    file.close();
    MapMarkers legacyMarkers(path);
    QCOMPARE(legacyMarkers.rowCount(), 1);
    QCOMPARE(legacyMarkers.data(legacyMarkers.index(0), createdRole).toLongLong(), qint64(0));
    QVERIFY(legacyMarkers.setPassed(0, true));
    MapMarkers legacyReopened(path);
    QCOMPARE(legacyReopened.data(legacyReopened.index(0), createdRole).toLongLong(), qint64(0));

    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write("{invalid"), 8);
    file.close();
    MapMarkers corrupt(path);
    QVERIFY(!corrupt.error().isEmpty());
    QVERIFY(!corrupt.add(QStringLiteral("New"), {24, 56}));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("{invalid"));
}
void MapMarkerTest::sortsActiveMapMarkers()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("markers.json"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray json = R"([
        {"name":"Zulu","longitude":24,"latitude":56,"color":0,"createdAt":1500},
        {"name":"alpha","longitude":26,"latitude":56,"color":1,"createdAt":2500},
        {"name":"Legacy","longitude":25,"latitude":56,"color":2},
        {"name":"Old visit","longitude":25,"latitude":56,"color":3,"passed":true,"visitedAt":4000},
        {"name":"Recent visit","longitude":25,"latitude":56,"color":4,"passed":true,"visitedAt":5000}
    ])";
    QCOMPARE(file.write(json), json.size());
    file.close();

    MapMarkers markers(path);
    QAbstractItemModelTester tester(&markers, QAbstractItemModelTester::FailureReportingMode::QtTest);
    const auto names = [&] {
        QStringList result;
        const auto role = markers.roleNames().key("markerName");
        for (int i = 0; i < markers.rowCount(); ++i)
            result.append(markers.data(markers.index(i), role).toString());
        return result;
    };
    const QStringList history{QStringLiteral("Recent visit"), QStringLiteral("Old visit")};
    const QPointF origin(24, 56);
    QVERIFY(markers.sortActive(MapMarkers::ByName, origin));
    QCOMPARE(names(), (QStringList{"alpha", "Legacy", "Zulu"} + history));
    QVERIFY(markers.sortActive(MapMarkers::NearestFirst, origin));
    QCOMPARE(names(), (QStringList{"Zulu", "Legacy", "alpha"} + history));
    QVERIFY(markers.sortActive(MapMarkers::FarthestFirst, origin));
    QCOMPARE(names(), (QStringList{"alpha", "Legacy", "Zulu"} + history));
    QVERIFY(markers.sortActive(MapMarkers::NewestFirst, origin));
    QCOMPARE(names(), (QStringList{"alpha", "Zulu", "Legacy"} + history));
    QVERIFY(markers.sortActive(MapMarkers::OldestFirst, origin));
    QCOMPARE(names(), (QStringList{"Legacy", "Zulu", "alpha"} + history));

    MapMarkers restored(path);
    QCOMPARE(restored.activeMarkers(), markers.activeMarkers());
    QVERIFY(file.remove());
    QVERIFY(QDir().mkdir(path));
    QVERIFY(!markers.sortActive(MapMarkers::ByName, origin));
    QVERIFY(!markers.error().isEmpty());
    QCOMPARE(names(), (QStringList{"Legacy", "Zulu", "alpha"} + history));
}
void MapMarkerTest::sortsMapMarkersWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")));
    QVERIFY(markers.add(QStringLiteral("alpha"), {25, 57}));
    QVERIFY(markers.add(QStringLiteral("Zulu"), {24, 56}));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("markers"), QVariant::fromValue(&markers)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("markersAction")), "trigger"));
    waitForLayers(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("sortMarkersAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    const auto option = [&] {
        return sceneItem(window->contentItem(), QStringLiteral("markerSortOption0"));
    };
    QTRY_VERIFY(option() && option()->isVisible());
    const auto dialog = window->findChild<QObject *>(QStringLiteral("sortMarkersDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-map-marker-sort.png"));
    const auto point = sceneCenter(option());
    auto *touch = QTest::createTouchDevice();
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_COMPARE(markers.activeMarkers().first().name, QStringLiteral("alpha"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
}
void MapMarkerTest::savesActiveMarkersAsGpx()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto trackPath = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(trackPath);
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")), nullptr, &tracks);
    QCOMPARE(markers.saveAsTrack(QStringLiteral("Empty")), -1);
    QVERIFY(markers.add(QStringLiteral("History"), {24.2, 56.9}));
    QVERIFY(markers.setPassed(0, true));
    QVERIFY(markers.add(QStringLiteral("Zulu"), {24.19, 56.91}));
    QVERIFY(markers.add(QStringLiteral("alpha"), {24.18, 56.92}));
    QVERIFY(markers.sortActive(MapMarkers::ByName, {}));
    const auto active = markers.activeMarkers();
    QCOMPARE(markers.saveAsTrack(QStringLiteral("../Escape")), -1);
    QCOMPARE(tracks.rowCount(), 0);
    QCOMPARE(markers.saveAsTrack(QStringLiteral("Weekend.gpx")), 0);
    QCOMPARE(markers.saveAsTrack(QStringLiteral("Weekend")), 1);
    QCOMPARE(tracks.fileName(0), QStringLiteral("Weekend.gpx"));
    QCOMPARE(tracks.fileName(1), QStringLiteral("Weekend (2).gpx"));
    const auto document = tracks.document(0);
    QVERIFY(document);
    QCOMPARE(document->points.size(), 2);
    QVERIFY(document->tracks.isEmpty());
    for (qsizetype i = 0; i < active.size(); ++i) {
        const auto &point = document->points.at(i);
        const auto &marker = active.at(i);
        QCOMPARE(point->name, marker.name);
        QCOMPARE(QPointF(point->position.longitude, point->position.latitude), marker.location);
        QCOMPARE(point->getValues().value(QStringLiteral("color")).toString(), MapMarkers::color(marker.color).name());
        QCOMPARE(point->timestamp.toSecsSinceEpoch(), marker.createdAt / 1000);
    }

    QFile blocked(directory.filePath(QStringLiteral("blocked")));
    QVERIFY(blocked.open(QIODevice::WriteOnly));
    blocked.close();
    Tracks unavailable(blocked.fileName());
    MapMarkers notWritable(directory.filePath(QStringLiteral("unwritable.json")), nullptr, &unavailable);
    QVERIFY(notWritable.add(QStringLiteral("Test"), {24, 56}));
    QCOMPARE(notWritable.saveAsTrack(QStringLiteral("Names")), -1);
    QCOMPARE(unavailable.rowCount(), 0);
    QVERIFY(!unavailable.error().isEmpty());
    QCOMPARE(notWritable.activeMarkers().size(), 1);
}
void MapMarkerTest::savesMarkerTrackWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")), nullptr, &tracks);
    QVERIFY(markers.add(QStringLiteral("Bridge"), {24.1, 56.9}));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("markers"), QVariant::fromValue(&markers)},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("markersAction")), "trigger"));
    waitForLayers(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("saveMarkersAsTrackAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("saveMarkersAsTrackDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *name = sceneItem(window->contentItem(), QStringLiteral("markerTrackName"));
    auto *save = sceneItem(window->contentItem(), QStringLiteral("saveMarkerTrack"));
    QVERIFY(name && save);
    const auto point = sceneCenter(save);
    auto *touch = QTest::createTouchDevice();
    QVERIFY(name->setProperty("text", QStringLiteral("../Escape")));
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    auto *error = sceneItem(window->contentItem(), QStringLiteral("markerTrackExportError"));
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), tracks.error());
    QCOMPARE(tracks.rowCount(), 0);
    QVERIFY(name->setProperty("text", QStringLiteral("Day hike")));
    saveScreenshot(window, QStringLiteral("phone-save-markers-as-track.png"));
    const auto correctedPoint = sceneCenter(save);
    QTest::touchEvent(window, touch).press(0, correctedPoint, window);
    QTest::touchEvent(window, touch).release(0, correctedPoint, window);
    QTRY_COMPARE(tracks.rowCount(), 1);
    QCOMPARE(tracks.name(0), QStringLiteral("Day hike"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage")));
    waitForLayers(window);
    saveScreenshot(window, QStringLiteral("phone-saved-marker-track.png"));
}
void MapMarkerTest::plansMarkerRouteWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")));
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF start(24.159547, 56.92607);
    const QPointF end(24.169659, 56.923128);
    const auto direct = RouteProvider::calculate({fixture}, start, end, QStringLiteral("car"));
    QVERIFY2(direct.error.isEmpty(), qPrintable(direct.error));
    const auto middle = direct.points.at(direct.points.size() / 2);
    QVERIFY(markers.add(QStringLiteral("Destination"), end));
    QVERIFY(markers.add(QStringLiteral("Intermediate"), middle));
    QVERIFY(markers.add(QStringLiteral("Start"), start));
    QVERIFY(markers.add(QStringLiteral("Passed marker"), {24.15, 56.96}));
    QVERIFY(markers.setPassed(0, true));

    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("markers"), QVariant::fromValue(&markers)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    QVERIFY(!map->routeThroughMarkers({0, 1}, false, false).isEmpty());
    map->restoreMaps({fixture}, start, 17);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    QVERIFY(!map->routeThroughMarkers({0, 3}, false, false).isEmpty());
    QVERIFY(!map->routeThroughMarkers({0}, false, true).isEmpty());
    QVERIFY(!map->routeThroughMarkers({1}, true, false).isEmpty());
    QCOMPARE(planner->state(), RoutePlanner::Idle);

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *control) {
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto trigger = [window](const char *name) {
        auto *action = window->findChild<QObject *>(QString::fromLatin1(name));
        return action && QMetaObject::invokeMethod(action, "trigger");
    };
    QVERIFY(trigger("markersAction"));
    waitForLayers(window);
    QVERIFY(!markers.add(QStringLiteral("Invalid"), QPointF(0, 100)));
    auto *error = item("markersError");
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), markers.error());
    QVERIFY(trigger("planMarkerRouteAction"));
    QTRY_VERIFY(item("markerRouteChoice2") && item("markerRouteChoice2")->width() > 0);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("planMarkerRouteDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    window->grabWindow();
    QVERIFY(!item("markerRouteChoice3"));
    QCOMPARE(item("markerRouteChoice0")->property("text").toString(), QStringLiteral("Start"));
    QTRY_VERIFY(item("navigateThroughMarkers") && !item("navigateThroughMarkers")->isEnabled());
    tap(item("markerRouteChoice2"));
    QTRY_VERIFY(item("markerRouteChoice2")->property("checked").toBool());
    tap(item("markerRouteChoice0"));
    QTRY_VERIFY(item("markerRouteChoice0")->property("checked").toBool());
    tap(item("markerRouteChoice1"));
    QTRY_VERIFY(item("markerRouteChoice1")->property("checked").toBool());
    QTRY_VERIFY(item("navigateThroughMarkers")->isEnabled());
    saveScreenshot(window, QStringLiteral("phone-plan-marker-route.png"));
    tap(item("navigateThroughMarkers"));
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QCOMPARE(planner->stops(), QList<QPointF>{middle});
    QVERIFY(QLineF(planner->points().first(), start).length() < 0.001);
    QVERIFY(QLineF(planner->points().last(), end).length() < 0.001);
    QVERIFY(!map->routeThroughMarkers({3}, false, false).isEmpty());
    QCOMPARE(planner->state(), RoutePlanner::Ready);
    waitForLayers(window);
    const auto customPath = directory.filePath(QStringLiteral("navigation.render.xml"));
    QVERIFY(MapDownloadFixtures::writeFile(customPath, R"(<renderingStyle name="Navigation test" depends="default">
      <renderingAttribute name="route">
        <case color="#12da34" strokeWidth="12"><apply_if nightMode="true" color="#e72ab9"/></case>
      </renderingAttribute></renderingStyle>)"));
    map->setMapStyleDirectory(directory.filePath(QStringLiteral("styles")));
    const auto style = map->importMapStyle(QUrl::fromLocalFile(customPath));
    QVERIFY(!style.isEmpty());
    QVERIFY(map->setMapAppearance(style, 100, 100));
    QTRY_VERIFY(showsTrack(window->grabWindow(), qRgb(18, 218, 52)));
    saveScreenshot(window, QStringLiteral("phone-marker-route-style-day.png"));
    map->setPalette(MapView::Night);
    QTRY_VERIFY(showsTrack(window->grabWindow(), qRgb(231, 42, 185)));
    saveScreenshot(window, QStringLiteral("phone-marker-route-style-night.png"));
    map->setPalette(MapView::Day);
    QTRY_VERIFY(showsTrack(window->grabWindow(), qRgb(18, 218, 52)));
    QVERIFY(map->setMapAppearance(QStringLiteral("default"), 100, 100));
    QTRY_VERIFY(!showsTrack(window->grabWindow(), qRgb(18, 218, 52)));
    QVERIFY(map->previewMapAppearance(style, 100, 100));
    QTRY_VERIFY(showsTrack(window->grabWindow(), qRgb(18, 218, 52)));
    QCOMPARE(map->mapStyle(), QStringLiteral("default"));
    map->endMapAppearancePreview();
    QTRY_VERIFY(!showsTrack(window->grabWindow(), qRgb(18, 218, 52)));
    QVERIFY(map->setMapAppearance(style, 100, 100));
    QTRY_VERIFY(showsTrack(window->grabWindow(), qRgb(18, 218, 52)));

    source->report(start, 1);
    QVERIFY(location.fix().isValid());
    QVERIFY(map->routeThroughMarkers({2, 1}, true, true).isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
    QCOMPARE(planner->stops(), (QList<QPointF>{middle, end}));
    QVERIFY(QLineF(planner->points().first(), start).length() < 0.001);
    QVERIFY(QLineF(planner->points().last(), start).length() < 0.001);
}
void MapMarkerTest::synchronizesFavoriteMarkers()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto favoritesPath = directory.filePath(QStringLiteral("favorites.gpx"));
    const auto markersPath = directory.filePath(QStringLiteral("markers.json"));
    const auto group = QStringLiteral("River walks");
    const auto newGroup = QStringLiteral("Walks");
    const auto first = QStringLiteral("Bridge");
    const auto second = QStringLiteral("Harbor");
    const QPointF bridge(24.15, 56.93);
    {
        Favorites favorites(favoritesPath);
        MapMarkers markers(markersPath, &favorites);
        QAbstractItemModelTester tester(&markers, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QVERIFY(favorites.add(first, group, bridge));
        QVERIFY(favorites.add(second, group, {24.17, 56.94}));
        QVERIFY(markers.add(QStringLiteral("Standalone"), {24.19, 56.95}));
        QVERIFY(!markers.setFavoriteGroupEnabled(newGroup, true));
        QVERIFY(markers.setFavoriteGroupEnabled(group, true));
        QCOMPARE(markers.activeMarkers().size(), 3);
        QCOMPARE(markers.activeMarkers().at(1).name, first);
        QVERIFY(!markers.remove(1));
        QVERIFY(markers.setPassed(1, true));
        QVERIFY(favorites.markerPoints(group).first().passed);
        QCOMPARE(markers.activeMarkers().size(), 2);
        QVERIFY(markers.undoMoveToHistory());
        QVERIFY(!favorites.markerPoints(group).first().passed);
        QCOMPARE(markers.activeMarkers().at(1).name, first);
        QVERIFY(markers.setPassed(1, true));
        QVERIFY(markers.setPassed(0, true));
        QVERIFY(markers.clearStandaloneHistory());
        QCOMPARE(markers.rowCount(), 2);
        QVERIFY(favorites.markerPoints(group).first().passed);
        QVERIFY(markers.add(QStringLiteral("Standalone"), {24.19, 56.95}));
        QVERIFY(favorites.editGroup(group, newGroup, QStringLiteral("#e6a530"), false, false));
        QCOMPARE(markers.favoriteGroups(), QStringList{newGroup});
        QCOMPARE(markers.activeMarkers().size(), 1);
        QCOMPARE(markers.rowCount(), 2);
        QVERIFY(favorites.editGroup(newGroup, newGroup, QStringLiteral("#e6a530"), true, false));
        QCOMPARE(markers.activeMarkers().at(1).name, second);
    }

    Favorites restoredFavorites(favoritesPath);
    MapMarkers restored(markersPath, &restoredFavorites);
    QCOMPARE(restored.favoriteGroups(), QStringList{newGroup});
    QCOMPARE(restored.rowCount(), 3);
    QCOMPARE(restored.activeMarkers().size(), 2);
    QVERIFY(restoredFavorites.markerPoints(newGroup).first().passed);
    QVERIFY(restored.setPassed(2, false));
    QVERIFY(!restoredFavorites.markerPoints(newGroup).first().passed);
    QCOMPARE(restored.activeMarkers().size(), 3);
    QVERIFY(restoredFavorites.remove(1));
    QCOMPARE(restored.activeMarkers().size(), 2);
    QVERIFY(restored.setFavoriteGroupEnabled(newGroup, false));
    QCOMPARE(restored.activeMarkers().size(), 1);

    MapMarkers unwritable(favoritesPath + QStringLiteral("/markers.json"), &restoredFavorites);
    QVERIFY(!unwritable.setFavoriteGroupEnabled(newGroup, true));
    QVERIFY(unwritable.favoriteGroups().isEmpty());
    QCOMPARE(unwritable.rowCount(), 0);

    // A group rename must retain the linked marker's position and color,
    // including across a reload.
    const auto renameFavoritesPath = directory.filePath(QStringLiteral("rename.gpx"));
    const auto renameMarkersPath = directory.filePath(QStringLiteral("rename.json"));
    Favorites renameFavorites(renameFavoritesPath);
    MapMarkers renameMarkers(renameMarkersPath, &renameFavorites);
    QVERIFY(renameFavorites.add(first, group, bridge));
    QVERIFY(renameMarkers.setFavoriteGroupEnabled(group, true));
    QVERIFY(renameMarkers.add(QStringLiteral("Top"), {24.2, 56.9}));
    const auto beforeRename = renameMarkers.activeMarkers();
    const auto createdRole = renameMarkers.roleNames().key("markerCreatedAt", -1);
    QVERIFY(createdRole >= Qt::UserRole);
    const auto linkedCreatedAt = renameMarkers.data(renameMarkers.index(1), createdRole).toLongLong();
    QVERIFY(linkedCreatedAt > 0);
    QCOMPARE(linkedCreatedAt, beforeRename.at(1).createdAt);
    QVERIFY(renameFavorites.editGroup(group, newGroup, QStringLiteral("#e6a530"), true, false));
    QCOMPARE(renameMarkers.activeMarkers().size(), 2);
    QCOMPARE(renameMarkers.activeMarkers().at(1).name, first);
    QCOMPARE(renameMarkers.activeMarkers().at(1).color, beforeRename.at(1).color);
    QCOMPARE(renameMarkers.data(renameMarkers.index(1), createdRole).toLongLong(), linkedCreatedAt);
    MapMarkers reopened(renameMarkersPath, &renameFavorites);
    QCOMPARE(reopened.activeMarkers(), renameMarkers.activeMarkers());
    QCOMPARE(reopened.data(reopened.index(1), createdRole).toLongLong(), linkedCreatedAt);

    // The favorite GPX commits the explicit group rename even if the marker
    // file cannot be replaced. Reopening must replay it without mistaking a
    // last-point move for a rename.
    const auto recoveryDir = directory.filePath(QStringLiteral("rename-recovery"));
    QVERIFY(QDir().mkpath(recoveryDir));
    const auto renameRecoveryFavoritesPath = directory.filePath(QStringLiteral("rename-recovery.gpx"));
    const auto renameRecoveryMarkersPath = recoveryDir + QStringLiteral("/markers.json");
    QList<MapMarkers::Marker> recoveryBefore;
    {
        Favorites source(renameRecoveryFavoritesPath);
        MapMarkers linked(renameRecoveryMarkersPath, &source);
        QVERIFY(source.add(first, group, bridge));
        QVERIFY(linked.setFavoriteGroupEnabled(group, true));
        QVERIFY(linked.add(QStringLiteral("Top"), {24.2, 56.9}));
        recoveryBefore = linked.activeMarkers();
        QVERIFY(QDir().rename(recoveryDir, recoveryDir + QStringLiteral("-saved")));
        QFile obstruction(recoveryDir);
        QVERIFY(obstruction.open(QIODevice::WriteOnly));
        obstruction.close();
        QVERIFY(source.editGroup(group, newGroup, QStringLiteral("#e6a530"), true, false));
        QVERIFY(!linked.error().isEmpty());
        QCOMPARE(linked.favoriteGroups(), QStringList{newGroup});
        QVERIFY(QFile::remove(recoveryDir));
        QVERIFY(QDir().rename(recoveryDir + QStringLiteral("-saved"), recoveryDir));
    }
    {
        Favorites source(renameRecoveryFavoritesPath);
        MapMarkers linked(renameRecoveryMarkersPath, &source);
        QCOMPARE(linked.favoriteGroups(), QStringList{newGroup});
        QCOMPARE(linked.activeMarkers().size(), 2);
        QCOMPARE(linked.activeMarkers().at(1).id, recoveryBefore.at(1).id);
        QCOMPARE(linked.activeMarkers().at(1).color, recoveryBefore.at(1).color);
        QVERIFY(source.add(second, newGroup, {24.17, 56.94}));
    }
    {
        Favorites source(renameRecoveryFavoritesPath);
        MapMarkers linked(renameRecoveryMarkersPath, &source);
        QCOMPARE(linked.favoriteGroups(), QStringList{newGroup});
        QCOMPARE(linked.activeMarkers().size(), 3);
    }

    // A group deletion must also survive a rejected marker write, even if a
    // group with the same name is recreated before reopening.
    const auto deleteDir = directory.filePath(QStringLiteral("delete-recovery"));
    QVERIFY(QDir().mkpath(deleteDir));
    const auto deleteFavoritesPath = directory.filePath(QStringLiteral("delete-recovery.gpx"));
    const auto deleteMarkersPath = deleteDir + QStringLiteral("/markers.json");
    {
        Favorites source(deleteFavoritesPath);
        MapMarkers linked(deleteMarkersPath, &source);
        QVERIFY(source.add(first, group, bridge));
        QVERIFY(linked.setFavoriteGroupEnabled(group, true));
        QVERIFY(QDir().rename(deleteDir, deleteDir + QStringLiteral("-saved")));
        QFile obstruction(deleteDir);
        QVERIFY(obstruction.open(QIODevice::WriteOnly));
        obstruction.close();
        QVERIFY(source.removeGroup(group));
        QVERIFY(!linked.error().isEmpty());
        QVERIFY(source.add(second, group, {24.17, 56.94}));
        QVERIFY(linked.favoriteGroups().isEmpty());
        QVERIFY(QFile::remove(deleteDir));
        QVERIFY(QDir().rename(deleteDir + QStringLiteral("-saved"), deleteDir));
    }
    {
        Favorites source(deleteFavoritesPath);
        MapMarkers linked(deleteMarkersPath, &source);
        QVERIFY(linked.favoriteGroups().isEmpty());
        QVERIFY(linked.activeMarkers().isEmpty());
        QVERIFY(linked.setFavoriteGroupEnabled(group, true));
        QCOMPARE(linked.activeMarkers().size(), 1);
    }
    const auto beforeBulk = renameMarkers.activeMarkers();
    QVERIFY(renameMarkers.moveActiveToHistory());
    MapMarkers bulkReopened(renameMarkersPath, &renameFavorites);
    QVERIFY(bulkReopened.activeMarkers().isEmpty());
    QCOMPARE(bulkReopened.rowCount(), 2);
    QVERIFY(renameMarkers.undoMoveToHistory());
    QCOMPARE(renameMarkers.activeMarkers(), beforeBulk);
    MapMarkers undoReopened(renameMarkersPath, &renameFavorites);
    QCOMPARE(undoReopened.activeMarkers(), beforeBulk);

    // Rename and move a favorite between enabled groups without losing its
    // marker identity, order or color, then undo after reopening.
    const auto identityFavoritesPath = directory.filePath(QStringLiteral("identity.gpx"));
    const auto identityMarkersPath = directory.filePath(QStringLiteral("identity.json"));
    Favorites identityFavorites(identityFavoritesPath);
    QVERIFY(identityFavorites.add(first, group, bridge));
    QVERIFY(identityFavorites.add(second, newGroup, {24.17, 56.94}));
    MapMarkers identityMarkers(identityMarkersPath, &identityFavorites);
    QVERIFY(identityMarkers.setFavoriteGroupEnabled(group, true));
    QVERIFY(identityMarkers.setFavoriteGroupEnabled(newGroup, true));
    const auto initial = identityMarkers.activeMarkers();
    const auto identity = initial.first().id;
    const auto color = initial.first().color;
    QVERIFY(identityFavorites.editFavorite(0, identityFavorites.favoriteDetails(0),
                                            QStringLiteral("Renamed"), newGroup, {}, {}));
    QCOMPARE(identityMarkers.activeMarkers().first().id, identity);
    QCOMPARE(identityMarkers.activeMarkers().first().color, color);
    QCOMPARE(identityMarkers.activeMarkers().first().name, QStringLiteral("Renamed"));
    const auto beforeRestartUndo = identityMarkers.activeMarkers();
    QVERIFY(identityMarkers.moveActiveToHistory());
    MapMarkers identityReopened(identityMarkersPath, &identityFavorites);
    QVERIFY(identityReopened.canUndoMoveToHistory());
    QVERIFY(identityReopened.undoMoveToHistory());
    QCOMPARE(identityReopened.activeMarkers(), beforeRestartUndo);
    MapMarkers identityReopenedAgain(identityMarkersPath, &identityFavorites);
    QVERIFY(!identityReopenedAgain.canUndoMoveToHistory());
    QCOMPARE(identityReopenedAgain.activeMarkers(), beforeRestartUndo);

    // Moving the last favorite is not a group rename. Keep the enabled
    // source selection on disk so a later favorite in that group is linked.
    const auto movedFavoritesPath = directory.filePath(QStringLiteral("last-moved.gpx"));
    const auto movedMarkersPath = directory.filePath(QStringLiteral("last-moved.json"));
    {
        Favorites movedFavorites(movedFavoritesPath);
        MapMarkers movedMarkers(movedMarkersPath, &movedFavorites);
        QVERIFY(movedFavorites.add(first, group, bridge));
        QVERIFY(movedMarkers.setFavoriteGroupEnabled(group, true));
        QVERIFY(movedFavorites.move(0, newGroup));
        QCOMPARE(movedMarkers.favoriteGroups(), QStringList{group});
        QVERIFY(movedMarkers.activeMarkers().isEmpty());
    }
    {
        Favorites movedFavorites(movedFavoritesPath);
        MapMarkers movedMarkers(movedMarkersPath, &movedFavorites);
        QCOMPARE(movedMarkers.favoriteGroups(), QStringList{group});
        QVERIFY(movedMarkers.activeMarkers().isEmpty());
        QVERIFY(movedFavorites.add(second, group, {24.17, 56.94}));
        QCOMPARE(movedMarkers.activeMarkers().size(), 1);
        QCOMPARE(movedMarkers.activeMarkers().first().name, second);
    }

    // A vanished favorites storage directory must not partially move the
    // remaining standalone marker to history.
    const auto blockedPath = directory.filePath(QStringLiteral("blocked"));
    QVERIFY(QDir().mkpath(blockedPath));
    Favorites blockedFavorites(blockedPath + QStringLiteral("/favorites.gpx"));
    MapMarkers blockedMarkers(directory.filePath(QStringLiteral("blocked-markers.json")), &blockedFavorites);
    QVERIFY(blockedFavorites.add(first, group, bridge));
    QVERIFY(blockedMarkers.setFavoriteGroupEnabled(group, true));
    QVERIFY(blockedMarkers.add(QStringLiteral("Standalone"), {24.2, 56.9}));
    const auto blockedBefore = blockedMarkers.activeMarkers();
    QVERIFY(QDir().rename(blockedPath, blockedPath + QStringLiteral("-moved")));
    QFile obstruction(blockedPath);
    QVERIFY(obstruction.open(QIODevice::WriteOnly));
    obstruction.close();
    QVERIFY(!blockedMarkers.moveActiveToHistory());
    QCOMPARE(blockedMarkers.activeMarkers(), blockedBefore);
    QVERIFY(!blockedMarkers.canUndoMoveToHistory());

    // A failed undo keeps both the history and its durable undo record.
    const auto undoFavoritesPath = directory.filePath(QStringLiteral("undo-favorites.gpx"));
    const auto undoMarkersPath = directory.filePath(QStringLiteral("undo-markers.json"));
    Favorites undoFavorites(undoFavoritesPath);
    MapMarkers undoMarkers(undoMarkersPath, &undoFavorites);
    QVERIFY(undoFavorites.add(first, group, bridge));
    QVERIFY(undoMarkers.setFavoriteGroupEnabled(group, true));
    QVERIFY(undoMarkers.add(QStringLiteral("Standalone"), {24.2, 56.9}));
    const auto undoBefore = undoMarkers.activeMarkers();
    QVERIFY(undoMarkers.moveActiveToHistory());
    QVERIFY(QFile::rename(undoMarkersPath, undoMarkersPath + QStringLiteral(".saved")));
    QVERIFY(QDir().mkdir(undoMarkersPath));
    QVERIFY(!undoMarkers.undoMoveToHistory());
    QVERIFY(undoMarkers.canUndoMoveToHistory());
    QVERIFY(undoMarkers.activeMarkers().isEmpty());
    QVERIFY(undoFavorites.markerPoints(group).first().passed);
    QVERIFY(QDir().rmdir(undoMarkersPath));
    QVERIFY(QFile::rename(undoMarkersPath + QStringLiteral(".saved"), undoMarkersPath));
    MapMarkers retry(undoMarkersPath, &undoFavorites);
    QVERIFY(retry.canUndoMoveToHistory());
    QVERIFY(retry.undoMoveToHistory());
    QCOMPARE(retry.activeMarkers(), undoBefore);

    // A move dialog must not move another favorite after its source row changes.
    const auto stale = undoFavorites.favoriteDetails(0);
    QVERIFY(undoFavorites.remove(0));
    QVERIFY(undoFavorites.add(second, group, {24.17, 56.94}));
    QVERIFY(!undoFavorites.moveIfUnchanged(0, stale, newGroup));
    QCOMPARE(undoFavorites.favoriteDetails(0).value(QStringLiteral("group")).toString(), group);

    // The favorites write may succeed while the separate marker store fails.
    const auto failFavoritesPath = directory.filePath(QStringLiteral("rename-failure.gpx"));
    const auto failMarkersPath = directory.filePath(QStringLiteral("rename-failure.json"));
    Favorites failFavorites(failFavoritesPath);
    MapMarkers failMarkers(failMarkersPath, &failFavorites);
    QVERIFY(failFavorites.add(first, group, bridge));
    QVERIFY(failMarkers.setFavoriteGroupEnabled(group, true));
    const auto originalId = failMarkers.activeMarkers().first().id;
    QVERIFY(QFile::remove(failMarkersPath));
    QVERIFY(QDir().mkdir(failMarkersPath));
    QVERIFY(failFavorites.editGroup(group, newGroup, QStringLiteral("#e6a530"), true, false));
    QCOMPARE(failMarkers.favoriteGroups(), QStringList{newGroup});
    QCOMPARE(failMarkers.activeMarkers().first().id, originalId);
    QCOMPARE(failMarkers.activeMarkers().first().favoriteGroup, newGroup);
    QVERIFY(!failMarkers.error().isEmpty());

    // A restore must not commit the source GPX alone when marker persistence fails.
    const auto recoveryFavoritesPath = directory.filePath(QStringLiteral("recovery.gpx"));
    const auto recoveryMarkersPath = directory.filePath(QStringLiteral("recovery.json"));
    Favorites recoveryFavorites(recoveryFavoritesPath);
    MapMarkers recoveryMarkers(recoveryMarkersPath, &recoveryFavorites);
    QVERIFY(recoveryFavorites.add(first, newGroup, bridge));
    QVERIFY(recoveryMarkers.setFavoriteGroupEnabled(newGroup, true));
    const auto recoveryMarker = recoveryMarkers.activeMarkers().first();
    QVERIFY(recoveryMarkers.setPassed(0, true));
    QVERIFY(QFile::rename(recoveryMarkersPath, recoveryMarkersPath + QStringLiteral(".saved")));
    QVERIFY(QDir().mkdir(recoveryMarkersPath));
    QVERIFY(!recoveryMarkers.setPassed(0, false));
    QVERIFY(!recoveryMarkers.error().isEmpty());
    QVERIFY(recoveryFavorites.markerPoints(newGroup).first().passed);
    QVERIFY(recoveryMarkers.activeMarkers().isEmpty());
    QVERIFY(QDir().rmdir(recoveryMarkersPath));
    QVERIFY(QFile::rename(recoveryMarkersPath + QStringLiteral(".saved"), recoveryMarkersPath));
    MapMarkers retryRestore(recoveryMarkersPath, &recoveryFavorites);
    QVERIFY(retryRestore.setPassed(0, false));
    MapMarkers reopenedRestore(recoveryMarkersPath, &recoveryFavorites);
    QCOMPARE(reopenedRestore.activeMarkers().first().id, recoveryMarker.id);
}
void MapMarkerTest::enablesFavoriteMarkersWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    const auto markerFolder = directory.filePath(QStringLiteral("marker-store"));
    QFile blocker(markerFolder);
    QVERIFY(blocker.open(QIODevice::WriteOnly));
    blocker.close();
    MapMarkers markers(markerFolder + QStringLiteral("/markers.json"), &favorites);
    QVERIFY(favorites.add(QStringLiteral("Bridge"), QStringLiteral("Walks"), {24.15, 56.93}));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                 {QStringLiteral("markers"), QVariant::fromValue(&markers)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window);
    window->showFullScreen();
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("markersAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    auto *groupsAction = window->findChild<QObject *>(QStringLiteral("favoriteMarkerGroupsAction"));
    QVERIFY(groupsAction);
    QVERIFY(QMetaObject::invokeMethod(groupsAction, "trigger"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("favoriteMarkerGroups"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    const auto group = [window] { return sceneItem(window->contentItem(), QStringLiteral("favoriteMarkerGroup")); };
    QTRY_VERIFY(group() && group()->isVisible() && group()->width() > 0 && group()->height() > 0);
    saveScreenshot(window, QStringLiteral("phone-favorite-marker-groups.png"));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *item) {
        QVERIFY(!window->grabWindow().isNull());
        const auto center = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::touchEvent(window, touch).release(0, center, window);
    };
    tap(group());
    auto *error = sceneItem(window->contentItem(), QStringLiteral("favoriteMarkerGroupsError"));
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), markers.error());
    QVERIFY(markers.activeMarkers().isEmpty());
    QVERIFY(!group()->property("checked").toBool());
    QVERIFY(blocker.remove());
    QVERIFY(QDir().mkpath(markerFolder));
    tap(group());
    QTRY_COMPARE(markers.activeMarkers().size(), 1);
    saveScreenshot(window, QStringLiteral("phone-favorite-marker-groups.png"));
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    auto *pass = sceneItem(window->contentItem(), QStringLiteral("toggleMarkerPassed"));
    QVERIFY(pass && pass->isVisible());
    tap(pass);
    QTRY_VERIFY(markers.activeMarkers().isEmpty());
    QVERIFY(favorites.markerPoints(QStringLiteral("Walks")).first().passed);
    auto *undo = window->findChild<QObject *>(QStringLiteral("undoMoveAllMarkersAction"));
    QVERIFY(undo && QMetaObject::invokeMethod(undo, "trigger"));
    QTRY_COMPARE(markers.activeMarkers().size(), 1);
    // The compositor may give the maximized window enough room for the action.
    const auto findVisible = [](QQuickItem *root, const auto &predicate, const auto &self) -> QQuickItem * {
        if (root->isVisible() && root->width() > 0 && root->height() > 0 && predicate(root))
            return root;
        for (auto *child : root->childItems()) {
            if (auto *found = self(child, predicate, self))
                return found;
        }
        return nullptr;
    };
    const auto moreButton = [&] {
        return findVisible(window->contentItem(), [](QQuickItem *item) {
            auto *action = item->property("action").value<QObject *>();
            return action && action->property("tooltip").toString() == QStringLiteral("More Actions");
        }, findVisible);
    };
    const auto moveAll = [&] {
        return findVisible(window->contentItem(), [](QQuickItem *item) {
            auto *action = item->property("action").value<QObject *>();
            return action && action->objectName() == QStringLiteral("moveAllMarkersToHistoryAction");
        }, findVisible);
    };
    QTRY_VERIFY(moveAll() || moreButton());
    if (!moveAll())
        tap(moreButton());
    QTRY_VERIFY(moveAll());
    saveScreenshot(window, QStringLiteral("phone-marker-bulk-menu.png"));
    tap(moveAll());
    QTRY_VERIFY(markers.activeMarkers().isEmpty());
    const auto undoButton = [&] {
        return findVisible(window->contentItem(), [](QQuickItem *item) {
            return item->property("text").toString() == QStringLiteral("Undo")
                && item->property("action").isValid();
        }, findVisible);
    };
    QTRY_VERIFY(undoButton());
    QTest::qWait(600);
    saveScreenshot(window, QStringLiteral("phone-marker-bulk-history.png"));
    tap(undoButton());
    QTRY_COMPARE(markers.activeMarkers().size(), 1);
    QVERIFY(!favorites.markerPoints(QStringLiteral("Walks")).first().passed);
}
void MapMarkerTest::synchronizesTrackWaypointMarkers()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir folder(directory.path());
    const auto file = QStringLiteral("Trip.gpx");
    const auto trackPath = folder.filePath(file);
    QFile source(trackPath);
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write(waypointGroupGpx), waypointGroupGpx.size());
    source.close();
    const auto markersPath = folder.filePath(QStringLiteral("markers.json"));
    // Bulk history and undo include multiple GPX points and standalone
    // markers, preserving the original active order across restart.
    const auto bulkPath = folder.filePath(QStringLiteral("bulk-markers.json"));
    QList<MapMarkers::Marker> bulkBefore;
    {
        Tracks tracks(directory.path());
        MapMarkers bulk(bulkPath, nullptr, &tracks);
        QVERIFY(bulk.setWaypointCategories(file, {QStringLiteral("Walks"), QString()}));
        QVERIFY(bulk.add(QStringLiteral("Standalone"), {24.2, 56.9}));
        bulkBefore = bulk.activeMarkers();
        QCOMPARE(bulkBefore.size(), 3);
        QVERIFY(bulk.moveActiveToHistory());
        QVERIFY(tracks.waypoints(0).first().passed);
        QVERIFY(tracks.waypoints(0).last().passed);
    }
    {
        Tracks tracks(directory.path());
        const auto first = tracks.waypoints(0).first();
        const auto second = tracks.waypoints(0).last();
        const auto entry = [&](const Tracks::Waypoint &point) {
            return QJsonObject{{QStringLiteral("favorite"), false},
                {QStringLiteral("favoriteId"), QString()}, {QStringLiteral("group"), QString()},
                {QStringLiteral("name"), point.name}, {QStringLiteral("longitude"), point.location.x()},
                {QStringLiteral("latitude"), point.location.y()}, {QStringLiteral("track"), file},
                {QStringLiteral("waypoint"), point.index}, {QStringLiteral("before"), point.visitedAt},
                {QStringLiteral("after"), 0}};
        };
        QVERIFY(tracks.setWaypointVisitedAt(0, first.index, 0));
        QFile journal(bulkPath + QStringLiteral(".history-journal"));
        QVERIFY(journal.open(QIODevice::WriteOnly));
        const auto data = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
            {QStringLiteral("transaction"), QStringLiteral("interrupted-undo")},
            {QStringLiteral("entries"), QJsonArray{entry(first), entry(second)}}}).toJson();
        QCOMPARE(journal.write(data), data.size());
        journal.close();
        MapMarkers bulk(bulkPath, nullptr, &tracks);
        QVERIFY2(bulk.error().isEmpty(), qPrintable(bulk.error()));
        QCOMPARE(tracks.waypoints(0).first().visitedAt, first.visitedAt);
        QVERIFY(!QFileInfo::exists(journal.fileName()));
        QVERIFY(bulk.canUndoMoveToHistory());
        QVERIFY(bulk.undoMoveToHistory());
        MapMarkers undoReopened(bulkPath, nullptr, &tracks);
        QVERIFY(!undoReopened.canUndoMoveToHistory());
        QCOMPARE(undoReopened.activeMarkers(), bulk.activeMarkers());
        const auto active = bulk.activeMarkers();
        QCOMPARE(active.size(), bulkBefore.size());
        for (qsizetype i = 0; i < active.size(); ++i) {
            auto expected = bulkBefore.at(i);
            if (!expected.trackFile.isEmpty()) {
                constexpr double gpxPrecision = 1e7;
                expected.location = {std::round(expected.location.x() * gpxPrecision) / gpxPrecision,
                                     std::round(expected.location.y() * gpxPrecision) / gpxPrecision};
            }
            QCOMPARE(active.at(i), expected);
        }
        QVERIFY(!tracks.waypoints(0).first().passed);
        QVERIFY(!tracks.waypoints(0).last().passed);
    }
    // Simulate process interruption after a source write, both before and
    // after the marker store's atomic commit.
    {
        const auto transaction = QStringLiteral("interrupted-transaction");
        const qint64 visited = 1700000000000;
        Tracks tracks(directory.path());
        const auto point = tracks.waypoints(0).first();
        const auto secondPoint = tracks.waypoints(0).last();
        const QJsonObject entry{{QStringLiteral("favorite"), false},
            {QStringLiteral("favoriteId"), QString()}, {QStringLiteral("group"), QString()},
            {QStringLiteral("name"), point.name}, {QStringLiteral("longitude"), point.location.x()},
            {QStringLiteral("latitude"), point.location.y()}, {QStringLiteral("track"), file},
            {QStringLiteral("waypoint"), point.index}, {QStringLiteral("before"), 0},
            {QStringLiteral("after"), visited}};
        auto secondEntry = entry;
        secondEntry.insert(QStringLiteral("name"), secondPoint.name);
        secondEntry.insert(QStringLiteral("longitude"), secondPoint.location.x());
        secondEntry.insert(QStringLiteral("latitude"), secondPoint.location.y());
        secondEntry.insert(QStringLiteral("waypoint"), secondPoint.index);
        const auto journalPath = bulkPath + QStringLiteral(".history-journal");
        const auto writeJournal = [&] {
            QFile journal(journalPath);
            if (!journal.open(QIODevice::WriteOnly | QIODevice::Truncate))
                return false;
            const auto data = QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
                {QStringLiteral("transaction"), transaction},
                {QStringLiteral("entries"), QJsonArray{entry, secondEntry}}}).toJson();
            return journal.write(data) == data.size();
        };
        QVERIFY(tracks.setWaypointVisitedAt(0, point.index, visited));
        QVERIFY(writeJournal());
        MapMarkers recovered(bulkPath, nullptr, &tracks);
        QVERIFY2(recovered.error().isEmpty(), qPrintable(recovered.error()));
        QVERIFY(!tracks.waypoints(0).first().passed);
        QVERIFY(!QFileInfo::exists(journalPath));
        QCOMPARE(recovered.activeMarkers().size(), bulkBefore.size());

        QFile store(bulkPath);
        QVERIFY(store.open(QIODevice::ReadOnly));
        auto root = QJsonDocument::fromJson(store.readAll()).object();
        store.close();
        root.insert(QStringLiteral("historyTransaction"), transaction);
        QVERIFY(store.open(QIODevice::WriteOnly | QIODevice::Truncate));
        const auto data = QJsonDocument(root).toJson();
        QCOMPARE(store.write(data), data.size());
        store.close();
        QVERIFY(writeJournal());
        MapMarkers committed(bulkPath, nullptr, &tracks);
        QVERIFY2(committed.error().isEmpty(), qPrintable(committed.error()));
        QCOMPARE(tracks.waypoints(0).first().visitedAt, visited);
        QCOMPARE(tracks.waypoints(0).last().visitedAt, visited);
        QVERIFY(!QFileInfo::exists(journalPath));
        // A conflicting external edit must not be overwritten on recovery.
        QVERIFY(tracks.setWaypointVisitedAt(0, point.index, visited + 1000));
        QVERIFY(tracks.setWaypointVisitedAt(0, secondPoint.index, 0));
        QVERIFY(writeJournal());
        MapMarkers conflict(bulkPath, nullptr, &tracks);
        QVERIFY(!conflict.error().isEmpty());
        QVERIFY(QFileInfo::exists(journalPath));
        QCOMPARE(tracks.waypoints(0).first().visitedAt, visited + 1000);
        QCOMPARE(tracks.waypoints(0).last().visitedAt, qint64(0));
        QVERIFY(!conflict.add(QStringLiteral("Blocked"), {24, 56}));
        QVERIFY(tracks.setWaypointVisitedAt(0, point.index, visited));
        MapMarkers retry(bulkPath, nullptr, &tracks);
        QVERIFY2(retry.error().isEmpty(), qPrintable(retry.error()));
        QVERIFY(!QFileInfo::exists(journalPath));
        QCOMPARE(tracks.waypoints(0).last().visitedAt, visited);
        QFile badJournal(journalPath);
        QVERIFY(badJournal.open(QIODevice::WriteOnly));
        QCOMPARE(badJournal.write("{broken"), qint64(7));
        badJournal.close();
        MapMarkers invalid(bulkPath, nullptr, &tracks);
        QVERIFY(!invalid.error().isEmpty());
        QVERIFY(!invalid.add(QStringLiteral("Blocked"), {24, 56}));
        QVERIFY(QFileInfo::exists(journalPath));
        QVERIFY(badJournal.remove());
    }
    // Restore the fixture to its initial state for the other scenarios.
    {
        Tracks tracks(directory.path());
        QVERIFY(tracks.setWaypointVisitedAt(0, tracks.waypoints(0).first().index, 0));
        QVERIFY(tracks.setWaypointVisitedAt(0, tracks.waypoints(0).last().index, 0));
    }
    {
        Tracks tracks(directory.path());
        QCOMPARE(tracks.rowCount(), 1);
        MapMarkers markers(markersPath, nullptr, &tracks);
        QCOMPARE(markers.waypointTracks(), QStringList{file});
        QCOMPARE(markers.waypointCategories(file), (QStringList{QStringLiteral("Walks"), QString()}));
        QVERIFY(!markers.setWaypointCategories(file, {QStringLiteral("Stale category")}));
        QVERIFY(!QFileInfo::exists(markersPath));
        tracks.setShown(0, false);
        QVERIFY(markers.setWaypointCategories(file, {QStringLiteral("Walks")}));
        QVERIFY(tracks.isShown(0));
        QCOMPARE(markers.activeMarkers().size(), 1);
        QCOMPARE(markers.activeMarkers().first().name, QStringLiteral("Bridge"));
        QVERIFY(!markers.remove(0));
        QVERIFY(markers.setPassed(0, true));
        QVERIFY(markers.activeMarkers().isEmpty());
        const auto gpx = tracks.document(0);
        QVERIFY(gpx);
        QVERIFY(gpx->points.first()->getValues().contains(QStringLiteral("visited_date")));
        QCOMPARE(gpx->points.last()->name, QStringLiteral("Spring"));
        QVERIFY(markers.setPassed(0, false));
        QVERIFY(markers.setPassed(0, true));
    }

    Tracks tracks(directory.path());
    MapMarkers markers(markersPath, nullptr, &tracks);
    QCOMPARE(markers.selectedWaypointCategories(file), QStringList{QStringLiteral("Walks")});
    QCOMPARE(markers.rowCount(), 1);
    QVERIFY(markers.activeMarkers().isEmpty());
    QVERIFY(markers.setPassed(0, false));
    QCOMPARE(markers.activeMarkers().size(), 1);
    tracks.setShown(0, false);
    QVERIFY(markers.activeMarkers().isEmpty());
    tracks.setShown(0, true);
    QCOMPARE(markers.activeMarkers().size(), 1);
    QCOMPARE(tracks.renameTrack(0, QStringLiteral("Renamed")), QStringLiteral("Renamed"));
    const auto renamed = QStringLiteral("Renamed.gpx");
    QCOMPARE(markers.activeMarkers().first().trackFile, renamed);
    QVERIFY(markers.selectedWaypointCategories(file).isEmpty());
    QVERIFY(markers.setWaypointCategories(renamed, {QString()}));
    QCOMPARE(markers.activeMarkers().first().name, QStringLiteral("Spring"));

    // Missing waypoint source leaves the active marker unchanged.
    const auto renamedPath = folder.filePath(renamed);
    const auto hiddenPath = folder.filePath(QStringLiteral("held.gpx"));
    QVERIFY(QFile::rename(renamedPath, hiddenPath));
    QVERIFY(!markers.setPassed(0, true));
    QCOMPARE(markers.activeMarkers().size(), 1);
    QVERIFY(QFile::rename(hiddenPath, renamedPath));
    QVERIFY(tracks.removeTrack(0));
    QVERIFY(markers.waypointTracks().isEmpty());
    QCOMPARE(markers.rowCount(), 0);
}
void MapMarkerTest::selectsTrackWaypointCategoriesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(directory.filePath(QStringLiteral("Walk.v2.gpx")));
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write(waypointGroupGpx), waypointGroupGpx.size());
    source.close();
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")), nullptr, &tracks);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                                 {QStringLiteral("markers"), QVariant::fromValue(&markers)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("markersAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    auto *groupsAction = window->findChild<QObject *>(QStringLiteral("waypointMarkerGroupsAction"));
    QVERIFY(groupsAction);
    QVERIFY(QMetaObject::invokeMethod(groupsAction, "trigger"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("waypointMarkerGroups"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QLatin1String(name)); };
    QTRY_VERIFY(item("waypointMarkerCategory") && item("waypointMarkerCategory")->isVisible()
                && item("waypointMarkerCategory")->width() > 0 && item("waypointMarkerCategory")->height() > 0);
    auto *category = item("waypointMarkerCategory");
    QCOMPARE(category->property("text").toString(), QStringLiteral("Walks"));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](QQuickItem *control) {
        QVERIFY(!window->grabWindow().isNull());
        const auto center = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::touchEvent(window, touch).release(0, center, window);
    };
    saveScreenshot(window, QStringLiteral("phone-track-waypoint-categories.png"));
    tap(category);
    QTRY_VERIFY(!category->property("checked").toBool());
    saveScreenshot(window, QStringLiteral("phone-track-waypoint-categories.png"));
    auto *apply = item("applyWaypointMarkers");
    QVERIFY(apply && apply->isVisible());
    const auto markersPath = directory.filePath(QStringLiteral("markers.json"));
    QVERIFY(QDir().mkdir(markersPath));
    tap(apply);
    auto *error = item("waypointMarkerGroupsError");
    QTRY_VERIFY(error && error->isVisible());
    QVERIFY(dialog->property("opened").toBool());
    QVERIFY(markers.activeMarkers().isEmpty());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), markers.error());
    QVERIFY(!markers.error().isEmpty());
    QVERIFY(QDir().rmdir(markersPath));
    tap(apply);
    QTRY_COMPARE(markers.activeMarkers().size(), 1);
    QCOMPARE(markers.activeMarkers().first().name, QStringLiteral("Spring"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QTRY_VERIFY(item("mapMarkerSubtitle") && item("mapMarkerSubtitle")->isVisible());
    QCOMPARE(item("mapMarkerSubtitle")->property("text").toString(), QStringLiteral("Walk.v2"));
    QCOMPARE(markers.activeMarkers().first().trackFile, QStringLiteral("Walk.v2.gpx"));
    saveScreenshot(window, QStringLiteral("phone-track-marker-subtitle.png"));
    auto *pass = item("toggleMarkerPassed");
    QVERIFY(pass && pass->isVisible());
    tap(pass);
    QTRY_VERIFY(markers.activeMarkers().isEmpty());
    QVERIFY(tracks.waypoints(0).last().passed);
}
void MapMarkerTest::managesMapMarkersWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("markers"), QVariant::fromValue(&markers)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto fixture = testMap();
    map->restoreMaps({fixture}, {24.159547, 56.92607}, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    QTRY_VERIFY(hasMapDetail(mapImage(window)));

    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QString &name) {
        auto *item = sceneItem(window->contentItem(), name);
        QVERIFY(item && item->isVisible());
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *emptyAction = window->findChild<QObject *>(QStringLiteral("markersAction"));
    QVERIFY(emptyAction && QMetaObject::invokeMethod(emptyAction, "trigger"));
    waitForLayers(window);
    auto *emptyState = sceneItem(window->contentItem(), QStringLiteral("markersEmptyState"));
    QTRY_VERIFY(emptyState && emptyState->isVisible());
    auto *emptyImage = sceneItem(window->contentItem(), QStringLiteral("markersEmptyImage"));
    QTRY_VERIFY(emptyImage && emptyImage->property("status").toInt() == 1);
    saveScreenshot(window, QStringLiteral("phone-map-markers-empty.png"));
    auto *markersPage = sceneItem(window->contentItem(), QStringLiteral("markersPage"));
    QVERIFY(markersPage && QMetaObject::invokeMethod(markersPage, "closeRequested"));
    waitForLayers(window);
    const auto position = sceneCenter(map) + QPoint(40, 35);
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(panel);
    QTest::touchEvent(window, touch).press(0, position, window);
    QTRY_VERIFY(panel->isVisible());
    QTest::touchEvent(window, touch).release(0, position, window);
    const auto selected = panel->property("location").toPointF();
    tap(QStringLiteral("markPlace"));
    QTRY_COMPARE(markers.activeMarkers().size(), 1);
    QCOMPARE(markers.activeMarkers().constFirst().location, selected);
    QTRY_VERIFY(!panel->isVisible());
    const auto pinIsVisible = [window] {
        const auto image = mapImage(window);
        const auto color = MapMarkers::color(0);
        int pixels = 0;
        for (int y = 0; y < image.height(); y += 2) {
            for (int x = 0; x < image.width(); x += 2) {
                const auto pixel = image.pixelColor(x, y);
                if (std::abs(pixel.red() - color.red()) < 5
                    && std::abs(pixel.green() - color.green()) < 5
                    && std::abs(pixel.blue() - color.blue()) < 5 && ++pixels == 8)
                    return true;
            }
        }
        return false;
    };
    QTest::qWait(250);
    saveScreenshot(window, QStringLiteral("phone-map-markers-pin.png"));
    QTRY_VERIFY(pinIsVisible());

    auto *action = window->findChild<QObject *>(QStringLiteral("markersAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("mapMarkerEntry")));
    const auto markerName = sceneItem(window->contentItem(), QStringLiteral("mapMarkerEntry"))->property("text").toString();
    QVERIFY(!markerName.isEmpty());
    const auto accessibleMarkerName = markerName + QStringLiteral(" (1)");
    const auto flag = [window] { return sceneItem(window->contentItem(), QStringLiteral("mapMarkerFlag")); };
    QTRY_VERIFY(flag() && flag()->isVisible() && flag()->property("valid").toBool());
    QTRY_VERIFY(flag()->width() > 0 && flag()->height() > 0);
    QCOMPARE(flag()->property("color").value<QColor>(), MapMarkers::color(0));
    auto *passButton = sceneItem(window->contentItem(), QStringLiteral("toggleMarkerPassed"));
    auto *passCircle = sceneItem(window->contentItem(), QStringLiteral("markerPassedCircle"));
    QVERIFY(passButton && passCircle && passCircle->isVisible());
    auto *passIcon = sceneItem(window->contentItem(), QStringLiteral("markerPassedIcon"));
    QTRY_VERIFY(passIcon && passIcon->property("valid").toBool());
    QCOMPARE(passCircle->width(), passCircle->height());
    QVERIFY(passCircle->width() < passButton->width());
    auto *accessiblePass = QAccessible::queryAccessibleInterface(passButton);
    QVERIFY(accessiblePass);
    QCOMPARE(accessiblePass->role(), QAccessible::Button);
    QCOMPARE(accessiblePass->text(QAccessible::Name), QStringLiteral("Mark %1 as passed").arg(accessibleMarkerName));
    auto *actions = sceneItem(window->contentItem(), QStringLiteral("markerActions"));
    auto *accessibleActions = actions ? QAccessible::queryAccessibleInterface(actions) : nullptr;
    QVERIFY(accessibleActions);
    QCOMPARE(accessibleActions->role(), QAccessible::Button);
    QCOMPARE(accessibleActions->text(QAccessible::Name), QStringLiteral("Actions for marker %1").arg(accessibleMarkerName));
    emptyState = sceneItem(window->contentItem(), QStringLiteral("markersEmptyState"));
    QVERIFY(emptyState && !emptyState->isVisible());
    saveScreenshot(window, QStringLiteral("phone-map-markers.png"));
    const auto tapCircleMargin = [window, touch](QQuickItem *button) {
        const auto point = button->mapToScene(QPointF(button->width() * 0.1, button->height() * 0.5)).toPoint();
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tapCircleMargin(passButton);
    QTRY_VERIFY(markers.activeMarkers().isEmpty());
    QTRY_VERIFY(flag() && flag()->isVisible() && flag()->property("valid").toBool()
                && flag()->property("color").value<QColor>() != MapMarkers::color(0));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("toggleMarkerPassed")));
    passButton = sceneItem(window->contentItem(), QStringLiteral("toggleMarkerPassed"));
    passCircle = sceneItem(window->contentItem(), QStringLiteral("markerPassedCircle"));
    QVERIFY(passButton && passCircle && passCircle->isVisible());
    passIcon = sceneItem(window->contentItem(), QStringLiteral("markerPassedIcon"));
    QTRY_VERIFY(passIcon && passIcon->property("valid").toBool());
    accessiblePass = QAccessible::queryAccessibleInterface(passButton);
    QVERIFY(accessiblePass);
    QCOMPARE(accessiblePass->text(QAccessible::Name), QStringLiteral("Restore marker %1").arg(accessibleMarkerName));
    saveScreenshot(window, QStringLiteral("phone-map-markers-history.png"));
    tapCircleMargin(passButton);
    QTRY_COMPARE(markers.activeMarkers().size(), 1);
    QTRY_VERIFY(flag() && flag()->property("color").value<QColor>() == MapMarkers::color(0));
    tap(QStringLiteral("mapMarkerEntry"));
    QTRY_VERIFY(QLineF(map->center(), selected).length() < 0.00001);
    waitForLayers(window);
    QTRY_VERIFY(panel->isVisible());
    for (int i = 0; i < 24; ++i)
        QVERIFY(markers.add(QStringLiteral("Marker %1").arg(i), {24.0 + i * 0.001, 56.9}));
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    auto *list = sceneItem(window->contentItem(), QStringLiteral("mapMarkersList"));
    QVERIFY(list && list->height() > 0);
    const QPoint start = list->mapToScene(QPointF(list->width() * 0.5, list->height() * 0.8)).toPoint();
    const QPoint end = list->mapToScene(QPointF(list->width() * 0.5, list->height() * 0.3)).toPoint();
    const auto previousY = list->property("contentY").toDouble();
    for (int swipe = 0; swipe < 8 && !list->property("atYEnd").toBool(); ++swipe) {
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int i = 1; i <= 10; ++i) {
            QTest::touchEvent(window, touch).move(0, start + (end - start) * i / 10, window);
            QTest::qWait(25);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
        QTest::qWait(500);
    }
    QTRY_VERIFY(list->property("contentY").toDouble() > previousY);
    QTRY_VERIFY(list->property("atYEnd").toBool());
    saveScreenshot(window, QStringLiteral("phone-map-markers-scrolled.png"));
}
