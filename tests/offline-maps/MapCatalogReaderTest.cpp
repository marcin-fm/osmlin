#include "offline-maps/MapCatalog.h"
#include "fixtures/MapDownloadFixtures.h"
#include <QMap>
#include <QTest>
#include <QUrlQuery>
#include <algorithm>

using namespace MapDownloadFixtures;

static QByteArray ordinaryCatalog()
{
    return archiveBytes("index.xml",
        "<osmand_regions mapversion=\"1\">"
        "<region type=\"map\" name=\"Monaco_europe_2.obf.zip\" description=\"Map &amp; guide\" contentSize=\"13\" containerSize=\"100\" timestamp=\"1704067200000\"/>"
        "<region type=\"map\" name=\"Hidden_2.obf.zip\" isHidden=\"true\"/>"
        "<region type=\"srtmmap\" name=\"Terrain_2.obf.zip\"/>"
        "<region type=\"map\" name=\"Old_1.obf.zip\"/>"
        "<region type=\"map\" name=\"../Escape_2.obf.zip\"/>"
        "<region type=\"map\" name=\"Monaco_europe_2.obf.zip\"/>"
        "</osmand_regions>", true);
}

class MapCatalogReaderTest : public QObject {
    Q_OBJECT
private slots:
    void parsesOrdinaryMapEntries();
    void fallbackMapTitle_data();
    void fallbackMapTitle();
    void readsNestedAndDeprecatedEntries();
    void continuesAfterUnknownCatalogTypesAndLimitsDeletedMaps();
    void parsesSpecializedMaps();
    void resourceDownloadQuery_data();
    void resourceDownloadQuery();
    void parsesFontCatalogEntries();
    void parsesGeoTiffCatalogEntries();
    void parsesRasterAndStarCatalogNames_data();
    void parsesRasterAndStarCatalogNames();
    void fileType_data();
    void fileType();
    void selectsLiveSeries();
};

void MapCatalogReaderTest::parsesOrdinaryMapEntries()
{
    const auto index = MapCatalog::readIndex(ordinaryCatalog());
    QVERIFY2(index.error.isEmpty(), qPrintable(index.error));
    QCOMPARE(index.entries.size(), 1);
    const auto &monaco = index.entries.first();
    QCOMPARE(monaco.title, QStringLiteral("Monaco"));
    QCOMPARE(monaco.archiveName, QStringLiteral("Monaco_europe_2.obf.zip"));
    QCOMPARE(monaco.fileName, QStringLiteral("Monaco_europe.obf"));
    QCOMPARE(monaco.description, QStringLiteral("Map & guide"));
    QCOMPARE(monaco.installedSize, qint64(13));
    QCOMPARE(monaco.downloadSize, qint64(100));
    QCOMPARE(monaco.timestamp, qint64(1704067200000));
    const auto url = MapCatalog::downloadUrl(QUrl(QStringLiteral("https://example.test/download")), monaco);
    QCOMPARE(QUrlQuery(url).queryItemValue(QStringLiteral("event")), QStringLiteral("2"));
    QCOMPARE(QUrlQuery(url).queryItemValue(QStringLiteral("file")), QStringLiteral("Monaco_europe_2.obf.zip"));
    QVERIFY(!MapCatalog::readIndex("broken").error.isEmpty());
    QVERIFY(!MapCatalog::readIndex(archiveBytes("index.xml", "<osmand_regions><region>", true)).error.isEmpty());
}

void MapCatalogReaderTest::fallbackMapTitle_data()
{
    QTest::addColumn<QString>("fileName");
    QTest::addColumn<QString>("title");
    QTest::newRow("islands") << QStringLiteral("Antigua-and-barbuda_centralamerica.obf")
                             << QStringLiteral("Antigua and Barbuda");
    QTest::newRow("province") << QStringLiteral("Argentina_buenos-aires_southamerica.obf")
                              << QStringLiteral("Argentina Buenos Aires");
    QTest::newRow("roads") << QStringLiteral("Us_new-hampshire_northamerica.road.obf")
                           << QStringLiteral("US New Hampshire");
    QTest::newRow("contours") << QStringLiteral("South-africa_africa.srtmf.obf")
                              << QStringLiteral("South Africa (feet)");
    QTest::newRow("wiki") << QStringLiteral("Russia_moscow_asia.wiki.obf")
                          << QStringLiteral("Russia Moscow");
    QTest::newRow("australia") << QStringLiteral("Australia-oceania_new-south-wales_australia-oceania.obf")
                               << QStringLiteral("Australia New South Wales");
    QTest::newRow("local") << QStringLiteral("My-Trip_backup.obf") << QStringLiteral("My-Trip backup");
    QTest::newRow("track") << QStringLiteral("My-Trip_europe.gpx") << QStringLiteral("My-Trip europe");
}

void MapCatalogReaderTest::fallbackMapTitle()
{
    QFETCH(QString, fileName);
    QFETCH(QString, title);
    QCOMPARE(MapCatalog::fileTitle(fileName), title);
}

void MapCatalogReaderTest::readsNestedAndDeprecatedEntries()
{
    const auto index = MapCatalog::readIndex(nestedCatalog());
    QVERIFY2(index.error.isEmpty(), qPrintable(index.error));
    QCOMPARE(index.entries.size(), 4);

    const auto entryNamed = [&index](const QString &archiveName) {
        return std::find_if(index.entries.cbegin(), index.entries.cend(), [&archiveName](const auto &entry) {
            return entry.archiveName == archiveName;
        });
    };
    const auto france = entryNamed(QStringLiteral("France_2.obf.zip"));
    QVERIFY(france != index.entries.cend());
    QCOMPARE(france->description, QStringLiteral("France map"));
    QCOMPARE(france->timestamp, qint64(1704067200000));

    const auto roads = entryNamed(QStringLiteral("France_2.road.obf.zip"));
    QVERIFY(roads != index.entries.cend());
    QCOMPARE(roads->type, MapCatalog::Type::Roads);

    const auto germany = entryNamed(QStringLiteral("Germany_2.obf.zip"));
    QVERIFY(germany != index.entries.cend());
    QCOMPARE(germany->type, MapCatalog::Type::Standard);

    const auto historic = entryNamed(QStringLiteral("Historic_2.road.obf.zip"));
    QVERIFY(historic != index.entries.cend());
    QVERIFY(historic->deprecated);
    QCOMPARE(historic->type, MapCatalog::Type::Roads);
    QVERIFY(entryNamed(QStringLiteral("Invalid_2.wiki.obf.zip")) == index.entries.cend());

    const auto malformed = MapCatalog::readIndex(archiveBytes("index.xml",
        "<osmand_regions><group><region type=\"map\" name=\"France_2.obf.zip\"/></osmand_regions>", true));
    QVERIFY(!malformed.error.isEmpty());
    QVERIFY(malformed.entries.isEmpty());
}

void MapCatalogReaderTest::continuesAfterUnknownCatalogTypesAndLimitsDeletedMaps()
{
    const auto index = MapCatalog::readIndex(archiveBytes("index.xml",
        "<osmand_regions>"
        "<region type=\"deleted_map\" name=\"Raster_2.sqlitedb\"/>"
        "<region type=\"deleted_map\" name=\"France_2.obf.zip\"/>"
        "<region type=\"deleted_map\" name=\"France_2.road.obf.zip\"/>"
        "<region type=\"future_map_type\" name=\"Ignored_2.obf.zip\"/>"
        "<region type=\"map\" name=\"Germany_2.obf.zip\"/>"
        "</osmand_regions>", true));
    QVERIFY2(index.error.isEmpty(), qPrintable(index.error));
    QCOMPARE(index.entries.size(), 3);

    const auto entryNamed = [&index](const QString &archiveName) {
        return std::find_if(index.entries.cbegin(), index.entries.cend(), [&archiveName](const auto &entry) {
            return entry.archiveName == archiveName;
        });
    };
    const auto deletedStandard = entryNamed(QStringLiteral("France_2.obf.zip"));
    QVERIFY(deletedStandard != index.entries.cend());
    QVERIFY(deletedStandard->deprecated);
    QCOMPARE(deletedStandard->type, MapCatalog::Type::Standard);

    const auto deletedRoads = entryNamed(QStringLiteral("France_2.road.obf.zip"));
    QVERIFY(deletedRoads != index.entries.cend());
    QVERIFY(deletedRoads->deprecated);
    QCOMPARE(deletedRoads->type, MapCatalog::Type::Roads);

    const auto continuedMap = entryNamed(QStringLiteral("Germany_2.obf.zip"));
    QVERIFY(continuedMap != index.entries.cend());
    QVERIFY(!continuedMap->deprecated);
    QCOMPARE(continuedMap->type, MapCatalog::Type::Standard);
}

void MapCatalogReaderTest::parsesSpecializedMaps()
{
    const auto gzip = specializedCatalog();
    auto index = MapCatalog::readIndex(gzip);
    QVERIFY2(index.error.isEmpty(), qPrintable(index.error));
    QCOMPARE(index.entries.size(), 7);
    QVERIFY(index.entries.first().description.isEmpty());
    const auto endpoint = QUrl(QStringLiteral("https://example.test/download"));
    struct ExpectedEntry {
        QString fileName;
        MapCatalog::Type type;
        QString queryKey;
        QString queryValue;
    };
    const QMap<QString, ExpectedEntry> expected{
        {QStringLiteral("Monaco_europe_2.obf.zip"),
         {QStringLiteral("Monaco_europe.obf"), MapCatalog::Type::Standard, QStringLiteral("file"),
          QStringLiteral("Monaco_europe_2.obf.zip")}},
        {QStringLiteral("Monaco_europe_2.road.obf.zip"),
         {QStringLiteral("Monaco_europe.road.obf"), MapCatalog::Type::Roads, QStringLiteral("road"),
          QStringLiteral("yes")}},
        {QStringLiteral("Monaco_europe_2.srtm.obf.zip"),
         {QStringLiteral("Monaco_europe.srtm.obf"), MapCatalog::Type::Contours, QStringLiteral("srtmcountry"),
          QStringLiteral("yes")}},
        {QStringLiteral("Monaco_europe_2.srtmf.obf.zip"),
         {QStringLiteral("Monaco_europe.srtmf.obf"), MapCatalog::Type::Contours, QStringLiteral("srtmcountry"),
          QStringLiteral("yes")}},
        {QStringLiteral("Monaco_europe_2.wiki.obf.zip"),
         {QStringLiteral("Monaco_europe.wiki.obf"), MapCatalog::Type::Wikipedia, QStringLiteral("wiki"),
          QStringLiteral("yes")}},
        {QStringLiteral("Great_Lakes_contours_2.depth.obf.zip"),
         {QStringLiteral("Great_Lakes_contours.depth.obf"), MapCatalog::Type::Depth, QStringLiteral("depth"),
          QStringLiteral("yes")}},
        {QStringLiteral("Sea_2.obf.zip"),
         {QStringLiteral("Sea.obf"), MapCatalog::Type::DepthContour, QStringLiteral("inapp"),
          QStringLiteral("depth")}},
    };
    for (auto expectedEntry = expected.cbegin(); expectedEntry != expected.cend(); ++expectedEntry) {
        const auto entry = std::find_if(index.entries.cbegin(), index.entries.cend(),
                                        [&expectedEntry](const auto &candidate) {
                                            return candidate.archiveName == expectedEntry.key();
                                        });
        QVERIFY2(entry != index.entries.cend(), qPrintable(expectedEntry.key()));
        QCOMPARE(entry->fileName, expectedEntry->fileName);
        QCOMPARE(entry->type, expectedEntry->type);
        const QUrlQuery query(MapCatalog::downloadUrl(endpoint, *entry));
        QCOMPARE(query.queryItemValue(expectedEntry->queryKey), expectedEntry->queryValue);
    }
    QStringList contourNames;
    for (const auto &entry : std::as_const(index.entries))
        if (entry.type == MapCatalog::Type::Contours)
            contourNames.append(entry.fileName);
    QCOMPARE(contourNames, (QStringList{QStringLiteral("Monaco_europe.srtmf.obf"),
                                        QStringLiteral("Monaco_europe.srtm.obf")}));

}

void MapCatalogReaderTest::resourceDownloadQuery_data()
{
    QTest::addColumn<QByteArray>("xml");
    QTest::addColumn<QString>("fileName");
    QTest::addColumn<QString>("queryKey");

    QTest::newRow("weather")
        << QByteArray("<osmand_regions><region type=\"weather\" name=\"Weather_Test_country.tifsqlite.zip\" timestamp=\"1800000000000\"/></osmand_regions>")
        << QStringLiteral("Test_country.tifsqlite") << QStringLiteral("weather");
    QTest::newRow("gpx")
        << QByteArray("<osmand_regions><region type=\"gpx\" name=\"test.gpx\" timestamp=\"1800000000000\"/></osmand_regions>")
        << QStringLiteral("test.gpx") << QStringLiteral("gpx");
    QTest::newRow("travel")
        << QByteArray("<osmand_regions><travel type=\"travel\" name=\"World_2.travel.obf.zip\"/></osmand_regions>")
        << QStringLiteral("World.travel.obf") << QStringLiteral("wikivoyage");
}

void MapCatalogReaderTest::resourceDownloadQuery()
{
    QFETCH(QByteArray, xml);
    QFETCH(QString, fileName);
    QFETCH(QString, queryKey);

    const auto index = MapCatalog::readIndex(archiveBytes("index.xml", xml, true));
    QVERIFY2(index.error.isEmpty(), qPrintable(index.error));
    QCOMPARE(index.entries.size(), 1);
    const auto &entry = index.entries.first();
    QCOMPARE(entry.fileName, fileName);
    QCOMPARE(QUrlQuery(MapCatalog::downloadUrl(QUrl(QStringLiteral("https://example.test/download")), entry))
                 .queryItemValue(queryKey),
             QStringLiteral("yes"));
}

void MapCatalogReaderTest::parsesFontCatalogEntries()
{
    const auto index = MapCatalog::readIndex(archiveBytes("index.xml",
        "<osmand_regions><region type=\"fonts\" name=\"font.otf.zip\" timestamp=\"1700000000000\"/>"
        "<region type=\"fonts\" name=\"font.variant.otf.zip\"/>"
        "<region type=\"fonts\" name=\"../bad.otf.zip\"/></osmand_regions>", true));
    QVERIFY(index.error.isEmpty());
    QCOMPARE(index.entries.size(), 2);
    QCOMPARE(index.entries.first().fileName, QStringLiteral("font.otf"));
    QCOMPARE(index.entries.last().fileName, QStringLiteral("font.variant.otf"));
    const auto &entry = index.entries.first();
    QCOMPARE(entry.type, MapCatalog::Type::Font);
    QCOMPARE(QUrlQuery(MapCatalog::downloadUrl(QUrl(QStringLiteral("https://example.test/download")), entry))
                 .queryItemValue(QStringLiteral("fonts")),
             QStringLiteral("yes"));
}

void MapCatalogReaderTest::parsesGeoTiffCatalogEntries()
{
    const auto index = MapCatalog::readIndex(archiveBytes("index.xml",
        "<osmand_regions><height type=\"geotiff\" name=\"North_Test.tif\" containerSize=\"456\" contentSize=\"123\" "
        "timestamp=\"1800000000000\" description=\"Elevation\"/></osmand_regions>", true));
    QVERIFY2(index.error.isEmpty(), qPrintable(index.error));
    QCOMPARE(index.entries.size(), 1);
    const auto &entry = index.entries.first();
    QCOMPARE(entry.archiveName, QStringLiteral("North_Test.tif"));
    QCOMPARE(entry.fileName, QStringLiteral("North Test.tif"));
    QCOMPARE(entry.downloadSize, qint64(456));
    QCOMPARE(entry.installedSize, qint64(123));
    QCOMPARE(entry.timestamp, qint64(1800000000000));
    QCOMPARE(entry.description, QStringLiteral("Elevation"));
    QCOMPARE(entry.type, MapCatalog::Type::GeoTiff);
    QCOMPARE(QUrlQuery(MapCatalog::downloadUrl(QUrl(QStringLiteral("https://example.test/download")), entry))
                 .queryItemValue(QStringLiteral("heightmap")),
             QStringLiteral("yes"));
}

void MapCatalogReaderTest::parsesRasterAndStarCatalogNames_data()
{
    QTest::addColumn<QString>("type");
    QTest::addColumn<QString>("remoteName");
    QTest::addColumn<QString>("localName");
    QTest::addColumn<int>("catalogType");

    QTest::newRow("hillshade with prefix")
        << QStringLiteral("hillshade") << QStringLiteral("Hillshade_Alps_North.sqlitedb")
        << QStringLiteral("Hillshade Alps North.sqlitedb") << int(MapCatalog::Type::Hillshade);
    QTest::newRow("hillshade without prefix")
        << QStringLiteral("hillshade") << QStringLiteral("Alps_North.sqlitedb")
        << QStringLiteral("Hillshade Alps North.sqlitedb") << int(MapCatalog::Type::Hillshade);
    QTest::newRow("slope with prefix")
        << QStringLiteral("slope") << QStringLiteral("Slope_Alps_North.sqlitedb")
        << QStringLiteral("Slope Alps North.sqlitedb") << int(MapCatalog::Type::Slope);
    QTest::newRow("slope without prefix")
        << QStringLiteral("slope") << QStringLiteral("Alps_North.sqlitedb")
        << QStringLiteral("Slope Alps North.sqlitedb") << int(MapCatalog::Type::Slope);
    QTest::newRow("standard SQL type fallback")
        << QStringLiteral("map") << QStringLiteral("Custom_Raster.sqlitedb")
        << QStringLiteral("Custom_Raster.sqlitedb") << int(MapCatalog::Type::Sqlite);
    QTest::newRow("compressed star map")
        << QStringLiteral("starmap") << QStringLiteral("Deep_Sky.stardb.gz")
        << QStringLiteral("Deep_Sky.stardb") << int(MapCatalog::Type::StarMap);
}

void MapCatalogReaderTest::parsesRasterAndStarCatalogNames()
{
    QFETCH(QString, type);
    QFETCH(QString, remoteName);
    QFETCH(QString, localName);
    QFETCH(int, catalogType);

    const auto xml = QStringLiteral("<osmand_regions><region type=\"%1\" name=\"%2\"/></osmand_regions>")
                         .arg(type, remoteName).toUtf8();
    const auto index = MapCatalog::readIndex(archiveBytes("index.xml", xml, true));
    QVERIFY2(index.error.isEmpty(), qPrintable(index.error));
    QCOMPARE(index.entries.size(), 1);
    const auto &entry = index.entries.first();
    QCOMPARE(entry.archiveName, remoteName);
    QCOMPARE(entry.fileName, localName);
    QCOMPARE(int(entry.type), catalogType);
}

void MapCatalogReaderTest::fileType_data()
{
    QTest::addColumn<QString>("fileName");
    QTest::addColumn<int>("type");

    QTest::newRow("standard") << QStringLiteral("France_europe.obf")
                              << int(MapCatalog::Type::Standard);
    QTest::newRow("roads") << QStringLiteral("France_europe.road.obf")
                           << int(MapCatalog::Type::Roads);
    QTest::newRow("roads case insensitive") << QStringLiteral("France_europe.ROAD.OBF")
                                            << int(MapCatalog::Type::Roads);
    QTest::newRow("contours meters") << QStringLiteral("France_europe.srtm.obf")
                                     << int(MapCatalog::Type::Contours);
    QTest::newRow("contours feet") << QStringLiteral("France_europe.srtmf.obf")
                                   << int(MapCatalog::Type::Contours);
    QTest::newRow("contours case insensitive") << QStringLiteral("France_europe.SRTMF.OBF")
                                              << int(MapCatalog::Type::Contours);
    QTest::newRow("wikipedia") << QStringLiteral("France_europe.wiki.obf")
                              << int(MapCatalog::Type::Wikipedia);
    QTest::newRow("depth") << QStringLiteral("Great_Lakes.depth.obf")
                            << int(MapCatalog::Type::Depth);
    QTest::newRow("travel") << QStringLiteral("World.travel.obf")
                             << int(MapCatalog::Type::Travel);
    QTest::newRow("unrecognized suffix") << QStringLiteral("France_europe.roadmap.obf")
                                         << int(MapCatalog::Type::Standard);
    QTest::newRow("depth contours are standard maps") << QStringLiteral("France_europe.depthcontours.obf")
                                                      << int(MapCatalog::Type::Standard);
}

void MapCatalogReaderTest::fileType()
{
    QFETCH(QString, fileName);
    QFETCH(int, type);
    QCOMPARE(int(MapCatalog::fileType(fileName)), type);
}

void MapCatalogReaderTest::selectsLiveSeries()
{
    const auto item = [](const char *date, int timestamp) {
        return liveIndexEntry("Monaco_europe", date, 20, 40, timestamp);
    };
    const auto series = [&](const QByteArray &entries) {
        return MapCatalog::readLiveIndex("<updates>" + entries + "</updates>", "Monaco_europe", 100);
    };
    auto index = series(item("24_02_03", 143) + item("24_01_00", 132) + item("24_01_01", 101)
        + item("24_02_02", 142) + item("24_02_00", 141) + item("24_01_29", 133));
    QVERIFY2(index.error.isEmpty(), qPrintable(index.error));
    QList<qint64> selected;
    for (const auto &entry : std::as_const(index.entries))
        selected.append(entry.timestamp);
    QCOMPARE(selected, (QList<qint64>{132, 133, 142, 143}));
    QCOMPARE(index.entries.constLast().fileName, QStringLiteral("Monaco_europe_24_02_03.live.obf"));
    QVERIFY(index.entries.constLast().incremental);
    QCOMPARE(QUrlQuery(MapCatalog::downloadUrl(QUrl("https://example.test/download"), index.entries.constLast()))
                 .queryItemValue("aosmc"), QStringLiteral("yes"));
    QCOMPARE(QUrlQuery(MapCatalog::liveIndexUrl(QUrl("https://example.test/check_live"), "Monaco europe", 143))
                 .queryItemValue("timestamp"), QStringLiteral("143"));
    QVERIFY(!series(item("24_01_01", 110) + item("24_02_01", 120)).error.isEmpty());
    QVERIFY(!series(item("24_02_01", 110) + item("24_02_01", 112)).error.isEmpty());
    QVERIFY(!series(liveIndexEntry("../Monaco_europe", "24_02_01", 20, 40, 130)).error.isEmpty());
    QVERIFY(!series(item("24_02_01", 111) + item("24_02_02", 112) + item("24_02_03", 113)
                    + item("24_02_04", 114)).error.isEmpty());
    index = series(item("24_02_00", 113) + item("24_02_01", 111) + item("24_02_02", 112)
        + item("24_02_03", 113) + item("24_02_04", 114));
    QVERIFY2(index.error.isEmpty(), qPrintable(index.error));
    QCOMPARE(index.entries.size(), 2);
    QCOMPARE(index.entries.first().archiveName, QStringLiteral("Monaco_europe_24_02_00.obf.gz"));
    QCOMPARE(index.entries.last().archiveName, QStringLiteral("Monaco_europe_24_02_04.obf.gz"));
    QVERIFY(series(item("24_01_01", 100)).entries.isEmpty());

    index = series(item("24_01_01", 101));
    QVERIFY2(index.error.isEmpty(), qPrintable(index.error));
    QCOMPARE(index.entries.size(), 1);
    QCOMPARE(index.entries.first().timestamp, qint64(101));

    index = series(item("24_01_01", 101) + "<update");
    QVERIFY(!index.error.isEmpty());
    QVERIFY(index.entries.isEmpty());
}

QTEST_APPLESS_MAIN(MapCatalogReaderTest)
#include "MapCatalogReaderTest.moc"
