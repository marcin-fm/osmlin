#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/DrawerSwipe.h"
#include "mapview/CheckedTouch.h"
#include "plugins/BundledPlugins.h"
#include "places/MapMarkers.h"
#include "location/MapLocation.h"
#include "map/MapView.h"
#include "tracks/recording/TrackRecorder.h"
#include "tracks/Tracks.h"
#include "tracks/TrackWaypoints.h"
#include "offline-maps/MapDownloads.h"
#include "places/LinkedGpxArchive.h"

#include <QAccessible>
#include <QColor>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlApplicationEngine>
#include <QPointer>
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
    auto *touch = QTest::createTouchDevice();
    auto *menu = sceneItem(window->contentItem(), QStringLiteral("compactMapMenu"));
    QTRY_VERIFY(menu && menu->isVisible() && menu->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, menu));
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *drawerContent = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(drawerContent);
    auto *row = sceneItem(drawerContent, QStringLiteral("compactDrawerAction-aisReceiverAction"));
    QVERIFY(row);
    auto *scroll = row->parentItem();
    while (scroll && !scroll->property("contentY").isValid())
        scroll = scroll->parentItem();
    QVERIFY(scroll);
    QString swipeFailure;
    QVERIFY2(swipeDrawerRowIntoView(window, touch, scroll, row, &swipeFailure),
             qPrintable(swipeFailure));
    QVERIFY(row->isVisible() && row->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, row));
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QVERIFY(layersReady(window));
    const auto control = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("aisConnection"));
    };
    QTRY_VERIFY(control() && control()->isVisible() && control()->isEnabled());
    const auto accessibleName = [window](const char *name) {
        auto *item = sceneItem(window->contentItem(), QString::fromLatin1(name));
        auto *accessible = item ? QAccessible::queryAccessibleInterface(item) : nullptr;
        return accessible ? accessible->text(QAccessible::Name) : QString();
    };
    QCOMPARE(accessibleName("aisProtocol"), QStringLiteral("AIS protocol"));
    QCOMPARE(accessibleName("aisHost"), QStringLiteral("Local bind address"));
    QCOMPARE(accessibleName("aisPort"), QStringLiteral("Port"));
    for (const auto &entry : {qMakePair("aisProtocol", QAccessible::ComboBox),
                              qMakePair("aisHost", QAccessible::EditableText),
                              qMakePair("aisPort", QAccessible::SpinBox)}) {
        auto *item = sceneItem(window->contentItem(), QString::fromLatin1(entry.first));
        auto *accessible = item ? QAccessible::queryAccessibleInterface(item) : nullptr;
        QVERIFY(accessible);
        QCOMPARE(accessible->role(), entry.second);
    }
    receiver.setProtocol(QStringLiteral("TCP"));
    QTRY_COMPARE(accessibleName("aisHost"), QStringLiteral("Server address"));
    receiver.setProtocol(QStringLiteral("UDP"));
    QTRY_COMPARE(accessibleName("aisHost"), QStringLiteral("Local bind address"));
    saveScreenshot(window, QStringLiteral("phone-ais-receiver-settings.png"));
    window->grabWindow();
    const auto switchCenter = sceneCenter(control());
    QPointer<QQuickItem> connection = control();
    auto *accessibleConnection = QAccessible::queryAccessibleInterface(connection.data());
    QVERIFY(accessibleConnection && accessibleConnection->isValid());
    QCOMPARE(accessibleConnection->text(QAccessible::Name), QStringLiteral("Receive AIS"));
    QCOMPARE(accessibleConnection->role(), QAccessible::CheckBox);
    QVERIFY(!accessibleConnection->state().checked);
    QPointer<QQuickItem> host = sceneItem(window->contentItem(), QStringLiteral("aisHost"));
    QPointer<QQuickItem> port = sceneItem(window->contentItem(), QStringLiteral("aisPort"));
    QVERIFY(host && port);
    for (auto *item : {host.data(), port.data()}) {
        QVERIFY(item->isVisible());
        QVERIFY(item->isEnabled());
        auto *accessible = QAccessible::queryAccessibleInterface(item);
        QVERIFY(accessible);
        QVERIFY(accessible->isValid());
        QVERIFY(!accessible->state().disabled);
    }
    QTest::touchEvent(window, touch).press(0, switchCenter, window);
    QTest::touchEvent(window, touch).release(0, switchCenter, window);
    QTRY_VERIFY(receiver.enabled());
    QVERIFY(plugins.setEnabled(pluginId, false));
    QTRY_VERIFY(!receiver.enabled() && !action->property("visible").toBool());
    QVERIFY(plugins.setEnabled(pluginId, true));
    QTRY_VERIFY(action->property("visible").toBool());
    QVERIFY(!receiver.enabled());
    receiver.setEnabled(true);
    QTRY_VERIFY(receiver.enabled());
    QVERIFY(connection);
    QCOMPARE(control(), connection.data());
    accessibleConnection = QAccessible::queryAccessibleInterface(connection.data());
    QVERIFY(accessibleConnection && accessibleConnection->isValid());
    QVERIFY(accessibleConnection->state().checked);
    QTRY_VERIFY(host && port && !host->isEnabled() && !port->isEnabled());
    QCOMPARE(sceneItem(window->contentItem(), QStringLiteral("aisHost")), host.data());
    QCOMPARE(sceneItem(window->contentItem(), QStringLiteral("aisPort")), port.data());
    for (auto *item : {host.data(), port.data()}) {
        auto *accessible = QAccessible::queryAccessibleInterface(item);
        QVERIFY(accessible);
        QVERIFY(accessible->isValid());
        QVERIFY(accessible->state().disabled);
    }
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
    auto *placePanel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QTRY_VERIFY(placePanel && placePanel->isVisible());
    const auto aisDetails = selected.first().at(1).toMap();
    const auto aisName = aisDetails.value(QStringLiteral("name")).toString();
    QCOMPARE(sceneItem(placePanel, QStringLiteral("placeName"))->property("text").toString(),
             aisName.isEmpty()
                 ? QStringLiteral("AIS object with MMSI %1").arg(aisDetails.value(QStringLiteral("mmsi")).toString())
                 : aisName);
    auto expectedDescription = QStringLiteral("MMSI: %1").arg(aisDetails.value(QStringLiteral("mmsi")).toString());
    if (aisDetails.contains(QStringLiteral("speed")))
        expectedDescription += QStringLiteral("\nSpeed: %1 kn").arg(aisDetails.value(QStringLiteral("speed")).toString());
    if (aisDetails.contains(QStringLiteral("course")))
        expectedDescription += QStringLiteral("\nCourse: %1°").arg(aisDetails.value(QStringLiteral("course")).toString());
    QCOMPARE(placePanel->property("detail").toString(), expectedDescription);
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

int waypointColorPixelCount(const QImage &image)
{
    constexpr QRgb waypointColor = 0xff336699;
    const int radius = qRound(48 * image.devicePixelRatio());
    const QRect area = QRect(image.width() / 2 - radius, image.height() / 2 - radius,
                             2 * radius, 2 * radius).intersected(image.rect());
    int pixels = 0;
    for (int y = area.top(); y <= area.bottom(); ++y) {
        for (int x = area.left(); x <= area.right(); ++x) {
            const QColor color(image.pixel(x, y));
            if (qAbs(color.red() - qRed(waypointColor)) < 12
                && qAbs(color.green() - qGreen(waypointColor)) < 12
                && qAbs(color.blue() - qBlue(waypointColor)) < 12)
                ++pixels;
        }
    }
    return pixels;
}

struct WaypointWindow
{
    MapLocation location{new TestPositionSource};
    TrackRecorder recorder;
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    MapView *map = nullptr;

    WaypointWindow(Tracks &tracks, const QString &directory)
        : recorder(tracks, location, QDir(directory).filePath(QStringLiteral("recording.sqlite")))
    {
        engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                     {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                                     {QStringLiteral("recorder"), QVariant::fromValue(&recorder)}});
    }

    void open()
    {
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window && QTest::qWaitForWindowActive(window));
        window->showMaximized();
        QTRY_COMPARE(window->visibility(), QWindow::Maximized);
        map = window->findChild<MapView *>();
        QVERIFY(map);
    }

    void restore(const QPointF &bridge)
    {
        map->restoreMaps({testMap()}, bridge, 16);
        QTRY_VERIFY(map->mapAvailable());
        QTRY_COMPARE(map->zoom(), 16);
    }
};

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

void MapViewTest::backsUpLinkedGpxMarkers()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto tracksPath = directory.filePath(QStringLiteral("tracks"));
    const auto mapsPath = directory.filePath(QStringLiteral("maps"));
    const auto markerPath = directory.filePath(QStringLiteral("markers.json"));
    QVERIFY(QDir().mkpath(tracksPath));
    QVERIFY(QDir().mkpath(mapsPath));
    const auto path = QDir(tracksPath).filePath(trackName);
    QVERIFY(writeFixture(path, source));
    QString id;
    {
        Tracks tracks(tracksPath);
        MapMarkers markers(markerPath, nullptr, &tracks);
        MapDownloads downloads(mapsPath, {}, {});
        connect(&downloads, &MapDownloads::localOperationsRefreshing, &markers, &MapMarkers::beginLocalOperationsRefresh);
        connect(&downloads, &MapDownloads::mapInstalled, &tracks, &Tracks::refreshDownloadedTrack);
        connect(&downloads, &MapDownloads::mapRemoved, &tracks, &Tracks::refreshDownloadedTrack);
        connect(&downloads, &MapDownloads::gpxMetadataChanged, &markers, &MapMarkers::reloadAfterGpxMove);
        QVERIFY(markers.add(QStringLiteral("standalone"), QPointF(24.1, 56.9)));
        QVERIFY(markers.setWaypointCategories(trackName, {QStringLiteral("Walk")}));
        QCOMPARE(markers.activeMarkers().size(), 2);
        id = markers.activeMarkers().last().id;
        const auto backup = QDir(mapsPath).filePath(QStringLiteral("backup/") + trackName);
        QVERIFY(QDir().mkpath(QFileInfo(backup).absolutePath()));
        QVERIFY(writeFixture(backup, "collision"));
        downloads.changeLocalMap(trackName, false, MapDownloads::Backup);
        QVERIFY(!downloads.error().isEmpty());
        QCOMPARE(markers.activeMarkers().last().id, id);
        QVERIFY(QFile::remove(backup));
        downloads.changeLocalMap(trackName, false, MapDownloads::Backup);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(markers.activeMarkers().size(), 1);
        QVERIFY(markers.selectedWaypointCategories(trackName).isEmpty());
        QVERIFY(writeFixture(path, source));
        tracks.refreshDownloadedTrack(QUrl::fromLocalFile(path));
        QCOMPARE(markers.activeMarkers().size(), 1);
        QVERIFY(QFile::remove(path));
        tracks.refreshDownloadedTrack(QUrl::fromLocalFile(path));
    }
    {
        Tracks tracks(tracksPath);
        MapMarkers markers(markerPath, nullptr, &tracks);
        QCOMPARE(markers.activeMarkers().size(), 1);
        MapDownloads downloads(mapsPath, {}, {});
        connect(&downloads, &MapDownloads::localOperationsRefreshing, &markers, &MapMarkers::beginLocalOperationsRefresh);
        connect(&downloads, &MapDownloads::mapInstalled, &tracks, &Tracks::refreshDownloadedTrack);
        connect(&downloads, &MapDownloads::mapRemoved, &tracks, &Tracks::refreshDownloadedTrack);
        connect(&downloads, &MapDownloads::gpxMetadataChanged, &markers, &MapMarkers::reloadAfterGpxMove);
        downloads.changeLocalMap(trackName, true, MapDownloads::Restore);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(markers.activeMarkers().size(), 2);
        QCOMPARE(markers.activeMarkers().last().id, id);
        QCOMPARE(markers.selectedWaypointCategories(trackName), QStringList{QStringLiteral("Walk")});
    }
    {
        Tracks tracks(tracksPath);
        MapMarkers markers(markerPath, nullptr, &tracks);
        QCOMPARE(markers.activeMarkers().size(), 2);
        QCOMPARE(markers.activeMarkers().last().id, id);
        QVERIFY(markers.setPassed(1, true));
        QCOMPARE(markers.rowCount(), 2);
        QVERIFY(markers.canUndoMoveToHistory());
        MapDownloads downloads(mapsPath, {}, {});
        connect(&downloads, &MapDownloads::localOperationsRefreshing, &markers, &MapMarkers::beginLocalOperationsRefresh);
        connect(&downloads, &MapDownloads::mapInstalled, &tracks, &Tracks::refreshDownloadedTrack);
        connect(&downloads, &MapDownloads::mapRemoved, &tracks, &Tracks::refreshDownloadedTrack);
        connect(&downloads, &MapDownloads::gpxMetadataChanged, &markers, &MapMarkers::reloadAfterGpxMove);
        downloads.changeLocalMap(trackName, false, MapDownloads::Backup);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(markers.rowCount(), 1);
    }
    {
        Tracks tracks(tracksPath);
        MapMarkers markers(markerPath, nullptr, &tracks);
        QCOMPARE(markers.rowCount(), 1);
        MapDownloads downloads(mapsPath, {}, {});
        connect(&downloads, &MapDownloads::localOperationsRefreshing, &markers, &MapMarkers::beginLocalOperationsRefresh);
        connect(&downloads, &MapDownloads::mapInstalled, &tracks, &Tracks::refreshDownloadedTrack);
        connect(&downloads, &MapDownloads::mapRemoved, &tracks, &Tracks::refreshDownloadedTrack);
        connect(&downloads, &MapDownloads::gpxMetadataChanged, &markers, &MapMarkers::reloadAfterGpxMove);
        downloads.changeLocalMap(trackName, true, MapDownloads::Restore);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(markers.rowCount(), 2);
        QVERIFY(markers.canUndoMoveToHistory());
        QVERIFY(markers.undoMoveToHistory());
        QCOMPARE(markers.activeMarkers().last().id, id);
        const auto otherName = QStringLiteral("Other.gpx");
        const auto otherPath = QDir(tracksPath).filePath(otherName);
        QVERIFY(writeFixture(otherPath, source));
        tracks.refreshDownloadedTrack(QUrl::fromLocalFile(otherPath));
        QVERIFY(markers.setWaypointCategories(otherName, {QStringLiteral("Walk")}));
        const auto otherId = markers.activeMarkers().last().id;
        downloads.changeLocalMap(trackName, false, MapDownloads::Backup);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(markers.activeMarkers().size(), 2);
        QCOMPARE(markers.activeMarkers().last().id, otherId);
        downloads.changeLocalMap(trackName, true, MapDownloads::Restore);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(markers.activeMarkers().size(), 3);
        QCOMPARE(markers.activeMarkers().at(1).id, id);
        QCOMPARE(markers.activeMarkers().last().id, otherId);
        // Simulate interruption after the rename, before the marker store commit.
        const auto archivePath = QDir(mapsPath).filePath(QStringLiteral("backup/") + trackName);
        QJsonObject before;
        QVERIFY(LinkedGpxArchive::read(markerPath, &before));
        QString operationError;
        QVERIFY(LinkedGpxArchive::operate(markerPath, trackName, path, archivePath, 0, &operationError));
        QJsonObject after;
        QVERIFY(LinkedGpxArchive::read(markerPath, &after));
        QVERIFY(QFile::rename(archivePath, path));
        QVERIFY(LinkedGpxArchive::write(markerPath, QJsonDocument(before).toJson()));
        const auto journal = markerPath + QStringLiteral(".gpx-journal");
        QVERIFY(LinkedGpxArchive::write(journal, QJsonDocument(QJsonObject{
            {QStringLiteral("source"), path}, {QStringLiteral("destination"), archivePath},
            {QStringLiteral("hash"), QString::fromLatin1(LinkedGpxArchive::digest(path))},
            {QStringLiteral("before"), before}, {QStringLiteral("after"), after}}).toJson()));
        QVERIFY(QFile::rename(path, archivePath));
        QVERIFY(LinkedGpxArchive::recover(markerPath));
        markers.beginLocalOperationsRefresh();
        tracks.refreshDownloadedTrack(QUrl::fromLocalFile(path));
        markers.reloadAfterGpxMove();
        QCOMPARE(markers.activeMarkers().size(), 2);
        QCOMPARE(markers.activeMarkers().last().id, otherId);
        downloads.changeLocalMap(trackName, true, MapDownloads::Restore);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QCOMPARE(markers.activeMarkers().at(1).id, id);
        downloads.changeLocalMap(trackName, false, MapDownloads::Backup);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        downloads.changeLocalMap(trackName, true, MapDownloads::Delete);
        QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
        QVERIFY(markers.add(QStringLiteral("after delete"), QPointF(24.2, 56.9)));
        QVERIFY(writeFixture(path, source));
        tracks.refreshDownloadedTrack(QUrl::fromLocalFile(path));
        QVERIFY(markers.selectedWaypointCategories(trackName).isEmpty());
        QCOMPARE(markers.activeMarkers().size(), 3);
        QCOMPARE(markers.activeMarkers().first().name, QStringLiteral("after delete"));
        QCOMPARE(markers.activeMarkers().last().id, otherId);
    }
}

static void reentersSavedWaypointEditOnErrorClear()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(trackName);
    QVERIFY(writeFixture(path, source));
    Tracks tracks(directory.path());
    const auto original = trackWaypoints(tracks).first().toMap();
    QVERIFY(!tracks.updateWaypoint(trackName, original, QStringLiteral("bad"), {}, {},
                                   {{QStringLiteral("color"), QStringLiteral("invalid-color")}}));
    QStringList events;
    bool nested = false;
    bool nestedResult = false;
    QObject::connect(&tracks, &Tracks::errorChanged, &tracks, [&] {
        events << QStringLiteral("error");
        if (!nested && tracks.error().isEmpty()) {
            nested = true;
            const auto current = trackWaypoints(tracks).first().toMap();
            nestedResult = tracks.updateWaypoint(trackName, current, QStringLiteral("Nested"),
                                                 QStringLiteral("Walk"), QStringLiteral("Nested description"));
        }
    });
    QObject::connect(&tracks, &Tracks::dataChanged, &tracks, [&] { events << QStringLiteral("data"); });
    QObject::connect(&tracks, &Tracks::waypointsChanged, &tracks, [&] { events << QStringLiteral("waypoints"); });
    const auto modelIndex = tracks.index(0);
    const auto identity = tracks.entryIdentity(0);
    QVERIFY(tracks.updateWaypoint(trackName, original, QStringLiteral("Outer"),
                                  QStringLiteral("Walk"), QStringLiteral("Outer description")));
    QVERIFY(nestedResult);
    QCOMPARE(events, QStringList({"error", "data", "waypoints", "data", "waypoints"}));
    QCOMPARE(tracks.index(0), modelIndex);
    QCOMPARE(tracks.entryIdentity(0), identity);
    QCOMPARE(trackWaypoints(tracks).first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Nested"));
    Tracks reopened(directory.path());
    QCOMPARE(trackWaypoints(reopened).first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Nested"));
}

static void removesEditedTrackDuringErrorClear()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto firstPath = directory.filePath(QStringLiteral("First.gpx"));
    const auto secondPath = directory.filePath(QStringLiteral("Second.gpx"));
    QVERIFY(writeFixture(firstPath, source));
    QVERIFY(writeFixture(secondPath, source));
    Tracks tracks(directory.path());
    QCOMPARE(tracks.count(), 2);
    const int firstRow = tracks.rowForFile(QStringLiteral("First.gpx"));
    const int secondRow = tracks.rowForFile(QStringLiteral("Second.gpx"));
    QVERIFY(firstRow >= 0 && secondRow >= 0 && firstRow != secondRow);
    QCOMPARE(firstRow, 0);
    const auto firstIdentity = tracks.entryIdentity(firstRow);
    const auto secondIdentity = tracks.entryIdentity(secondRow);
    const auto original = tracks.overview(firstRow).value(QStringLiteral("waypoints")).toList().first().toMap();
    QVERIFY(!tracks.updateWaypoint(QStringLiteral("First.gpx"), original, QStringLiteral("bad"), {}, {},
                                   {{QStringLiteral("color"), QStringLiteral("invalid-color")}}));
    QSignalSpy changed(&tracks, &Tracks::dataChanged);
    bool removed = false;
    QObject::connect(&tracks, &Tracks::errorChanged, &tracks, [&] {
        if (!removed && tracks.error().isEmpty()) {
            removed = true;
            QVERIFY(tracks.removeTrackForIdentity(firstIdentity));
        }
    });

    QVERIFY(tracks.updateWaypoint(QStringLiteral("First.gpx"), original, QStringLiteral("Edited"),
                                  QStringLiteral("Walk"), QStringLiteral("Edited description")));
    QCOMPARE(tracks.count(), 1);
    QCOMPARE(tracks.entryIdentity(0), secondIdentity);
    QCOMPARE(changed.size(), 0);

    QTemporaryDir visitDirectory;
    QVERIFY(visitDirectory.isValid());
    QVERIFY(writeFixture(visitDirectory.filePath(QStringLiteral("First.gpx")), source));
    QVERIFY(writeFixture(visitDirectory.filePath(QStringLiteral("Second.gpx")), source));
    Tracks visitTracks(visitDirectory.path());
    QCOMPARE(visitTracks.rowForFile(QStringLiteral("First.gpx")), 0);
    const auto visitIdentity = visitTracks.entryIdentity(0);
    const int waypoint = visitTracks.waypoints(0).first().index;
    QVERIFY(!visitTracks.updateWaypoint(QStringLiteral("First.gpx"),
                                        visitTracks.overview(0).value(QStringLiteral("waypoints"))
                                            .toList().first().toMap(),
                                        QStringLiteral("bad"), {}, {},
                                        {{QStringLiteral("color"), QStringLiteral("invalid-color")}}));
    QSignalSpy visitChanged(&visitTracks, &Tracks::dataChanged);
    QSignalSpy visitWaypointsChanged(&visitTracks, &Tracks::waypointsChanged);
    QStringList visitEvents;
    QObject::connect(&visitTracks, &Tracks::errorChanged, &visitTracks, [&] {
        if (visitTracks.error().isEmpty()) {
            visitEvents << QStringLiteral("error");
            QVERIFY(visitTracks.removeTrackForIdentity(visitIdentity));
        }
    });
    QObject::connect(&visitTracks, &Tracks::waypointsChanged, &visitTracks, [&] {
        visitEvents << QStringLiteral("waypoints");
    });
    QVERIFY(visitTracks.setWaypointVisitedAt(0, waypoint, 1234));
    QCOMPARE(visitTracks.count(), 1);
    QCOMPARE(visitTracks.entryIdentity(0), visitTracks.entryIdentity(visitTracks.rowForFile(QStringLiteral("Second.gpx"))));
    QCOMPARE(visitChanged.size(), 0);
    QCOMPARE(visitWaypointsChanged.size(), 1);
    QCOMPARE(visitEvents, QStringList({QStringLiteral("error"), QStringLiteral("waypoints")}));

    QTemporaryDir moveDirectory;
    QVERIFY(moveDirectory.isValid());
    QVERIFY(writeFixture(moveDirectory.filePath(QStringLiteral("First.gpx")), source));
    QVERIFY(writeFixture(moveDirectory.filePath(QStringLiteral("Second.gpx")), source));
    Tracks moveTracks(moveDirectory.path());
    const int movedRow = moveTracks.rowForFile(QStringLiteral("Second.gpx"));
    QVERIFY(movedRow >= 0);
    const auto movedIdentity = moveTracks.entryIdentity(movedRow);
    const auto movedOriginal = moveTracks.overview(movedRow).value(QStringLiteral("waypoints"))
                                   .toList().first().toMap();
    QVERIFY(!moveTracks.updateWaypoint(QStringLiteral("Second.gpx"), movedOriginal,
                                       QStringLiteral("bad"), {}, {},
                                       {{QStringLiteral("color"), QStringLiteral("invalid-color")}}));
    QSignalSpy movedChanged(&moveTracks, &Tracks::dataChanged);
    QStringList movedEvents;
    bool removedFirst = false;
    QObject::connect(&moveTracks, &Tracks::errorChanged, &moveTracks, [&] {
        if (moveTracks.error().isEmpty()) {
            movedEvents << QStringLiteral("error");
            if (removedFirst)
                return;
            removedFirst = true;
            QVERIFY(moveTracks.removeTrackForIdentity(moveTracks.entryIdentity(
                moveTracks.rowForFile(QStringLiteral("First.gpx")))));
        }
    });
    QObject::connect(&moveTracks, &Tracks::dataChanged, &moveTracks, [&] {
        movedEvents << QStringLiteral("data");
    });
    QVERIFY(moveTracks.updateWaypoint(QStringLiteral("Second.gpx"), movedOriginal,
                                      QStringLiteral("Moved"), QStringLiteral("Walk"),
                                      QStringLiteral("Moved description")));
    QCOMPARE(moveTracks.count(), 1);
    QCOMPARE(moveTracks.entryIdentity(0), movedIdentity);
    QCOMPARE(movedChanged.size(), 1);
    QCOMPARE(qvariant_cast<QModelIndex>(movedChanged.first().at(0)).row(), 0);
    QCOMPARE(movedEvents, QStringList({QStringLiteral("error"), QStringLiteral("data")}));
    return;
}

void MapViewTest::editsSavedTrackWaypoints()
{
    removesEditedTrackDuringErrorClear();
    reentersSavedWaypointEditOnErrorClear();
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

void MapViewTest::inheritsWaypointGroupAppearance()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(trackName);
    auto fixture = QByteArray(source);
    fixture.replace("<color extra:source=\"original\">#ff336699</color>", "");
    fixture.replace("</g:gpx>", "<g:extensions><points_groups><group name=\"Walk\" color=\"#ff123456\" icon=\"special_star\" background=\"square\"/></points_groups></g:extensions></g:gpx>");
    QVERIFY(writeFixture(path, fixture));
    Tracks tracks(directory.path());
    QVERIFY(tracks.setShown(0, true));
    QCOMPARE(tracks.visibleWaypointPins().size(), 1);
    auto pin = tracks.visibleWaypointPins().first().waypoint;
    QCOMPARE(pin.value(QStringLiteral("color")).toString(), QString());
    QCOMPARE(pin.value(QStringLiteral("effective_color")).toString(), QStringLiteral("#ff123456"));
    QCOMPARE(pin.value(QStringLiteral("effective_icon")).toString(), QStringLiteral("special_star"));
    QCOMPARE(pin.value(QStringLiteral("effective_background")).toString(), QStringLiteral("square"));
    QVERIFY(tracks.updateWaypoint(trackName, pin, QStringLiteral("Changed"), QStringLiteral("Walk"), {}));
    QVERIFY(readTrack(path).contains("extra:kind=\"example\""));
    pin = tracks.visibleWaypointPins().first().waypoint;
    QVERIFY(tracks.updateWaypoint(trackName, pin, QStringLiteral("Changed"), QStringLiteral("Walk"), {},
                                 {{QStringLiteral("color"), QStringLiteral("#abcdef")}}));
    QCOMPARE(tracks.visibleWaypointPins().first().waypoint.value(QStringLiteral("effective_color")).toString(),
             QStringLiteral("#abcdef"));
    QVERIFY(tracks.updateWaypointGroup(trackName, QStringLiteral("Walk"),
        {{QStringLiteral("color"), QStringLiteral("#2255aa")},
         {QStringLiteral("updatePointsAppearance"), false}}));
    QCOMPARE(tracks.visibleWaypointPins().first().waypoint.value(QStringLiteral("effective_color")).toString(),
             QStringLiteral("#abcdef"));
    const auto beforeInvalidGroup = readTrack(path);
    QVERIFY(!tracks.updateWaypointGroup(trackName, QStringLiteral("Walk"),
        {{QStringLiteral("color"), QStringLiteral("invalid-color")},
         {QStringLiteral("updatePointsAppearance"), false}}));
    QCOMPARE(readTrack(path), beforeInvalidGroup);
    pin = tracks.visibleWaypointPins().first().waypoint;
    QVERIFY(tracks.updateWaypoint(trackName, pin, QStringLiteral("Changed"), QStringLiteral("Walk"), {},
                                 {{QStringLiteral("color"), QString()}}));
    Tracks reopened(directory.path());
    QVERIFY(reopened.setShown(0, true));
    pin = reopened.visibleWaypointPins().first().waypoint;
    QCOMPARE(pin.value(QStringLiteral("effective_color")).toString(), QStringLiteral("#ff2255aa"));
    QVERIFY(reopened.setWaypointGroupVisible(trackName, QStringLiteral("Walk"), false));
    Tracks hidden(directory.path());
    QVERIFY(hidden.setShown(0, true));
    QVERIFY(hidden.visibleWaypointPins().isEmpty());
    const auto exported = QUrl::fromLocalFile(directory.filePath(QStringLiteral("exported.gpx")));
    QVERIFY2(hidden.exportGpx(trackName, exported), qPrintable(hidden.error()));
    QCOMPARE(readTrack(exported.toLocalFile()), readTrack(path));
    Tracks imported(directory.filePath(QStringLiteral("imported")));
    QVERIFY2(imported.importGpx(exported), qPrintable(imported.error()));
    QCOMPARE(readTrack(directory.filePath(QStringLiteral("imported/exported.gpx"))), readTrack(path));
    QVERIFY(imported.setShown(imported.rowForFile(QStringLiteral("exported.gpx")), true));
    QVERIFY(imported.visibleWaypointPins().isEmpty());
    QVERIFY(imported.setWaypointGroupVisible(QStringLiteral("exported.gpx"), QStringLiteral("Walk"), true));
    QCOMPARE(imported.visibleWaypointPins().first().waypoint.value(QStringLiteral("effective_color")).toString(),
             QStringLiteral("#ff2255aa"));
}

void MapViewTest::editsWaypointGroupWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(trackName);
    QVERIFY(writeFixture(path, source));
    Tracks tracks(directory.path());
    QVERIFY(tracks.setShown(0, true));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    window->showMaximized();
    QTRY_COMPARE(window->visibility(), QWindow::Maximized);
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [window, touch](QQuickItem *control) {
        QVERIFY(control && control->isVisible());
        revealControl(control);
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    auto *entry = item("trackEntry");
    const auto position = entry->mapToScene({40, entry->height() / 2}).toPoint();
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(item("trackOverviewPage") && item("trackOverviewPage")->isVisible());
    waitForLayers(window);
    QTRY_VERIFY(item("waypointGroupVisibility"));
    tap(item("waypointGroupVisibility"));
    QTRY_VERIFY(tracks.visibleWaypointPins().isEmpty());
    tap(item("editWaypointGroup"));
    QTRY_VERIFY(item("waypointGroupName") && item("waypointGroupName")->isVisible());
    for (const auto &[name, expected] : {
             std::pair{"waypointGroupName", "Waypoint group name"},
             std::pair{"waypointGroupColor", "Waypoint color, leave blank to keep"},
             std::pair{"waypointGroupIcon", "Waypoint icon, leave blank to keep"},
             std::pair{"waypointGroupBackground", "Waypoint background, leave blank to keep"}}) {
        auto *control = item(name);
        QVERIFY2(control, name);
        auto *accessible = QAccessible::queryAccessibleInterface(control);
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name), QString::fromLatin1(expected));
        QCOMPARE(accessible->role(), QAccessible::EditableText);
    }
    tap(item("waypointGroupName"));
    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    for (const char key : QByteArray("hike")) QTest::keyClick(window, key);
    tap(item("waypointGroupColor"));
    item("waypointGroupColor")->setProperty("text", QStringLiteral("invalid-color"));
    tap(item("applyWaypointGroupBatch"));
    auto *groupError = item("waypointGroupError");
    QTRY_VERIFY(groupError && groupError->isVisible());
    auto *accessibleGroupError = QAccessible::queryAccessibleInterface(groupError);
    QVERIFY(accessibleGroupError);
    QCOMPARE(accessibleGroupError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleGroupError->text(QAccessible::Name), tracks.error());
    tap(item("waypointGroupColor"));
    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    for (const char key : QByteArray("#123456")) QTest::keyClick(window, key);
    saveScreenshot(window, QStringLiteral("phone-edit-waypoint-group.png"));
    tap(item("applyWaypointGroupBatch"));
    QTRY_COMPARE(trackWaypoints(tracks).first().toMap().value(QStringLiteral("category")).toString(),
                 QStringLiteral("hike"));
    QVERIFY(tracks.visibleWaypointPins().isEmpty());
    QVERIFY(readTrack(path).contains("extra:kind=\"example\""));
    Tracks reopened(directory.path());
    QVERIFY(reopened.setShown(0, true));
    QVERIFY(reopened.visibleWaypointPins().isEmpty());
    QVERIFY(reopened.setWaypointGroupVisible(trackName, QStringLiteral("hike"), true));
    QCOMPARE(reopened.visibleWaypointPins().first().waypoint.value(QStringLiteral("color")).toString(),
             QStringLiteral("#123456"));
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
    window->showMaximized();
    QTRY_COMPARE(window->visibility(), QWindow::Maximized);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) {
        auto *control = item(name);
        if (!control || !control->isVisible() || !control->isEnabled())
            return false;
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
        return true;
    };
    map->restoreMaps({testMap()}, QPointF(24.1601, 56.9272), 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    window->grabWindow();
    const QPoint center(window->width() / 2, window->height() / 2);
    QTest::touchEvent(window, touch).press(0, center, window);
    QTRY_VERIFY(item("placePanel") && item("placePanel")->isVisible());
    QTest::touchEvent(window, touch).release(0, center, window);
    const auto location = item("placePanel")->property("location").toPointF();
    openPlaceActions(window, touch);
    if (QTest::currentTestFailed())
        return;
    window->grabWindow();
    QVERIFY(tap("saveWaypointAtPlace"));
    QTRY_VERIFY(item("trackWaypointName") && item("trackWaypointName")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-add-track-waypoint-top.png"));
    QVERIFY(tap("trackWaypointName"));
    QTRY_VERIFY(item("trackWaypointName") && item("trackWaypointName")->hasActiveFocus());
    for (const char key : QByteArray("field report"))
        QTest::keyClick(window, key);
    QTRY_COMPARE(item("trackWaypointName")->property("text").toString(), QStringLiteral("field report"));
    QVERIFY(item("trackWaypointCategory"));
    revealControl(item("trackWaypointCategory"));
    QVERIFY(tap("trackWaypointCategory"));
    for (const char key : QByteArray("walk"))
        QTest::keyClick(window, key);
    QVERIFY(item("trackWaypointColor"));
    revealControl(item("trackWaypointColor"));
    QVERIFY(tap("trackWaypointColor"));
    for (const char key : QByteArray("#123456"))
        QTest::keyClick(window, key);
    saveScreenshot(window, QStringLiteral("phone-add-track-waypoint.png"));
    QVERIFY(tap("saveTrackWaypoint"));
    QTRY_COMPARE(trackWaypoints(tracks).size(), 2);
    const auto appended = trackWaypoints(tracks).last().toMap();
    QCOMPARE(appended.value(QStringLiteral("name")).toString(), QStringLiteral("field report"));
    QCOMPARE(appended.value(QStringLiteral("category")).toString(), QStringLiteral("walk"));
    QCOMPARE(appended.value(QStringLiteral("color")).toString(), QStringLiteral("#123456"));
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

    WaypointWindow fixture(tracks, directory.path());
    fixture.open();
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *map = fixture.map;
    auto &recorder = fixture.recorder;
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &position) {
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    fixture.restore(bridge);
    if (QTest::currentTestFailed())
        return;
    window->grabWindow();
    const QPoint center = sceneCenter(map);
    QSignalSpy selected(map, &MapView::trackWaypointSelected);
    tap(center);
    QTRY_COMPARE(selected.size(), 1);
    QCOMPARE(selected.first().at(0).toString(), trackName);
    QCOMPARE(selected.first().at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Bridge"));

    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QTRY_VERIFY(panel && panel->isVisible());
    QCOMPARE(sceneItem(panel, QStringLiteral("placeName"))->property("text").toString(),
             QStringLiteral("Bridge"));
    QCOMPARE(panel->property("waypointFile").toString(), trackName);
    QCOMPARE(panel->property("trackWaypoint").toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Bridge"));
    openPlaceActions(window, touch);
    if (QTest::currentTestFailed())
        return;
    auto *edit = sceneItem(window->contentItem(), QStringLiteral("saveWaypointAtPlace"));
    QVERIFY(edit && edit->isVisible() && edit->isEnabled());
    QCOMPARE(edit->property("text").toString(), QStringLiteral("Edit waypoint"));
    QVERIFY(QMetaObject::invokeMethod(panel, "dismiss"));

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
    QTRY_VERIFY(panel->isVisible());
    openPlaceActions(window, touch);
    if (QTest::currentTestFailed())
        return;
    edit = sceneItem(window->contentItem(), QStringLiteral("saveWaypointAtPlace"));
    QVERIFY(edit && edit->isVisible() && edit->isEnabled());
    window->grabWindow();
    edit = sceneItem(window->contentItem(), QStringLiteral("saveWaypointAtPlace"));
    QVERIFY(edit && edit->isVisible() && edit->isEnabled());
    tap(sceneCenter(edit));
    auto *name = sceneItem(window->contentItem(), QStringLiteral("trackWaypointName"));
    QTRY_VERIFY(name && name->isVisible());
    QCOMPARE(name->property("text").toString(), QStringLiteral("Draft bridge"));
    saveScreenshot(window, QStringLiteral("phone-edit-waypoint-pin.png"));
    tap(sceneCenter(name));
    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    for (const char key : QByteArray("edited bridge"))
        QTest::keyClick(window, key);
    auto *category = sceneItem(window->contentItem(), QStringLiteral("trackWaypointCategory"));
    QVERIFY(category && category->isVisible());
    revealControl(category);
    tap(sceneCenter(category));
    for (const char key : QByteArray("hike"))
        QTest::keyClick(window, key);
    auto *save = sceneItem(window->contentItem(), QStringLiteral("saveTrackWaypoint"));
    QVERIFY(save && save->isVisible());
    auto *color = sceneItem(window->contentItem(), QStringLiteral("trackWaypointColor"));
    QVERIFY(color);
    QVERIFY(color->setProperty("text", QStringLiteral("invalid-color")));
    tap(sceneCenter(save));
    auto *error = sceneItem(window->contentItem(), QStringLiteral("trackWaypointError"));
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), recorder.error());
    QVERIFY(color->setProperty("text", QString()));
    tap(sceneCenter(save));
    QTRY_COMPARE(recorder.waypoints().first().toMap().value(QStringLiteral("name")).toString(),
                 QStringLiteral("edited bridge"));
}

void MapViewTest::hidesAndRestoresTrackWaypointInRenderedFrame()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(writeFixture(directory.filePath(trackName), source));
    Tracks tracks(directory.path());
    const int row = tracks.rowForFile(trackName);
    QVERIFY(row >= 0);
    QVERIFY(tracks.setShown(row, true));

    WaypointWindow fixture(tracks, directory.path());
    fixture.open();
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    const QPointF bridge(24.159, 56.926);
    fixture.restore(bridge);
    if (QTest::currentTestFailed())
        return;

    const auto waypointRendered = [window](bool visible) {
        const QImage frame = mapImage(window);
        return hasMapDetail(frame) && (waypointColorPixelCount(frame) >= 10) == visible;
    };
    window->update();
    QTRY_VERIFY_WITH_TIMEOUT(waypointRendered(true), 10000);
    saveScreenshot(window, QStringLiteral("phone-track-waypoint-visible.png"));

    QVERIFY(tracks.setWaypointGroupVisible(trackName, QStringLiteral("Walk"), false));
    QTRY_VERIFY_WITH_TIMEOUT(waypointRendered(false), 10000);
    saveScreenshot(window, QStringLiteral("phone-track-waypoint-hidden.png"));

    QVERIFY(tracks.setWaypointGroupVisible(trackName, QStringLiteral("Walk"), true));
    QTRY_VERIFY_WITH_TIMEOUT(waypointRendered(true), 10000);
    saveScreenshot(window, QStringLiteral("phone-track-waypoint-restored.png"));
}
