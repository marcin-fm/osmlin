#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "backup/PlaceBackup.h"
#include "tracks/TrackList.h"
#include "tracks/TrackFilters.h"
#include "tracks/AndroidTrackFilters.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QAccessible>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

#include <OsmAndCore/ObfsCollection.h>
#include <limits>

using namespace MapViewTestSupport;

void MapViewTest::organizesSmartFolderTracks()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath("tracks");
    Tracks tracks(root);
    const auto river = directory.filePath("River.gpx");
    const auto coast = directory.filePath("Coast.gpx");
    QVERIFY(writeFile(river, R"(<gpx xmlns:osmand="https://osmand.net">
        <metadata><time>2024-06-02T12:00:00Z</time><extensions><osmand:activity>hiking</osmand:activity></extensions></metadata>
        <trk><trkseg><trkpt lat="56" lon="24"><ele>120</ele><time>2024-06-02T12:00:00Z</time></trkpt>
        <trkpt lat="56" lon="24.03"><ele>200</ele><time>2024-06-02T12:02:00Z</time></trkpt></trkseg></trk></gpx>)"));
    QVERIFY(writeFile(coast, R"(<gpx><metadata><time>2023-08-03T12:00:00Z</time></metadata>
        <wpt lat="56" lon="24"><name>Coast</name></wpt></gpx>)"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(river)));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(coast)));
    auto *folders = tracks.smartFolders();
    QVERIFY(folders->save({}, "Outdoors", {}));
    QVERIFY(!folders->setOrganization("Missing", "ACTIVITY", 0));
    QVERIFY(!folders->setOrganization("Outdoors", "LENGTH", 0));
    QVERIFY(!folders->setOrganization("Outdoors", "DURATION", -1));
    QVERIFY(!folders->setOrganization("Outdoors", "NOT_A_TYPE", 1));
    QVERIFY(folders->organization("Outdoors").isEmpty());

    TrackList list;
    list.setTracks(&tracks);
    list.setSearching(true);
    QAbstractItemModelTester tester(&list, QAbstractItemModelTester::FailureReportingMode::QtTest);
    list.setOrganization({{"type", "ACTIVITY"}});
    QCOMPARE(list.groups().size(), 2);
    QCOMPARE(list.groups().first().toMap().value("key").toString(), QStringLiteral("hiking"));
    list.setGroup("hiking");
    QCOMPARE(list.fileNames(), QStringList{"River.gpx"});
    list.setGroup({});
    list.setOrganization({{"type", "MONTH_AND_YEAR"}});
    QCOMPARE(list.groups().last().toMap().value("key").toString(), QStringLiteral("2024-06-01"));
    list.setOrganization({{"type", "YEAR_OF_CREATION"}});
    QCOMPARE(list.groups().first().toMap().value("key").toString(), QStringLiteral("2023-01-01"));
    list.setOrganization({{"type", "DURATION"}, {"stepSize", 60000}});
    QCOMPARE(list.groups().last().toMap().value("key").toString(), QStringLiteral("120000"));
    list.setOrganization({{"type", "MAX_ALTITUDE"}, {"stepSize", 100}});
    QCOMPARE(list.groups().first().toMap().value("key").toString(), QStringLiteral("-100"));
    QCOMPARE(list.groups().last().toMap().value("key").toString(), QStringLiteral("200"));
    list.setOrganization({{"type", "LENGTH"}, {"stepSize", 1000}});
    QCOMPARE(list.groups().size(), 2);
    list.setCriteria({{"name", "River"}});
    QCOMPARE(list.groups().size(), 1);
    QCOMPARE(list.groups().first().toMap().value("key").toString(), QStringLiteral("1000"));
    list.setOrganization({{"type", "LENGTH"}, {"stepSize", 0}});
    QVERIFY(list.groups().isEmpty());
    QCOMPARE(list.fileNames(), QStringList{"River.gpx"});

    QVERIFY(folders->setOrganization("Outdoors", "LENGTH", 1500));
    QVERIFY(folders->save("Outdoors", "Outdoors", {{"visible", true}}));
    const QVariantMap expected{{"type", "LENGTH"}, {"stepSize", 1500.0}};
    Tracks restarted(root);
    QCOMPARE(restarted.smartFolders()->organization("Outdoors"), expected);
    Favorites favorites(directory.filePath("favorites.gpx"));
    PlaceBackup backup(favorites, restarted);
    const auto archive = QUrl::fromLocalFile(directory.filePath("places.osf"));
    QVERIFY2(backup.exportArchive(archive), qPrintable(backup.error()));
    Tracks restored(directory.filePath("restored"));
    PlaceBackup restore(favorites, restored);
    QVERIFY2(restore.importArchive(archive), qPrintable(restore.error()));
    QCOMPARE(restored.smartFolders()->organization("Outdoors"), expected);
    QVERIFY(restored.smartFolders()->setOrganization("Outdoors", {}, 0));
    QVERIFY(restored.smartFolders()->organization("Outdoors").isEmpty());
}

void MapViewTest::groupsTracksByMeasuredValues_data()
{
    QTest::addColumn<QString>("type");
    QTest::addColumn<double>("step");
    QTest::addColumn<QString>("measured");
    QTest::addColumn<QString>("absent");
    QTest::newRow("moving time") << QString("TIME_IN_MOTION") << 1000.0 << QString("10000") << QString("0");
    QTest::newRow("max speed") << QString("MAX_SPEED") << 1.0 << QString("4") << QString("0");
    QTest::newRow("average speed") << QString("AVG_SPEED") << 1.0 << QString("11") << QString("-1");
    QTest::newRow("average altitude") << QString("AVG_ALTITUDE") << 10.0 << QString("110") << QString("0");
    QTest::newRow("max sensor speed") << QString("SENSOR_SPEED_MAX") << 1.0 << QString("8") << QString("0");
    QTest::newRow("avg sensor speed") << QString("SENSOR_SPEED_AVG") << 1.0 << QString("6") << QString("-1");
    QTest::newRow("max heart rate") << QString("HEART_RATE_MAX") << 10.0 << QString("140") << QString("0");
    QTest::newRow("avg heart rate") << QString("HEART_RATE_AVG") << 10.0 << QString("130") << QString("-10");
    QTest::newRow("max cadence") << QString("CADENCE_MAX") << 10.0 << QString("90") << QString("0");
    QTest::newRow("avg cadence") << QString("CADENCE_AVG") << 10.0 << QString("80") << QString("-10");
    QTest::newRow("max power") << QString("POWER_MAX") << 10.0 << QString("200") << QString("0");
    QTest::newRow("avg power") << QString("POWER_AVG") << 10.0 << QString("170") << QString("-10");
    QTest::newRow("max temperature") << QString("TEMP_MAX") << 1.0 << QString("25") << QString("0");
    QTest::newRow("avg temperature") << QString("TEMP_AVG") << 1.0 << QString("13") << QString("-1");
}

void MapViewTest::groupsTracksByMeasuredValues()
{
    QFETCH(QString, type);
    QFETCH(double, step);
    QFETCH(QString, measured);
    QFETCH(QString, absent);
    using MapDownloadFixtures::writeFile;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath("tracks"));
    const auto recorded = directory.filePath("Recorded.gpx");
    const auto missing = directory.filePath("Missing.gpx");
    QVERIFY(writeFile(recorded, R"(<gpx xmlns:tp="http://www.garmin.com/xmlschemas/TrackPointExtension/v1"
        xmlns:osmand="https://osmand.net"><trk><trkseg>
        <trkpt lat="0" lon="0"><ele>100</ele><time>2024-06-02T12:00:00Z</time>
        <extensions><speed>3</speed><osmand:speed_sensor>4</osmand:speed_sensor>
        <tp:TrackPointExtension><tp:hr>120</tp:hr><tp:cadence>70</tp:cadence>
        <tp:atemp>20</tp:atemp><tp:wtemp>19</tp:wtemp></tp:TrackPointExtension>
        <osmand:power>150</osmand:power></extensions></trkpt>
        <trkpt lat="0" lon="0.001"><ele>130</ele><time>2024-06-02T12:00:10Z</time>
        <extensions><speed>4</speed><osmand:speed_sensor>8</osmand:speed_sensor>
        <tp:TrackPointExtension><tp:heartrate>140</tp:heartrate><tp:cad>90</tp:cad>
        <tp:atemp>22</tp:atemp><tp:wtemp>25</tp:wtemp></tp:TrackPointExtension>
        <osmand:power>200</osmand:power></extensions></trkpt>
        <trkpt lat="0" lon="0.001"><time>2024-06-02T12:00:20Z</time>
        <extensions><osmand:speed_sensor>broken</osmand:speed_sensor>
        <tp:TrackPointExtension><tp:hr>0</tp:hr><tp:cad>bad</tp:cad>
        <tp:atemp>-5</tp:atemp></tp:TrackPointExtension>
        <osmand:power>-2</osmand:power></extensions></trkpt>
        </trkseg></trk></gpx>)"));
    QVERIFY(writeFile(missing, R"(<gpx><wpt lat="0" lon="0"/></gpx>)"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(recorded)));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(missing)));
    QVERIFY(tracks.smartFolders()->save({}, "Training", {}));
    QVERIFY(!tracks.smartFolders()->setOrganization("Training", type, qInf()));
    QVERIFY(tracks.smartFolders()->setOrganization("Training", type, step));

    TrackList list;
    list.setTracks(&tracks);
    list.setSearching(true);
    list.setOrganization(tracks.smartFolders()->organization("Training"));
    QCOMPARE(list.groups().size(), 2);
    QCOMPARE(list.groups().first().toMap().value("key").toString(), absent);
    QCOMPARE(list.groups().last().toMap().value("key").toString(), measured);
    list.setGroup(measured);
    QCOMPARE(list.fileNames(), QStringList{"Recorded.gpx"});
    QVERIFY(list.groups().isEmpty());
    list.setGroup(absent);
    QCOMPARE(list.fileNames(), QStringList{"Missing.gpx"});
    if (type == "TEMP_AVG") {
        list.setGroup({});
        list.setOrganization({});
        // Android ignores non-positive samples and takes the warmer of air
        // and water for each point: (20 + 25) / 2.
        list.setCriteria({{"minTemperature", 22.5}, {"maxTemperature", 22.5}});
        QCOMPARE(list.fileNames(), QStringList{"Recorded.gpx"});
        list.setCriteria({{"minTemperature", 22.6}});
        QVERIFY(list.fileNames().isEmpty());
    }
}

void MapViewTest::groupsTracksByNearestCity()
{
    const auto path = qEnvironmentVariable("OSMLIN_TEST_MONACO");
    if (path.isEmpty())
        QSKIP("Set OSMLIN_TEST_MONACO to a standard Monaco OBF.");
    using MapDownloadFixtures::writeFile;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath("tracks"));
    const auto nearby = directory.filePath("Near.gpx");
    const auto remote = directory.filePath("Far.gpx");
    const auto marker = directory.filePath("Marker.gpx");
    QVERIFY(writeFile(nearby, R"(<gpx><trk><trkseg><trkpt lat="43.738" lon="7.419"/>
        <trkpt lat="43.739" lon="7.420"/></trkseg></trk></gpx>)"));
    QVERIFY(writeFile(remote, R"(<gpx><trk><trkseg><trkpt lat="43.738" lon="5.419"/>
        <trkpt lat="43.739" lon="5.420"/></trkseg></trk></gpx>)"));
    QVERIFY(writeFile(marker, R"(<gpx><wpt lat="43.738" lon="7.419"><name>Marker</name></wpt></gpx>)"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(nearby)));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(remote)));

    TrackList list;
    list.setTracks(&tracks);
    list.setSearching(true);
    list.setOrganization({{"type", "NEAREST_CITY"}});
    QAbstractItemModelTester tester(&list, QAbstractItemModelTester::FailureReportingMode::QtTest);
    QCOMPARE(list.groups().size(), 1);
    QCOMPARE(list.groups().constFirst().toMap().value("key").toString(), QStringLiteral("-"));

    auto collection = std::make_shared<OsmAnd::ObfsCollection>();
    collection->addFile(path);
    tracks.setMapCollection(collection);
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(marker)));
    QTRY_COMPARE(list.groups().size(), 2);
    list.setGroup(QStringLiteral("Monaco"));
    QCOMPARE(list.fileNames(), QStringList{"Near.gpx"});
    list.setGroup(QStringLiteral("-"));
    auto unknown = list.fileNames();
    unknown.sort();
    QCOMPARE(unknown, (QStringList{"Far.gpx", "Marker.gpx"}));

    tracks.setMapCollection({});
    list.setGroup(QStringLiteral("Monaco"));
    QVERIFY(list.fileNames().isEmpty());
    list.setGroup({});
    QCOMPARE(list.groups().size(), 1);
    QCOMPARE(list.groups().constFirst().toMap().value("count").toInt(), 3);

    // Replacing an index while a query is in flight must not publish the old city.
    tracks.setMapCollection(collection);
    tracks.setMapCollection(std::make_shared<OsmAnd::ObfsCollection>());
    list.setGroup(QStringLiteral("Monaco"));
    QTest::qWait(100);
    QVERIFY(list.fileNames().isEmpty());
    tracks.setMapCollection(collection);
    QTRY_COMPARE(list.fileNames(), QStringList{"Near.gpx"});
}

void MapViewTest::sortsSmartFolderGroups()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto writeTrack = [&](const QString &name, const QString &time) {
        return writeFile(directory.filePath(name + ".gpx"), QStringLiteral(
            R"(<gpx><metadata><time>%1</time></metadata><wpt lat="56" lon="24"/></gpx>)")
            .arg(time).toUtf8());
    };
    QVERIFY(writeTrack("Alpha", "2024-01-01T12:00:00Z"));
    QVERIFY(writeTrack("Beta", "2023-02-01T12:00:00Z"));
    QVERIFY(writeTrack("Zulu", "2024-03-01T12:00:00Z"));
    Tracks tracks(directory.path());
    auto *folders = tracks.smartFolders();
    QVERIFY(folders->save({}, "Outdoors", {}));
    QVERIFY(folders->save({}, "Other", {}));
    TrackList list;
    list.setTracks(&tracks);
    list.setSearching(true);
    list.setSmartFolder("Outdoors");
    list.setOrganization({{"type", "YEAR_OF_CREATION"}});
    QAbstractItemModelTester tester(&list, QAbstractItemModelTester::FailureReportingMode::QtTest);
    const auto groupKeys = [&] {
        QStringList result;
        for (const auto &group : list.groups())
            result.append(group.toMap().value("key").toString());
        return result;
    };
    QCOMPARE(list.sortOptions().size(), 2);
    QCOMPARE(list.sortMode(), Tracks::ValueAscending);
    QCOMPARE(groupKeys(), (QStringList{"2023-01-01", "2024-01-01"}));
    QVERIFY(!list.setSortMode(Tracks::NameDescending));
    QVERIFY(list.setSortMode(Tracks::ValueDescending));
    QCOMPARE(groupKeys(), (QStringList{"2024-01-01", "2023-01-01"}));
    QCOMPARE(tracks.sortMode(), Tracks::LastModified);

    list.setGroup("2024-01-01");
    QCOMPARE(list.sortOptions().size(), 11);
    QCOMPARE(list.sortMode(), Tracks::NameAscending);
    QVERIFY(list.setSortMode(Tracks::NameDescending));
    QCOMPARE(list.fileNames(), (QStringList{"Zulu.gpx", "Alpha.gpx"}));
    list.setGroup("2023-01-01");
    QCOMPARE(list.sortMode(), Tracks::NameAscending);
    list.setGroup({});
    QCOMPARE(list.sortMode(), Tracks::ValueDescending);

    list.setOrganization({{"type", "ACTIVITY"}});
    QCOMPARE(list.sortOptions().size(), 2);
    QCOMPARE(list.sortMode(), Tracks::NameAscending);
    QVERIFY(list.setSortMode(Tracks::NameDescending));
    list.setOrganization({});
    QCOMPARE(list.sortMode(), Tracks::NameAscending);
    QVERIFY(list.setSortMode(Tracks::LastModified));
    list.setSmartFolder("Other");
    QCOMPARE(list.sortMode(), Tracks::NameAscending);
    list.setOrganization({{"type", "MONTH_AND_YEAR"}});
    QCOMPARE(list.sortMode(), Tracks::ValueAscending);
    list.setSmartFolder("Outdoors");
    QCOMPARE(list.sortMode(), Tracks::ValueDescending);

    const auto settings = directory.filePath("smart-folders.json");
    QVERIFY(QFile::rename(settings, settings + ".saved"));
    QVERIFY(QDir().mkdir(settings));
    QVERIFY(!list.setSortMode(Tracks::ValueAscending));
    QVERIFY(!tracks.error().isEmpty());
    QCOMPARE(list.sortMode(), Tracks::ValueDescending);
    QVERIFY(QDir().rmdir(settings));
    QVERIFY(QFile::rename(settings + ".saved", settings));
    QVERIFY(folders->save("Outdoors", "Renamed", {}));

    Tracks reopened(directory.path());
    TrackList restored;
    restored.setTracks(&reopened);
    restored.setSmartFolder("Renamed");
    QCOMPARE(restored.sortMode(), Tracks::LastModified);
    restored.setOrganization({{"type", "ACTIVITY"}});
    QCOMPARE(restored.sortMode(), Tracks::NameDescending);
    restored.setOrganization({{"type", "YEAR_OF_CREATION"}});
    QCOMPARE(restored.sortMode(), Tracks::ValueDescending);
    restored.setGroup("2024-01-01");
    QCOMPARE(restored.sortMode(), Tracks::NameDescending);
    QVERIFY(reopened.smartFolders()->remove("Renamed"));
    QVERIFY(reopened.smartFolders()->save({}, "Renamed", {}));
    QCOMPARE(restored.sortMode(), Tracks::NameAscending);
}

void MapViewTest::opensNearestCityGroupWithTouch()
{
    const auto path = qEnvironmentVariable("OSMLIN_TEST_MONACO");
    if (path.isEmpty())
        QSKIP("Set OSMLIN_TEST_MONACO to a standard Monaco OBF.");
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath("tracks"));
    const auto source = directory.filePath("Harbor.gpx");
    QVERIFY(MapDownloadFixtures::writeFile(source, R"(<gpx><trk><trkseg><trkpt lat="43.738" lon="7.419"/>
        <trkpt lat="43.739" lon="7.420"/></trkseg></trk></gpx>)"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    QVERIFY(tracks.smartFolders()->save({}, "Outdoors", {}));
    QVERIFY(tracks.smartFolders()->setOrganization("Outdoors", "NEAREST_CITY", 0));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QList maps{QUrl::fromLocalFile(path)};
    map->restoreMaps(maps, {7.419, 43.738}, 16);
    QTRY_COMPARE(map->openedMaps(), maps);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("tracksAction")), "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) {
        auto *control = item(name);
        QVERIFY2(control && control->isVisible(), name);
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QTRY_VERIFY(item("smartTrackFolder-Outdoors"));
    tap("smartTrackFolder-Outdoors");
    QTRY_VERIFY(item("organizedTrackGroup-Monaco"));
    saveScreenshot(window, QStringLiteral("phone-smart-track-nearest-city.png"));
    tap("organizedTrackGroup-Monaco");
    QTRY_COMPARE(item("trackFiles")->property("count").toInt(), 1);
    QTRY_VERIFY(item("trackEntry"));
    QCOMPARE(item("trackEntry")->property("fileName").toString(), QStringLiteral("Harbor.gpx"));
}

void MapViewTest::positionsCompactSmartFolderSortSheet()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath("tracks"));
    QVERIFY(tracks.smartFolders()->save({}, "Outdoors", {}));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *tracksAction = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(tracksAction && QMetaObject::invokeMethod(tracksAction, "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("smartTrackFolder-Outdoors") && item("smartTrackFolder-Outdoors")->isVisible());
    auto *touch = QTest::createTouchDevice();
    const auto position = sceneCenter(item("smartTrackFolder-Outdoors"));
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    auto *page = item("tracksPage");
    QVERIFY(page);
    QTRY_COMPARE(page->property("smartFolder").toString(), QStringLiteral("Outdoors"));
    auto *sort = window->findChild<QObject *>(QStringLiteral("sortTracksAction"));
    QVERIFY(sort && QMetaObject::invokeMethod(sort, "trigger"));
    auto *sheet = window->findChild<QObject *>(QStringLiteral("trackSortDialog"));
    QVERIFY(sheet);
    QTRY_VERIFY(sheet->property("opened").toBool());
    QVERIFY(sheet->property("compact").toBool());
    auto *overlay = sheet->property("parent").value<QQuickItem *>();
    QVERIFY(overlay && overlay->width() > 0 && overlay->height() > 0);
    QVERIFY(sheet->property("height").toReal() > 0);
    QCOMPARE(sheet->property("width").toReal(), overlay->width());
    QVERIFY(qAbs(sheet->property("x").toReal()) < 1);
    QVERIFY(qAbs(sheet->property("y").toReal() + sheet->property("height").toReal()
                 - overlay->height()) < 1);
}

void MapViewTest::organizesSmartFolderWithTouch()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath("tracks"));
    const auto river = directory.filePath("River.gpx");
    const auto coast = directory.filePath("Coast.gpx");
    QVERIFY(writeFile(river, R"(<gpx><metadata><time>2024-06-01T12:00:00Z</time></metadata>
        <wpt lat="56" lon="24"><name>River</name></wpt></gpx>)"));
    QVERIFY(writeFile(coast, R"(<gpx><metadata><time>2023-06-01T12:00:00Z</time></metadata>
        <wpt lat="56" lon="24"><name>Coast</name></wpt></gpx>)"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(river)));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(coast)));
    QVERIFY(tracks.setShownFiles({}));
    auto *folders = tracks.smartFolders();
    QVERIFY(folders->save({}, "Outdoors", {}));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 1200}, {QStringLiteral("height"), 900},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("tracksAction")), "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) {
        auto *control = item(name);
        QVERIFY2(control && control->isVisible(), name);
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QTRY_VERIFY(item("smartTrackFolder-Outdoors"));
    tap("smartTrackFolder-Outdoors");
    auto *action = window->findChild<QObject *>(QStringLiteral("organizeTracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("organizeTrackFolderDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("trackOrganizationType"));
    QVERIFY(item("trackOrganizationType")->setProperty("currentIndex", 5));
    QTRY_VERIFY(item("trackOrganizationStep")->isVisible());
    QVERIFY(item("trackOrganizationStep")->setProperty("text", QStringLiteral("0")));
    tap("saveTrackOrganization");
    auto *error = item("trackOrganizationError");
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), folders->error());
    item("trackOrganizationType")->setProperty("currentIndex", 2);
    tap("saveTrackOrganization");
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(folders->organization("Outdoors").value("type").toString(), QStringLiteral("YEAR_OF_CREATION"));
    QTRY_VERIFY(item("organizedTrackGroup-2024-01-01"));
    QTRY_VERIFY(item("organizedTrackGroup-2023-01-01"));
    auto *sort = window->findChild<QObject *>(QStringLiteral("sortTracksAction"));
    QVERIFY(sort);
    QQuickItem *sortButton = nullptr;
    for (auto *control : window->findChildren<QQuickItem *>()) {
        if (control->isVisible() && control->property("action").value<QObject *>() == sort) {
            sortButton = control;
            break;
        }
    }
    QVERIFY(sortButton);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(sortButton));
    auto *sortDialog = window->findChild<QObject *>(QStringLiteral("trackSortDialog"));
    QVERIFY(sortDialog);
    QTRY_VERIFY(sortDialog->property("opened").toBool());
    QVERIFY(!item("trackSortOption3"));
    QTRY_VERIFY(item("trackSortOption11"));
    auto *keyboardOption = item("trackSortOption11");
    QVERIFY(keyboardOption);
    for (int i = 0; i < 24 && window->activeFocusItem() != keyboardOption; ++i)
        QTest::keyClick(window, Qt::Key_Tab);
    QCOMPARE(window->activeFocusItem(), keyboardOption);
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(!sortDialog->property("visible").toBool());
    QTRY_COMPARE(window->activeFocusItem(), sortButton);
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(sortDialog->property("opened").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!sortDialog->property("visible").toBool());
    QTRY_COMPARE(window->activeFocusItem(), sortButton);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(sortButton));
    QTRY_VERIFY(sortDialog->property("opened").toBool());
    auto *view = item("trackSortOptions");
    QVERIFY(view);
    auto *viewport = view->property("contentItem").value<QQuickItem *>();
    QVERIFY(viewport);
    auto *option = item("trackSortOption11");
    const auto position = option->mapToItem(viewport, QPointF(0, option->height() / 2));
    if (position.y() >= viewport->height()) {
        const auto scrollEnd = viewport->property("contentHeight").toReal() - viewport->height();
        QVERIFY(viewport->setProperty("contentY", scrollEnd));
    }
    QTRY_VERIFY(viewport->contains(option->mapToItem(
        viewport, QPointF(option->width() / 2, option->height() / 2))));
    QVERIFY(!window->grabWindow().isNull());
    saveScreenshot(window, QStringLiteral("phone-smart-track-sort.png"));
    tap("trackSortOption11");
    QTRY_VERIFY(!sortDialog->property("visible").toBool());
    QTRY_COMPARE(item("trackFiles")->property("groups").toList().value(0).toMap()
                     .value("key").toString(), QStringLiteral("2024-01-01"));
    QTRY_VERIFY(item("organizedTrackGroup-2024-01-01")
                && item("organizedTrackGroup-2023-01-01")
                && sceneCenter(item("organizedTrackGroup-2024-01-01")).y()
                       < sceneCenter(item("organizedTrackGroup-2023-01-01")).y());
    auto *selectAction = window->findChild<QObject *>(QStringLiteral("selectTracksAction"));
    QVERIFY(selectAction && QMetaObject::invokeMethod(selectAction, "trigger"));
    auto *groupCheck = item("selectOrganizedTrackGroup-2024-01-01");
    QTRY_VERIFY(groupCheck && groupCheck->isVisible());
    auto *accessibleGroup = QAccessible::queryAccessibleInterface(groupCheck);
    QVERIFY(accessibleGroup);
    QCOMPARE(accessibleGroup->role(), QAccessible::CheckBox);
    QCOMPARE(accessibleGroup->text(QAccessible::Name),
             QStringLiteral("Group: %1").arg(item("organizedTrackGroup-2024-01-01")->property("text").toString()));
    QVERIFY(!accessibleGroup->state().checked);
    tap("selectOrganizedTrackGroup-2024-01-01");
    QTRY_VERIFY(accessibleGroup->state().checked);
    tap("selectOrganizedTrackGroup-2024-01-01");
    QTRY_VERIFY(!accessibleGroup->state().checked);
    auto *backAction = window->findChild<QObject *>(QStringLiteral("backFromTracksAction"));
    QVERIFY(backAction && QMetaObject::invokeMethod(backAction, "trigger"));
    QTRY_VERIFY(!groupCheck->isVisible());
    saveScreenshot(window, QStringLiteral("phone-smart-track-groups.png"));
    tap("organizedTrackGroup-2024-01-01");
    QTRY_VERIFY(item("tracksPage")->property("organizedGroup").isValid()
                && !item("tracksPage")->property("organizedGroup").isNull());
    QTRY_COMPARE(item("trackFiles")->property("count").toInt(), 1);
    QTRY_VERIFY(item("trackEntry"));
    QCOMPARE(item("trackEntry")->property("fileName").toString(), QStringLiteral("River.gpx"));
    tap("showFilteredTracks");
    auto *visibility = window->findChild<QObject *>(QStringLiteral("trackVisibilityDialog"));
    QVERIFY(visibility);
    QTRY_VERIFY(visibility->property("opened").toBool());
    auto *folderTab = item("folderVisibilityTracksTab");
    QVERIFY(folderTab && folderTab->isVisible());
    auto *accessibleFolderTab = QAccessible::queryAccessibleInterface(folderTab);
    QVERIFY(accessibleFolderTab);
    QCOMPARE(accessibleFolderTab->role(), QAccessible::PageTab);
    const auto scopeTitle = visibility->property("scopeTitle").toString();
    QVERIFY(!scopeTitle.isEmpty());
    QCOMPARE(accessibleFolderTab->text(QAccessible::Name), QStringLiteral("Folder: %1").arg(scopeTitle));
    QCOMPARE(item("visibilityTrackList")->property("count").toInt(), 1);
    tap("applyTrackVisibility");
    QTRY_VERIFY(!visibility->property("visible").toBool());
    QCOMPARE(tracks.shownFiles(), QStringList{"River.gpx"});
    tap("closeTrackResults");
    QTRY_VERIFY(item("organizedTrackGroup-2024-01-01"));
}

void MapViewTest::smartFilterRangeTypes_data()
{
    QTest::addColumn<QString>("type");
    QTest::addColumn<QString>("minimum");
    QTest::addColumn<QString>("maximum");
    QTest::addColumn<QString>("metric");
    const struct { const char *type; const char *min; const char *max; const char *metric; } rows[] = {
        {"LENGTH", "minDistance", "maxDistance", "distance"},
        {"DURATION", "minDuration", "maxDuration", "duration"},
        {"MAX_ALTITUDE", "minAltitude", "maxAltitude", "altitude"},
        {"TIME_IN_MOTION", "minMovingTime", "maxMovingTime", "movingTime"},
        {"AVERAGE_SPEED", "minAverageSpeed", "maxAverageSpeed", "averageSpeed"},
        {"MAX_SPEED", "minMaximumSpeed", "maxMaximumSpeed", "maximumSpeed"},
        {"UPHILL", "minUphill", "maxUphill", "uphill"},
        {"DOWNHILL", "minDownhill", "maxDownhill", "downhill"},
        {"AVERAGE_ALTITUDE", "minAverageAltitude", "maxAverageAltitude", "averageAltitude"},
        {"AVERAGE_SENSOR_SPEED", "minSensorSpeed", "maxSensorSpeed", "avgSensorSpeed"},
        {"MAX_SENSOR_SPEED", "minPeakSensorSpeed", "maxPeakSensorSpeed", "maxSensorSpeed"},
        {"AVERAGE_SENSOR_HEART_RATE", "minHeartRate", "maxHeartRate", "avgHeartRate"},
        {"MAX_SENSOR_HEART_RATE", "minPeakHeartRate", "maxPeakHeartRate", "maxHeartRate"},
        {"AVERAGE_SENSOR_CADENCE", "minCadence", "maxCadence", "avgCadence"},
        {"MAX_SENSOR_CADENCE", "minPeakCadence", "maxPeakCadence", "maxCadence"},
        {"AVERAGE_SENSOR_BICYCLE_POWER", "minPower", "maxPower", "avgPower"},
        {"MAX_SENSOR_BICYCLE_POWER", "minPeakPower", "maxPeakPower", "maxPower"},
        {"AVERAGE_SENSOR_TEMPERATURE", "minTemperature", "maxTemperature", "avgTemperature"},
        {"MAX_SENSOR_TEMPERATURE", "minPeakTemperature", "maxPeakTemperature", "maxTemperature"},
    };
    for (const auto &row : rows)
        QTest::newRow(row.type) << QString::fromLatin1(row.type) << QString::fromLatin1(row.min)
                               << QString::fromLatin1(row.max) << QString::fromLatin1(row.metric);
}

void MapViewTest::smartFilterRangeTypes()
{
    QFETCH(QString, type);
    QFETCH(QString, minimum);
    QFETCH(QString, maximum);
    QFETCH(QString, metric);
    const QVariantMap values{{minimum, 10.0}, {maximum, 20.0}};
    const auto criteria = TrackFilters::normalize(values);
    QVERIFY(criteria);
    const auto encoded = AndroidTrackFilters::encode(*criteria);
    QCOMPARE(encoded.size(), 1);
    QCOMPARE(encoded.first().toObject().value("filterType").toString(), type);
    QCOMPARE(AndroidTrackFilters::decode(encoded), criteria);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("folders.json");
    SmartTrackFolders folders(path);
    QVERIFY(folders.save({}, "range", *criteria));
    SmartTrackFolders reopened(path);
    QCOMPARE(reopened.criteria("range"), *criteria);
    QVERIFY(reopened.save("range", "range", {{minimum, 15.0}}));
    SmartTrackFolders edited(path);
    QCOMPARE(edited.criteria("range"), (QVariantMap{{minimum, 15.0}}));
    TrackFilters::Track track;
    const auto setValue = [&](double value) {
        if (metric == "distance") track.distance = value;
        else if (metric == "duration") track.duration = value;
        else if (metric == "altitude") track.maximumAltitude = value;
        else track.metrics.insert(metric, value);
    };
    setValue(10);
    QVERIFY(TrackFilters::matches(*criteria, track));
    setValue(20);
    QVERIFY(TrackFilters::matches(*criteria, track));
    setValue(9);
    QVERIFY(!TrackFilters::matches(*criteria, track));
    setValue(21);
    QVERIFY(!TrackFilters::matches(*criteria, track));
    if (metric == "altitude") {
        track.hasMaximumAltitude = false;
        QVERIFY(!TrackFilters::matches(*criteria, track));
        const auto defaults = TrackFilters::normalize({{minimum, -100}, {maximum, -100}});
        QVERIFY(defaults);
        QVERIFY(TrackFilters::matches(*defaults, track));
    } else if (metric != "distance" && metric != "duration") {
        track.metrics.remove(metric);
        QVERIFY(!TrackFilters::matches(*criteria, track));
        const auto defaults = TrackFilters::normalize({{maximum, 0}});
        QVERIFY(defaults);
        QVERIFY(TrackFilters::matches(*defaults, track));
    }
    const auto lowerOnly = TrackFilters::normalize({{minimum, 10}});
    const auto upperOnly = TrackFilters::normalize({{maximum, 20}});
    QVERIFY(lowerOnly && upperOnly);
    QCOMPARE(AndroidTrackFilters::decode(AndroidTrackFilters::encode(*lowerOnly)), lowerOnly);
    QCOMPARE(AndroidTrackFilters::decode(AndroidTrackFilters::encode(*upperOnly)), upperOnly);
    if (metric == "altitude") track.hasMaximumAltitude = true;
    setValue(1000);
    QVERIFY(TrackFilters::matches(*lowerOnly, track));
    setValue(0);
    QVERIFY(TrackFilters::matches(*upperOnly, track));
}

void MapViewTest::smartFilterNonRangeTypes_data()
{
    QTest::addColumn<QString>("type");
    for (const char *type : {"NAME", "DATE_CREATION", "FOLDER", "CITY", "ACTIVITY", "COLOR", "WIDTH", "OTHER"})
        QTest::newRow(type) << QString::fromLatin1(type);
}

void MapViewTest::smartFilterNonRangeTypes()
{
    QFETCH(QString, type);
    TrackFilters::Track track;
    QVariantMap values;
    if (type == "NAME") { values = {{"name", "RIDE"}}; track.name = "Morning ride"; }
    else if (type == "DATE_CREATION") {
        values = {{"fromMillis", qint64(1000)}, {"toMillis", qint64(2000)}};
        track.hasCreationTime = true; track.creationTime = 1000;
    } else if (type == "FOLDER") {
        values = {{"folders", QStringList{"Trips", "Other"}}}; track.fileName = "Trips/sub/ride.gpx";
    } else if (type == "CITY") { values = {{"cities", QStringList{"Riga", "Paris"}}}; track.city = "Riga"; }
    else if (type == "ACTIVITY") { values = {{"activities", QStringList{"cycling", "walking"}}}; track.activity = "cycling"; }
    else if (type == "COLOR") { values = {{"colors", QStringList{"#FF0000", ""}}}; track.color = "#FF0000"; }
    else if (type == "WIDTH") { values = {{"widths", QStringList{"thin", "wide"}}}; track.width = "thin"; }
    else { values = {{"visible", true}, {"waypoints", true}, {"vehicleMetrics", true}};
        track.visible = track.hasWaypoints = track.hasVehicleMetrics = true; }
    const auto criteria = TrackFilters::normalize(values);
    QVERIFY(criteria);
    const auto encoded = AndroidTrackFilters::encode(*criteria);
    QCOMPARE(encoded.size(), 1);
    QCOMPARE(encoded.first().toObject().value("filterType").toString(), type);
    QCOMPARE(AndroidTrackFilters::decode(encoded), criteria);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("folders.json");
    SmartTrackFolders folders(path);
    QVERIFY(folders.save({}, "selection", *criteria));
    SmartTrackFolders reopened(path);
    QCOMPARE(reopened.criteria("selection"), *criteria);
    QVERIFY(TrackFilters::matches(*criteria, track));
    if (type == "NAME") track.name.clear();
    else if (type == "DATE_CREATION") {
        track.creationTime = 2000;
        QVERIFY(TrackFilters::matches(*criteria, track));
        track.creationTime = 2001;
    } else if (type == "FOLDER") track.fileName = "Different/ride.gpx";
    else if (type == "CITY") track.cityKnown = false;
    else if (type == "ACTIVITY") track.activity.clear();
    else if (type == "COLOR") track.color = "#00FF00";
    else if (type == "WIDTH") track.width.clear();
    else track.hasWaypoints = false;
    QVERIFY(!TrackFilters::matches(*criteria, track));
}

void MapViewTest::filtersTracksAndPersistsSmartFolders()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.filePath(QStringLiteral("tracks")));
    Tracks tracks(root.path());
    QVERIFY(tracks.createFolder({}, "Trips"));
    QVERIFY(tracks.createFolder("Trips", "Spring"));
    QVERIFY(tracks.createFolder({}, "Trips archive"));
    const auto source = directory.filePath(QStringLiteral("Morning.gpx"));
    QVERIFY(writeFile(source, QByteArrayLiteral(
        "<gpx version=\"1.1\"><metadata><time>2026-03-09T12:00:00Z</time></metadata>"
        "<wpt lat=\"56\" lon=\"24\"><name>Bridge</name></wpt><trk><trkseg>"
        "<trkpt lat=\"56\" lon=\"24\"><ele>20</ele><time>2026-03-09T12:00:00Z</time></trkpt>"
        "<trkpt lat=\"56\" lon=\"24.03\"><ele>100</ele><time>2026-03-09T12:02:00Z</time></trkpt>"
        "</trkseg></trk></gpx>")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source), "Trips/Spring"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source), "Trips archive"));
    const auto waypointFile = directory.filePath(QStringLiteral("Morning points.gpx"));
    QVERIFY(writeFile(waypointFile, waypointGroupGpx));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(waypointFile), "Trips"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(waypointFile)));
    const auto coldFile = directory.filePath(QStringLiteral("Cold.gpx"));
    QVERIFY(writeFile(coldFile, R"(<gpx xmlns:osmand="https://osmand.net"><trk><trkseg>
        <trkpt lat="56" lon="24"><extensions><osmand:atemp>-2</osmand:atemp><osmand:hr>120</osmand:hr><osmand:vm_espeed>900</osmand:vm_espeed></extensions></trkpt>
        <trkpt lat="56" lon="24.01"><extensions><osmand:atemp>0</osmand:atemp><osmand:hr>160</osmand:hr></extensions></trkpt>
        </trkseg></trk></gpx>)"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(coldFile), "Trips"));
    TrackList list;
    list.setTracks(&tracks);
    QAbstractItemModelTester tester(&list, QAbstractItemModelTester::FailureReportingMode::QtTest);
    QCOMPARE(list.rowCount(), 1);
    list.setSearching(true);
    QCOMPARE(list.rowCount(), 5);
    list.setCriteria({{"minTemperature", -1}, {"maxTemperature", -1}, {"vehicleMetrics", true}});
    QCOMPARE(list.fileNames(), QStringList{"Trips/Cold.gpx"});
    list.setCriteria({{"minHeartRate", 140}, {"maxHeartRate", 140},
                      {"minPeakHeartRate", 160}, {"vehicleMetrics", true}});
    QCOMPARE(list.fileNames(), QStringList{"Trips/Cold.gpx"});
    list.setCriteria({{"minHeartRate", 140}, {"maxPeakHeartRate", 159}});
    QVERIFY(list.fileNames().isEmpty());
    list.setCriteria({{"maxPeakHeartRate", 0}});
    QCOMPARE(list.rowCount(), 4);
    list.setCriteria({{"name", " MORNING "}, {"folder", "Trips"}});
    QCOMPARE(list.rowCount(), 3); // Android FolderTrackFilter uses a raw directory prefix.
    list.setCriteria({{"folder", ""}});
    QCOMPARE(list.rowCount(), 5);

    const QVariantMap criteria{
        {"name", "  morning "}, {"folder", "Trips/Spring"}, {"from", "2026-03-09"}, {"to", "2026-03-09"},
        {"minDistance", 1500}, {"maxDistance", 2500}, {"minDuration", 120}, {"maxDuration", 120},
        {"minAltitude", 100}, {"maxAltitude", 100}, {"visible", true}, {"waypoints", true}};
    list.setCriteria(criteria);
    const auto nameRole = list.roleNames().key("fileName");
    QCOMPARE(list.rowCount(), 1);
    QCOMPARE(list.data(list.index(0, 0), nameRole).toString(), QStringLiteral("Trips/Spring/Morning.gpx"));
    const int row = tracks.rowForFile(QStringLiteral("Trips/Spring/Morning.gpx"));
    QVERIFY(row >= 0);
    tracks.setShown(row, false);
    QCOMPARE(list.rowCount(), 0);
    tracks.setShown(row, true);
    QCOMPARE(list.rowCount(), 1);
    list.setCriteria({{"maxAltitude", 100}});
    QCOMPARE(list.rowCount(), 5);
    list.setCriteria({{"maxDuration", 0}, {"maxAltitude", -100}, {"maxDistance", 0}});
    QCOMPARE(list.rowCount(), 2);
    list.setCriteria({{"minDistance", 30}, {"maxDistance", 25}});
    QVERIFY(!list.validCriteria());
    QCOMPARE(list.rowCount(), 0);
    QVERIFY(!list.checkCriteria({{"from", "2026-02-29"}}));
    QVERIFY(!list.checkCriteria({{"minDistance", -25}}));
    QVERIFY(!list.checkCriteria({{"minDistance", std::numeric_limits<double>::quiet_NaN()}}));
    QVERIFY(!list.checkCriteria({{"minMovingTime", -1}}));
    QVERIFY(!list.checkCriteria({{"minAverageSpeed", 4}, {"maxAverageSpeed", 3}}));
    const QVariantMap metricCriteria{{"minMovingTime", 10}, {"maxMovingTime", 90},
                                    {"minAverageSpeed", 2}, {"maxMaximumSpeed", 12},
                                    {"minUphill", 5}, {"maxDownhill", 100},
                                    {"minAverageAltitude", -20}};
    const auto normalizedMetrics = TrackFilters::normalize(metricCriteria);
    QVERIFY(normalizedMetrics.has_value());
    const auto encodedMetrics = AndroidTrackFilters::encode(*normalizedMetrics);
    const auto decodedMetrics = AndroidTrackFilters::decode(encodedMetrics);
    QVERIFY(decodedMetrics.has_value());
    QCOMPARE(*decodedMetrics, *normalizedMetrics);
    const QJsonArray partialDate{QJsonObject{{"filterType", "DATE_CREATION"},
        {"valueFrom", qint64(1388586638305)}, {"valueTo", qint64(1420036231189)}}};
    const auto partial = AndroidTrackFilters::decode(partialDate);
    QVERIFY(partial);
    QCOMPARE(AndroidTrackFilters::encode(*partial), partialDate);
    TrackFilters::Track dated;
    dated.creationTime = 1388586638305;
    QVERIFY(!TrackFilters::matches(*partial, dated));
    dated.hasCreationTime = true;
    QVERIFY(TrackFilters::matches(*partial, dated));
    --dated.creationTime;
    QVERIFY(!TrackFilters::matches(*partial, dated));
    dated.creationTime = 1420036231189;
    QVERIFY(TrackFilters::matches(*partial, dated));
    ++dated.creationTime;
    QVERIFY(!TrackFilters::matches(*partial, dated));
    QVERIFY(!TrackFilters::normalize({{"fromMillis", 2}, {"toMillis", 1}}));
    QVERIFY(!TrackFilters::normalize({{"fromMillis", 1.5}}));
    TrackFilters::Track metricTrack;
    metricTrack.metrics = {{"movingTime", 30}, {"averageSpeed", 3}, {"maximumSpeed", 10},
                           {"uphill", 7}, {"downhill", 50}, {"averageAltitude", 0}};
    QVERIFY(TrackFilters::matches(*normalizedMetrics, metricTrack));
    metricTrack.metrics.remove("uphill");
    QVERIFY(!TrackFilters::matches(*normalizedMetrics, metricTrack));
    metricTrack.metrics.insert("uphill", 7);
    metricTrack.metrics.insert("averageSpeed", 1);
    QVERIFY(!TrackFilters::matches(*normalizedMetrics, metricTrack));
    QVERIFY(!list.checkCriteria({{"folder", "../trips"}}));
    const QVariantMap multiFolders{{"folders", QStringList{"Trips", "Missing", ""}}, {"name", "morning"}};
    const auto normalizedFolders = TrackFilters::normalize(multiFolders);
    QVERIFY(normalizedFolders.has_value());
    QCOMPARE(AndroidTrackFilters::decode(AndroidTrackFilters::encode(*normalizedFolders)), normalizedFolders);
    list.setCriteria(*normalizedFolders);
    QCOMPARE(list.rowCount(), 4);
    QVERIFY(!list.checkCriteria({{"folders", QStringList{"Trips", "../bad"}}}));
    QVERIFY(!list.checkCriteria({{"folder", "Trips"}, {"folders", QStringList{"Other"}}}));
    const QJsonArray legacyFolders{QJsonObject{{"filterType", "FOLDER"},
                                               {"selectedFolders", QJsonArray{"Trips", "Missing"}}}};
    const auto legacyDecoded = AndroidTrackFilters::decode(legacyFolders);
    QVERIFY(legacyDecoded.has_value());
    QCOMPARE(legacyDecoded->value("folders").toStringList(), (QStringList{"Trips", "Missing"}));
    for (const auto &entry : {qMakePair("CITY", "selectedCities"), qMakePair("COLOR", "selectedColors"),
                              qMakePair("WIDTH", "selectedWidths")}) {
        const QJsonArray old{QJsonObject{{"filterType", entry.first}, {entry.second, QJsonArray{"one", "two"}}}};
        const auto decoded = AndroidTrackFilters::decode(old);
        QVERIFY(decoded);
        QCOMPARE(AndroidTrackFilters::decode(AndroidTrackFilters::encode(*decoded)), decoded);
    }
    const auto crossAlias = AndroidTrackFilters::decode(QJsonArray{QJsonObject{
        {"filterType", "ACTIVITY"}, {"selectedWidths", QJsonArray{"hiking"}}}});
    QVERIFY(crossAlias);
    QCOMPARE(crossAlias->value("activities").toStringList(), (QStringList{"hiking"}));
    const QJsonArray legacyOther{QJsonObject{{"filterType", "OTHER"}, {"isVisibleOnMap", true},
                                              {"hasWaypoints", true}, {"hasVM", false}}};
    const auto legacyFlags = AndroidTrackFilters::decode(legacyOther);
    QVERIFY(legacyFlags);
    QCOMPARE(*legacyFlags, (QVariantMap{{"visible", true}, {"waypoints", true}}));
    QCOMPARE(AndroidTrackFilters::decode(AndroidTrackFilters::encode(*legacyFlags)), legacyFlags);
    QVERIFY(!AndroidTrackFilters::decode(QJsonArray{QJsonObject{{"filterType", "OTHER"},
                                                                {"hasVM", "true"}}}));
    const auto modernFlags = AndroidTrackFilters::decode(QJsonArray{QJsonObject{
        {"filterType", "OTHER"}, {"selectedParams", QJsonArray{}}, {"hasVM", true}}});
    QVERIFY(modernFlags);
    QVERIFY(modernFlags->isEmpty());
    {
        const auto legacyStore = directory.filePath("legacy-smart-folders.json");
        const QJsonObject oldFolder{{"folderName", "Legacy"}, {"filters", legacyOther}};
        QVERIFY(writeFile(legacyStore, QJsonDocument(QJsonObject{
            {"Legacy", QJsonObject{{"android", oldFolder}, {"criteria", QJsonValue::Null}}}}).toJson()));
        SmartTrackFolders legacy(legacyStore);
        QCOMPARE(legacy.criteria("Legacy"), *legacyFlags);
        QVERIFY(legacy.save("Legacy", "Legacy", {{"visible", true}, {"vehicleMetrics", true}}));
        SmartTrackFolders reopenedLegacy(legacyStore);
        QCOMPARE(reopenedLegacy.criteria("Legacy"),
                 (QVariantMap{{"visible", true}, {"vehicleMetrics", true}}));
        QFile savedFile(legacyStore);
        QVERIFY(savedFile.open(QIODevice::ReadOnly));
        const auto savedFlags = QJsonDocument::fromJson(savedFile.readAll()).object().value("Legacy").toObject()
                                    .value("android").toObject().value("filters").toArray().first().toObject();
        QVERIFY(!savedFlags.contains("hasWaypoints"));
        QVERIFY(!savedFlags.contains("isVisibleOnMap"));
    }
    const QVariantMap sensorCriteria{{"activities", QStringList{"cycling", "unlisted"}},
                                    {"minSensorSpeed", 1.5}, {"maxHeartRate", 160},
                                    {"minPeakPower", 200}, {"minTemperature", -10}};
    const auto normalizedSensors = TrackFilters::normalize(sensorCriteria);
    QVERIFY(normalizedSensors);
    QCOMPARE(AndroidTrackFilters::decode(AndroidTrackFilters::encode(*normalizedSensors)), normalizedSensors);
    QVERIFY(!TrackFilters::normalize({{"minPeakPower", 20}, {"maxPeakPower", 10}}));
    TrackFilters::Track sensorTrack;
    sensorTrack.activity = "cycling";
    sensorTrack.metrics = {{"avgSensorSpeed", 2}, {"avgHeartRate", 140},
                           {"maxPower", 250}, {"avgTemperature", 5}};
    QVERIFY(TrackFilters::matches(*normalizedSensors, sensorTrack));
    sensorTrack.metrics.remove("avgHeartRate");
    QVERIFY(TrackFilters::matches(*normalizedSensors, sensorTrack));
    const QVariantMap extraCriteria{{"cities", QStringList{"Riga", "stale"}},
                                    {"colors", QStringList{"#FF0000", ""}},
                                    {"widths", QStringList{"thin"}}, {"vehicleMetrics", true}};
    const auto normalizedExtra = TrackFilters::normalize(extraCriteria);
    QVERIFY(normalizedExtra);
    QCOMPARE(AndroidTrackFilters::decode(AndroidTrackFilters::encode(*normalizedExtra)), normalizedExtra);
    // List alternatives are OR; independent Android filter types and OTHER flags are AND.
    TrackFilters::Track combined;
    combined.name = "Morning ride";
    combined.fileName = "Trips/Spring/ride.gpx";
    combined.activity = "cycling";
    combined.city = "Riga";
    combined.color = "red";
    combined.width = "thin";
    combined.visible = combined.hasWaypoints = combined.hasVehicleMetrics = true;
    combined.date = QDate(2026, 3, 9);
    combined.metrics.insert("avgPower", 100);
    const QVariantMap all{{"name", "RIDE"}, {"folders", QStringList{"Other", "Trips"}},
        {"activities", QStringList{"walking", "cycling"}}, {"cities", QStringList{"Riga", "Paris"}},
        {"colors", QStringList{"blue", "red"}}, {"widths", QStringList{"thin", "wide"}},
        {"visible", true}, {"waypoints", true}, {"vehicleMetrics", true},
        {"from", "2026-03-09"}, {"to", "2026-03-09"}, {"minPower", 100}, {"maxPower", 100}};
    const auto combinedCriteria = TrackFilters::normalize(all);
    QVERIFY(combinedCriteria);
    QCOMPARE(AndroidTrackFilters::decode(AndroidTrackFilters::encode(*combinedCriteria)), combinedCriteria);
    QVERIFY(TrackFilters::matches(*combinedCriteria, combined));
    const auto rejects = [&](const TrackFilters::Track &candidate) {
        return !TrackFilters::matches(*combinedCriteria, candidate);
    };
    auto changedTrack = combined;
    changedTrack.name = "walk";
    QVERIFY(rejects(changedTrack));
    changedTrack = combined; changedTrack.fileName = "Elsewhere/ride.gpx";
    QVERIFY(rejects(changedTrack));
    changedTrack = combined; changedTrack.activity = "running";
    QVERIFY(rejects(changedTrack));
    changedTrack = combined; changedTrack.cityKnown = false;
    QVERIFY(rejects(changedTrack));
    changedTrack = combined; changedTrack.color = "green";
    QVERIFY(rejects(changedTrack));
    changedTrack = combined; changedTrack.width = "medium";
    QVERIFY(rejects(changedTrack));
    changedTrack = combined; changedTrack.visible = false;
    QVERIFY(rejects(changedTrack));
    changedTrack = combined; changedTrack.hasWaypoints = false;
    QVERIFY(rejects(changedTrack));
    changedTrack = combined; changedTrack.hasVehicleMetrics = false;
    QVERIFY(rejects(changedTrack));
    changedTrack = combined; changedTrack.date = QDate();
    QVERIFY(rejects(changedTrack));
    changedTrack = combined; changedTrack.metrics.clear();
    QVERIFY(rejects(changedTrack));
    TrackFilters::Track extraTrack;
    extraTrack.city = "Riga";
    extraTrack.color = "#FF0000";
    extraTrack.width = "thin";
    extraTrack.hasVehicleMetrics = true;
    QVERIFY(TrackFilters::matches(*normalizedExtra, extraTrack));
    extraTrack.cityKnown = false;
    QVERIFY(!TrackFilters::matches(*normalizedExtra, extraTrack));
    extraTrack.cityKnown = true;
    extraTrack.hasVehicleMetrics = false;
    QVERIFY(!TrackFilters::matches(*normalizedExtra, extraTrack));
    sensorTrack.metrics.insert("avgHeartRate", 140);
    sensorTrack.activity = "walking";
    QVERIFY(!TrackFilters::matches(*normalizedSensors, sensorTrack));
    QVERIFY(list.checkCriteria({{"minAltitude", -25}}));
    list.setSearching(false);
    QCOMPARE(list.rowCount(), 1);

    auto *folders = tracks.smartFolders();
    const auto store = root.filePath(QStringLiteral("smart-folders.json"));
    QSignalSpy changed(folders, &SmartTrackFolders::changed);
    QVERIFY(!folders->save({}, " ", criteria));
    QVERIFY(!folders->save({}, "Invalid", {{"from", "2026-06-02"}, {"to", "2026-06-01"}}));
    QVERIFY(QDir().mkdir(store));
    QVERIFY(!folders->save({}, "Walks", criteria));
    QVERIFY(folders->names().isEmpty());
    QCOMPARE(changed.count(), 0);
    QVERIFY(QDir().rmdir(store));
    QVERIFY(folders->save({}, " Walks ", criteria));
    QVERIFY(folders->save({}, "Evenings", {}));
    QVERIFY(folders->save({}, "Metric ranges", metricCriteria));
    QVERIFY(folders->save({}, "Multiple folders", multiFolders));
    QVERIFY(folders->save({}, "Sensor activity", sensorCriteria));
    QVERIFY(folders->save({}, "Extra", extraCriteria));
    QVERIFY(folders->save({}, "Combined", *combinedCriteria));
    Favorites backupFavorites(directory.filePath("favorites.gpx"));
    PlaceBackup backup(backupFavorites, tracks);
    const auto archive = QUrl::fromLocalFile(directory.filePath("smart-filters.osf"));
    QVERIFY2(backup.exportArchive(archive), qPrintable(backup.error()));
    Tracks restoredTracks(directory.filePath("restored-tracks"));
    PlaceBackup restore(backupFavorites, restoredTracks);
    QVERIFY2(restore.importArchive(archive), qPrintable(restore.error()));
    QCOMPARE(restoredTracks.smartFolders()->criteria("Extra"), *normalizedExtra);
    QCOMPARE(restoredTracks.smartFolders()->criteria("Sensor activity"), *normalizedSensors);
    QCOMPARE(restoredTracks.smartFolders()->criteria("Combined"), *combinedCriteria);
    QVERIFY(TrackFilters::matches(restoredTracks.smartFolders()->criteria("Combined"), combined));
    QVERIFY(!folders->save("Walks", "Evenings", criteria));
    QVERIFY(!folders->save("Missing", "New", criteria));
    QVERIFY(folders->save("Walks", "Weekend", criteria));
    QCOMPARE(folders->names(), (QStringList{"Combined", "Evenings", "Extra", "Metric ranges", "Multiple folders", "Sensor activity", "Weekend"}));
    QCOMPARE(changed.count(), 8);
    {
        Tracks reopened(root.path());
        QCOMPARE(reopened.smartFolders()->names(), folders->names());
        QCOMPARE(reopened.smartFolders()->criteria("Metric ranges"), *normalizedMetrics);
        QCOMPARE(reopened.smartFolders()->criteria("Multiple folders"), *normalizedFolders);
        QCOMPARE(reopened.smartFolders()->criteria("Sensor activity"), *normalizedSensors);
        QCOMPARE(reopened.smartFolders()->criteria("Extra"), *normalizedExtra);
        const auto reopenedFilter = reopened.smartFolders()->criteria("Weekend");
        QCOMPARE(reopenedFilter.value("name").toString(), QStringLiteral("morning"));
        list.setSearching(true);
        list.setCriteria(reopenedFilter);
        QCOMPARE(list.rowCount(), 1);
    }
    QVERIFY(tracks.removeTrack(row));
    QCOMPARE(list.rowCount(), 0);
    QVERIFY(folders->remove("Weekend"));
    QVERIFY(!folders->remove("Weekend"));
    QCOMPARE(folders->names(), (QStringList{"Combined", "Evenings", "Extra", "Metric ranges", "Multiple folders", "Sensor activity"}));
    QCOMPARE(tracks.rowCount(), 4);

    const QByteArray malformed = QByteArrayLiteral("{\"broken\":{\"minAltitude\":\"x\"}}");
    QVERIFY(writeFile(store, malformed));
    Tracks unreadable(root.path());
    QVERIFY(!unreadable.smartFolders()->error().isEmpty());
    QVERIFY(!unreadable.smartFolders()->save({}, "Do not replace", {}));
    QFile preserved(store);
    QVERIFY(preserved.open(QIODevice::ReadOnly));
    QCOMPARE(preserved.readAll(), malformed);
}

void MapViewTest::managesSmartTrackFoldersWithTouch()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto river = directory.filePath(QStringLiteral("River.gpx"));
    const auto coast = directory.filePath(QStringLiteral("Coast.gpx"));
    QVERIFY(writeFile(river, waypointGroupGpx));
    QVERIFY(writeFile(coast, waypointGroupGpx));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(river)));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(coast)));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 480}, {QStringLiteral("height"), 853},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (window)
        window->showFullScreen();
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("tracksAction")), "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) {
        auto *control = item(name);
        QVERIFY2(control && control->isVisible(), name);
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QTRY_VERIFY(item("filterTracks") && item("filterTracks")->isVisible());
    waitForLayers(window);
    tap("filterTracks");
    auto *dialog = window->findChild<QObject *>(QStringLiteral("trackFilterDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *folder = item("filterFolder-");
    QTRY_VERIFY(folder && folder->isVisible());
    auto *accessibleFolder = QAccessible::queryAccessibleInterface(folder);
    QVERIFY(accessibleFolder);
    QCOMPARE(accessibleFolder->role(), QAccessible::CheckBox);
    QCOMPARE(accessibleFolder->text(QAccessible::Name), QStringLiteral("Track folder: All folders"));
    QVERIFY(!accessibleFolder->state().checked);
    tap("filterFolder-");
    QTRY_VERIFY(accessibleFolder->state().checked);
    tap("filterFolder-");
    QTRY_VERIFY(!accessibleFolder->state().checked);
    for (const auto &[name, expected] : {
             std::pair{"filter-cities-", "Nearest city: Not specified"},
             std::pair{"filter-colors-", "Color: Not specified"},
             std::pair{"filter-widths-", "Width: Not specified"}}) {
        auto *control = item(name);
        QVERIFY2(control, name);
        auto *accessible = QAccessible::queryAccessibleInterface(control);
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name), QString::fromLatin1(expected));
        QCOMPARE(accessible->role(), QAccessible::CheckBox);
    }
    for (const auto &[name, expected] : {
             std::pair{"filterTrackFromDate", "From date (YYYY-MM-DD)"},
             std::pair{"filterTrackToDate", "To date (YYYY-MM-DD)"},
             std::pair{"filterTrackMinDistance", "Minimum distance (km)"},
             std::pair{"filterTrackMaxDistance", "Maximum distance (km)"},
             std::pair{"filterTrackMinDuration", "Minimum duration (min)"},
             std::pair{"filterTrackMaxDuration", "Maximum duration (min)"},
             std::pair{"filterTrackMinAltitude", "Lower bound for maximum altitude (m)"},
             std::pair{"filterTrackMaxAltitude", "Upper bound for maximum altitude (m)"},
             std::pair{"filterMinimumMovingTime", "Minimum Time in motion (min)"},
             std::pair{"filterMaximumMovingTime", "Maximum Time in motion (min)"},
             std::pair{"filterMinimumHeartRate", "Minimum Average heart rate (bpm)"},
             std::pair{"filterMaximumHeartRate", "Maximum Average heart rate (bpm)"}}) {
        auto *control = item(name);
        QVERIFY2(control, name);
        auto *accessible = QAccessible::queryAccessibleInterface(control);
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name), QString::fromLatin1(expected));
        QCOMPARE(accessible->role(), QAccessible::EditableText);
    }
    QTRY_VERIFY(item("filterActivity-") && item("filterActivity-")->isVisible());
    auto *activity = QAccessible::queryAccessibleInterface(item("filterActivity-"));
    QVERIFY(activity);
    QCOMPARE(activity->role(), QAccessible::CheckBox);
    QCOMPARE(activity->text(QAccessible::Name), QStringLiteral("Activity: No activity"));
    QVERIFY(!activity->state().checked);
    tap("filterActivity-");
    QTRY_VERIFY(dialog->property("selectedActivities").toStringList().contains(""));
    QTRY_VERIFY(activity->state().checked);
    tap("filterActivity-");
    QTRY_VERIFY(!dialog->property("selectedActivities").toStringList().contains(""));
    QTRY_VERIFY(!activity->state().checked);
    tap("filterTrackName");
    QVERIFY(item("filterTrackName")->setProperty("text", QStringLiteral("river")));
    QVERIFY(item("filterTrackMinDistance")->setProperty("text", QStringLiteral("-1")));
    tap("applyTrackFilters");
    QTRY_VERIFY(!dialog->property("error").toString().isEmpty());
    auto *error = item("trackFilterError");
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), dialog->property("error").toString());
    QVERIFY(item("filterTrackMinDistance")->setProperty("text", QString()));
    saveScreenshot(window, QStringLiteral("phone-track-filters.png"));
    tap("applyTrackFilters");
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_COMPARE(item("trackFiles")->property("count").toInt(), 1);
    tap("filterTracks");
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(item("filterTrackName")->property("text").toString(), QStringLiteral("river"));
    tap("smartTrackFolderName");
    QVERIFY(item("smartTrackFolderName")->setProperty("text", QStringLiteral("River walks")));
    tap("saveSmartTrackFolder");
    QTRY_COMPARE(tracks.smartFolders()->names(), QStringList{"River walks"});
    QTRY_VERIFY(!dialog->property("opened").toBool());
    tap("closeTrackResults");
    QTRY_COMPARE(item("trackFiles")->property("count").toInt(), 2);
    QTRY_VERIFY(item("smartTrackFolder-River walks") && item("smartTrackFolder-River walks")->isVisible());
    tap("smartTrackFolder-River walks");
    QTRY_COMPARE(item("trackFiles")->property("count").toInt(), 1);
    waitForLayers(window);
    saveScreenshot(window, QStringLiteral("phone-smart-track-results.png"));
    QTest::qWait(300);
    tap("filterTracks");
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(item("filterTrackName")->property("text").toString(), QStringLiteral("river"));
    QVERIFY(item("filterTrackName")->setProperty("text", QStringLiteral("coast")));
    tap("saveSmartTrackFolder");
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QCOMPARE(tracks.smartFolders()->criteria("River walks").value("name").toString(), QStringLiteral("coast"));
    {
        Tracks reopened(directory.filePath(QStringLiteral("tracks")));
        QCOMPARE(reopened.smartFolders()->criteria("River walks").value("name").toString(), QStringLiteral("coast"));
    }
    QTRY_COMPARE(item("trackFiles")->property("count").toInt(), 1);
    saveScreenshot(window, QStringLiteral("phone-smart-track-folder.png"));
    tap("deleteSmartTrackFolder");
    QTRY_VERIFY(item("confirmDeleteSmartTrackFolder") && item("confirmDeleteSmartTrackFolder")->isVisible());
    const auto store = directory.filePath(QStringLiteral("tracks/smart-folders.json"));
    const auto parkedStore = directory.filePath(QStringLiteral("tracks/smart-folders.json.parked"));
    QVERIFY(QFile::rename(store, parkedStore));
    QVERIFY(QDir().mkdir(store));
    tap("confirmDeleteSmartTrackFolder");
    auto *deleteError = item("deleteSmartTrackFolderError");
    QTRY_VERIFY(deleteError && deleteError->isVisible());
    auto *accessibleDeleteError = QAccessible::queryAccessibleInterface(deleteError);
    QVERIFY(accessibleDeleteError);
    QCOMPARE(accessibleDeleteError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleDeleteError->text(QAccessible::Name), tracks.smartFolders()->error());
    QCOMPARE(tracks.smartFolders()->names(), QStringList{"River walks"});
    QCOMPARE(tracks.rowCount(), 2);
    QVERIFY(QDir().rmdir(store));
    QVERIFY(QFile::rename(parkedStore, store));
    tap("confirmDeleteSmartTrackFolder");
    QTRY_VERIFY(tracks.smartFolders()->names().isEmpty());
    QCOMPARE(tracks.rowCount(), 2);
}
