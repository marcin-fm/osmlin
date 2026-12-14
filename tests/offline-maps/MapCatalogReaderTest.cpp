#include "offline-maps/MapCatalog.h"
#include "fixtures/MapDownloadFixtures.h"
#include <QTest>
#include <QUrlQuery>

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
    void parsesSpecializedMaps();
    void fileType_data();
    void fileType();
};

void MapCatalogReaderTest::parsesOrdinaryMapEntries()
{
    const auto index = MapCatalog::readIndex(ordinaryCatalog());
    QVERIFY2(index.error.isEmpty(), qPrintable(index.error));
    QCOMPARE(index.entries.size(), 1);
    const auto &monaco = index.entries.first();
    QCOMPARE(monaco.title, QStringLiteral("Monaco europe"));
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

void MapCatalogReaderTest::parsesSpecializedMaps()
{
    const auto gzip = specializedCatalog();
    auto index = MapCatalog::readIndex(gzip);
    QVERIFY2(index.error.isEmpty(), qPrintable(index.error));
    QCOMPARE(index.entries.size(), 7);
    QVERIFY(index.entries.first().description.isEmpty());
    const auto endpoint = QUrl(QStringLiteral("https://example.test/download"));
    QStringList contourNames;
    for (const auto &entry : std::as_const(index.entries)) {
        const QUrlQuery query(MapCatalog::downloadUrl(endpoint, entry));
        if (entry.type == MapCatalog::Type::Roads) {
            QCOMPARE(entry.fileName, QStringLiteral("Monaco_europe.road.obf"));
            QCOMPARE(query.queryItemValue(QStringLiteral("road")), QStringLiteral("yes"));
        } else if (entry.type == MapCatalog::Type::Contours) {
            contourNames.append(entry.fileName);
            QCOMPARE(query.queryItemValue(QStringLiteral("srtmcountry")), QStringLiteral("yes"));
        } else if (entry.type == MapCatalog::Type::Wikipedia) {
            QCOMPARE(entry.fileName, QStringLiteral("Monaco_europe.wiki.obf"));
            QCOMPARE(query.queryItemValue(QStringLiteral("wiki")), QStringLiteral("yes"));
        } else if (entry.type == MapCatalog::Type::Depth) {
            QCOMPARE(entry.fileName, QStringLiteral("Great_Lakes_contours.depth.obf"));
            QCOMPARE(query.queryItemValue(QStringLiteral("depth")), QStringLiteral("yes"));
        } else if (entry.type == MapCatalog::Type::DepthContour) {
            QCOMPARE(entry.fileName, QStringLiteral("Sea.obf"));
            QCOMPARE(query.queryItemValue(QStringLiteral("inapp")), QStringLiteral("depth"));
        }
    }
    QCOMPARE(contourNames, (QStringList{QStringLiteral("Monaco_europe.srtmf.obf"),
                                        QStringLiteral("Monaco_europe.srtm.obf")}));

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

QTEST_APPLESS_MAIN(MapCatalogReaderTest)
#include "MapCatalogReaderTest.moc"
