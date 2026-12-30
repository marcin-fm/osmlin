#include <OsmAndCore/QtExtensions.h>

#include "SmartTrackFolderTest.h"
#include "mapview/TestSupport.h"
#include "fixtures/WaypointGroup.h"
#include "mapview/MainWindow.h"
#include "mapview/CheckedTouch.h"
#include "map/MapView.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "backup/PlaceBackup.h"
#include "tracks/TrackList.h"
#include "tracks/filter/TrackFilters.h"
#include "tracks/filter/AndroidTrackFilters.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QAccessible>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTranslator>
#include <QtTest>

#include <OsmAndCore/ObfsCollection.h>
#include <limits>

using namespace MapViewTestSupport;

static void importDatedTracks(const QTemporaryDir &directory, Tracks &tracks)
{
    const auto river = directory.filePath("River.gpx");
    const auto coast = directory.filePath("Coast.gpx");
    QVERIFY(MapDownloadFixtures::writeFile(river, R"(<gpx xmlns:osmand="https://osmand.net">
        <metadata><time>2024-06-02T12:00:00Z</time><extensions><osmand:activity>hiking</osmand:activity></extensions></metadata>
        <trk><trkseg><trkpt lat="56" lon="24"><ele>120</ele><time>2024-06-02T12:00:00Z</time></trkpt>
        <trkpt lat="56" lon="24.03"><ele>200</ele><time>2024-06-02T12:02:00Z</time></trkpt></trkseg></trk></gpx>)"));
    QVERIFY(MapDownloadFixtures::writeFile(coast, R"(<gpx><metadata><time>2023-08-03T12:00:00Z</time></metadata>
        <wpt lat="56" lon="24"><name>Coast</name></wpt></gpx>)"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(river)));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(coast)));
}

void SmartTrackFolderTest::organizesSmartFolderTracks()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath("tracks");
    Tracks tracks(root);
    importDatedTracks(directory, tracks);
    if (QTest::currentTestFailed())
        return;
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
    QCOMPARE(list.groups().size(), 0);
    list.setGroup({});
    QCOMPARE(list.groups().size(), 2);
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
    list.setOrganization({{"type", "UNKNOWN"}});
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

void SmartTrackFolderTest::groupsTracksByMeasuredValues_data()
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

void SmartTrackFolderTest::groupsTracksByMeasuredValues()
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

void SmartTrackFolderTest::sortsSmartFolderGroups()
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

void SmartTrackFolderTest::opensNearestCityGroupWithTouch()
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
    auto *window = loadMainWindow(
        engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
        MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const QList maps{QUrl::fromLocalFile(path)};
    map->restoreMaps(maps, {7.419, 43.738}, 16);
    QTRY_COMPARE(map->openedMaps(), maps);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("tracksAction")), "trigger"));
    QVERIFY(layersReady(window));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) -> bool {
        return CheckedTouch::tapControl(window, touch, item(name));
    };
    QTRY_VERIFY(item("smartTrackFolder-Outdoors"));
    QVERIFY(tap("smartTrackFolder-Outdoors"));
    QTRY_VERIFY(item("organizedTrackGroup-Monaco"));
    saveScreenshot(window, QStringLiteral("phone-smart-track-nearest-city.png"));
    QVERIFY(tap("organizedTrackGroup-Monaco"));
    QTRY_COMPARE(item("trackFiles")->property("count").toInt(), 1);
    QTRY_VERIFY(item("trackEntry"));
    QCOMPARE(item("trackEntry")->property("fileName").toString(), QStringLiteral("Harbor.gpx"));
}

void SmartTrackFolderTest::positionsCompactSmartFolderSortSheet()
{
    QTranslator english;
    QVERIFY(english.load(QLocale(QStringLiteral("en")), QStringLiteral("osmlin"), QStringLiteral("_"),
                         QStringLiteral(OSMLIN_TEST_TRANSLATIONS)));
    QCoreApplication::installTranslator(&english);
    struct RemoveTranslator {
        QTranslator *translator;
        ~RemoveTranslator() { QCoreApplication::removeTranslator(translator); }
    } removeTranslator{&english};
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath("tracks"));
    QVERIFY(tracks.smartFolders()->save({}, "Outdoors", {}));

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(
        engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
        MainWindowReady::Exposed);
    QVERIFY(window);
    auto *tracksAction = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(tracksAction && QMetaObject::invokeMethod(tracksAction, "trigger"));
    QVERIFY(layersReady(window));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("smartTrackFolder-Outdoors") && item("smartTrackFolder-Outdoors")->isVisible());
    auto *touch = QTest::createTouchDevice();
    QVERIFY(CheckedTouch::tapControl(window, touch, item("smartTrackFolder-Outdoors")));
    auto *page = item("tracksPage");
    QVERIFY(page);
    QTRY_COMPARE(page->property("smartFolder").toString(), QStringLiteral("Outdoors"));
    auto *heading = item("trackResultsHeading");
    QVERIFY(heading);
    QTRY_COMPARE(heading->property("text").toString(), QStringLiteral("0 results"));
    QVERIFY(heading->width() >= heading->implicitWidth());
    const auto first = directory.filePath("first.gpx");
    const auto second = directory.filePath("second.gpx");
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.001"/></trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(first, gpx));
    QVERIFY(MapDownloadFixtures::writeFile(second, gpx));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(first)));
    QTRY_COMPARE(heading->property("text").toString(), QStringLiteral("1 result"));
    QVERIFY(heading->width() >= heading->implicitWidth());
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(second)));
    QTRY_COMPARE(heading->property("text").toString(), QStringLiteral("2 results"));
    QVERIFY(heading->width() >= heading->implicitWidth());
    const auto originalDirection = QGuiApplication::layoutDirection();
    struct RestoreDirection {
        Qt::LayoutDirection direction;
        ~RestoreDirection() { QGuiApplication::setLayoutDirection(direction); }
    } restoreDirection{originalDirection};
    for (const auto direction : {Qt::LeftToRight, Qt::RightToLeft}) {
        QGuiApplication::setLayoutDirection(direction);
        for (const int width : {320, 360, 640}) {
        window->resize(width, 720);
        QTRY_COMPARE(window->width(), width);
        QTRY_VERIFY(heading->width() >= heading->implicitWidth());
        for (const char *name : {"trackResultsHeading", "filterTracks", "closeTrackResults",
                                 "deleteSmartTrackFolder", "showFilteredTracks"}) {
            auto *control = item(name);
            QVERIFY(control && control->isVisible());
            QTRY_VERIFY(control->mapToScene(QPointF(0, 0)).x() >= 0);
            QTRY_VERIFY(control->mapToScene(QPointF(control->width(), control->height())).x()
                        <= window->width());
        }
        }
    }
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

void SmartTrackFolderTest::localizedTrackResultCounts_data()
{
    QTest::addColumn<QString>("localeName");
    QTest::addColumn<QStringList>("expected");
    QTest::newRow("no-catalog") << QStringLiteral("C")
        << QStringList{QStringLiteral("0 results"), QStringLiteral("1 result"), QStringLiteral("2 results")};
    QTest::newRow("english") << QStringLiteral("en_US")
        << QStringList{QStringLiteral("0 results"), QStringLiteral("1 result"), QStringLiteral("2 results")};
    QTest::newRow("french") << QStringLiteral("fr_FR")
        << QStringList{QStringLiteral("0 résultat"), QStringLiteral("1 résultat"), QStringLiteral("2 résultats")};
    QTest::newRow("german") << QStringLiteral("de_DE")
        << QStringList{QStringLiteral("0 Ergebnisse"), QStringLiteral("1 Ergebnis"), QStringLiteral("2 Ergebnisse")};
    QTest::newRow("arabic") << QStringLiteral("ar_EG")
        << QStringList{QStringLiteral("لا توجد نتائج"), QStringLiteral("نتيجة واحدة"), QStringLiteral("نتيجتان")};
}

void SmartTrackFolderTest::localizedTrackResultCounts()
{
    QFETCH(QString, localeName);
    QFETCH(QStringList, expected);
    const QLocale previousLocale;
    const auto previousDirection = QGuiApplication::layoutDirection();
    const QLocale locale(localeName);
    QLocale::setDefault(locale);
    QGuiApplication::setLayoutDirection(locale.textDirection());
    QTranslator translator;
    struct RestoreLocale {
        QLocale locale;
        Qt::LayoutDirection direction;
        QTranslator *translator;
        ~RestoreLocale() {
            QCoreApplication::removeTranslator(translator);
            QLocale::setDefault(locale);
            QGuiApplication::setLayoutDirection(direction);
        }
    } restore{previousLocale, previousDirection, &translator};
    if (localeName != QStringLiteral("C")) {
        QVERIFY(translator.load(locale, QStringLiteral("osmlin"), QStringLiteral("_"),
                                QStringLiteral(OSMLIN_TEST_TRANSLATIONS)));
        QCoreApplication::installTranslator(&translator);
    }
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath("tracks"));
    QVERIFY(tracks.smartFolders()->save({}, "Outdoors", {}));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 320}, {QStringLiteral("height"), 720},
                                          {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("tracksAction")), "trigger"));
    QVERIFY(layersReady(window));
    auto *folder = sceneItem(window->contentItem(), QStringLiteral("smartTrackFolder-Outdoors"));
    QTRY_VERIFY(folder && folder->isVisible());
    auto *touch = QTest::createTouchDevice();
    QVERIFY(CheckedTouch::tapControl(window, touch, folder));
    auto *heading = sceneItem(window->contentItem(), QStringLiteral("trackResultsHeading"));
    QVERIFY(heading);
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.001"/></trkseg></trk></gpx>)";
    for (int count = 0; count <= 2; ++count) {
        if (count > 0) {
            const auto path = directory.filePath(QStringLiteral("%1.gpx").arg(count));
            QVERIFY(MapDownloadFixtures::writeFile(path, gpx));
            QVERIFY(tracks.importGpx(QUrl::fromLocalFile(path)));
        }
        QTRY_COMPARE(heading->property("text").toString(), expected.at(count));
        for (const int width : {320, 360}) {
            window->resize(width, 720);
            QTRY_COMPARE(window->width(), width);
            QTRY_VERIFY(heading->width() >= heading->implicitWidth());
            QTRY_VERIFY(heading->mapToScene(QPointF(0, 0)).x() >= 0);
            QTRY_VERIFY(heading->mapToScene(QPointF(heading->width(), heading->height())).x()
                        <= window->width());
            auto *filter = sceneItem(window->contentItem(), QStringLiteral("filterTracks"));
            QVERIFY(filter && filter->isVisible());
            QTRY_VERIFY(filter->mapToScene(QPointF(0, 0)).y()
                        >= heading->mapToScene(QPointF(0, heading->height())).y());
        }
    }
}

void SmartTrackFolderTest::boundsLongTrackFolderHeading()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath("tracks"));
    const QString folder = QStringLiteral("An exceptionally long ordinary track folder name that must remain inside the phone screen and also remain elided at wider landscape sizes instead of overflowing the available content");
    QVERIFY(tracks.createFolder({}, folder));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(
        engine, {{QStringLiteral("width"), 320}, {QStringLiteral("height"), 720},
                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
        MainWindowReady::Exposed);
    QVERIFY(window);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("tracksAction")), "trigger"));
    QVERIFY(layersReady(window));
    auto *page = sceneItem(window->contentItem(), QStringLiteral("tracksPage"));
    QVERIFY(page);
    QVERIFY(page->setProperty("folder", folder));
    auto *heading = sceneItem(window->contentItem(), QStringLiteral("trackResultsHeading"));
    QVERIFY(heading);
    QTRY_VERIFY(heading->isVisible());
    QTRY_VERIFY(heading->property("text").toString().contains(folder));
    const auto originalDirection = QGuiApplication::layoutDirection();
    struct RestoreDirection {
        Qt::LayoutDirection direction;
        ~RestoreDirection() { QGuiApplication::setLayoutDirection(direction); }
    } restoreDirection{originalDirection};
    for (const auto direction : {Qt::LeftToRight, Qt::RightToLeft}) {
        QGuiApplication::setLayoutDirection(direction);
        QTRY_COMPARE(QGuiApplication::layoutDirection(), direction);
        for (const int width : {320, 360, 640, 320}) {
            window->resize(width, 720);
            QTRY_COMPARE(window->width(), width);
            auto *flow = heading->parentItem();
            QVERIFY(flow);
            QTRY_VERIFY(qAbs(flow->width() - width) < 1);
            QTRY_VERIFY(qAbs(heading->width() - flow->width()) < 1);
            // Wait for a rendered frame and a second layout turn after the resize.
            QVERIFY(!window->grabWindow().isNull());
            QTest::qWait(100);
            QVERIFY(!window->grabWindow().isNull());
            QCOMPARE(QGuiApplication::layoutDirection(), direction);
            QCOMPARE(window->width(), width);
            QVERIFY(qAbs(flow->width() - width) < 1);
            QVERIFY(qAbs(heading->width() - flow->width()) < 1);
            QTRY_VERIFY(heading->implicitWidth() > heading->width());
            QTRY_VERIFY(heading->mapToScene(QPointF(0, 0)).x() >= 0);
            QTRY_VERIFY(heading->mapToScene(QPointF(heading->width(), heading->height())).x()
                        <= window->width());
            QCOMPARE(heading->property("elide").toInt(), int(Qt::ElideLeft));
            auto *filter = sceneItem(window->contentItem(), QStringLiteral("filterTracks"));
            QVERIFY(filter && filter->isVisible());
            QVERIFY(!heading->mapRectToScene(heading->boundingRect())
                        .intersects(filter->mapRectToScene(filter->boundingRect())));
        }
    }
}

void SmartTrackFolderTest::organizesSmartFolderWithTouch()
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
    auto *window = loadMainWindow(
        engine, {{QStringLiteral("width"), 1200}, {QStringLiteral("height"), 900},
                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
        MainWindowReady::Exposed);
    QVERIFY(window);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("tracksAction")), "trigger"));
    QVERIFY(layersReady(window));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) -> bool {
        return CheckedTouch::tapControl(window, touch, item(name));
    };
    QTRY_VERIFY(item("smartTrackFolder-Outdoors"));
    QVERIFY(tap("smartTrackFolder-Outdoors"));
    auto *action = window->findChild<QObject *>(QStringLiteral("organizeTracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("organizeTrackFolderDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("trackOrganizationType"));
    QVERIFY(item("trackOrganizationType")->setProperty("currentIndex", 5));
    QTRY_VERIFY(item("trackOrganizationStep")->isVisible());
    QVERIFY(item("trackOrganizationStep")->setProperty("text", QStringLiteral("0")));
    QVERIFY(tap("saveTrackOrganization"));
    auto *error = item("trackOrganizationError");
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), folders->error());
    item("trackOrganizationType")->setProperty("currentIndex", 2);
    QVERIFY(tap("saveTrackOrganization"));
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
    QVERIFY(tap("trackSortOption11"));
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
    QVERIFY(tap("selectOrganizedTrackGroup-2024-01-01"));
    QTRY_VERIFY(accessibleGroup->state().checked);
    QVERIFY(tap("selectOrganizedTrackGroup-2024-01-01"));
    QTRY_VERIFY(!accessibleGroup->state().checked);
    auto *backAction = window->findChild<QObject *>(QStringLiteral("backFromTracksAction"));
    QVERIFY(backAction && QMetaObject::invokeMethod(backAction, "trigger"));
    QTRY_VERIFY(!groupCheck->isVisible());
    saveScreenshot(window, QStringLiteral("phone-smart-track-groups.png"));
    QVERIFY(tap("organizedTrackGroup-2024-01-01"));
    QTRY_VERIFY(item("tracksPage")->property("organizedGroup").isValid()
                && !item("tracksPage")->property("organizedGroup").isNull());
    QTRY_COMPARE(item("trackFiles")->property("count").toInt(), 1);
    QTRY_VERIFY(item("trackEntry"));
    QCOMPARE(item("trackEntry")->property("fileName").toString(), QStringLiteral("River.gpx"));
    QVERIFY(tap("showFilteredTracks"));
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
    QVERIFY(tap("applyTrackVisibility"));
    QTRY_VERIFY(!visibility->property("visible").toBool());
    QCOMPARE(tracks.shownFiles(), QStringList{"River.gpx"});
    QVERIFY(tap("closeTrackResults"));
    QTRY_VERIFY(item("organizedTrackGroup-2024-01-01"));
}

namespace {
TrackFilters::Track morningRide()
{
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
    return combined;
}

auto morningRideCriteria()
{
    const QVariantMap all{{"name", "RIDE"}, {"folders", QStringList{"Other", "Trips"}},
        {"activities", QStringList{"walking", "cycling"}}, {"cities", QStringList{"Riga", "Paris"}},
        {"colors", QStringList{"blue", "red"}}, {"widths", QStringList{"thin", "wide"}},
        {"visible", true}, {"waypoints", true}, {"vehicleMetrics", true},
        {"from", "2026-03-09"}, {"to", "2026-03-09"}, {"minPower", 100}, {"maxPower", 100}};
    return TrackFilters::normalize(all);
}
}

void SmartTrackFolderTest::combinesListAlternativesWithRequiredTrackAttributes()
{
    // List alternatives are OR; independent Android filter types and OTHER flags are AND.
    const auto combined = morningRide();
    const auto combinedCriteria = morningRideCriteria();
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
}

void SmartTrackFolderTest::filtersTracksAndPersistsSmartFolders()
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
    const auto combined = morningRide();
    const auto combinedCriteria = morningRideCriteria();
    QVERIFY(combinedCriteria);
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
