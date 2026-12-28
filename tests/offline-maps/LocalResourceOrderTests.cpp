#include "MapDownloadsTest.h"
#include "fixtures/MapDownloadFixtures.h"
#include "offline-maps/presentation/LocalMapOrder.h"

#include <QDir>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

void MapDownloadsTest::localOrderPolicyMapsCatalogTypesAndSortModes()
{
    using MapCatalog::Type;
    using LocalMapOrder::Group;
    QCOMPARE(LocalMapOrder::groupFor(Type::Standard), Group::Standard);
    QCOMPARE(LocalMapOrder::groupFor(Type::Roads), Group::Roads);
    QCOMPARE(LocalMapOrder::groupFor(Type::Contours), Group::Terrain);
    QCOMPARE(LocalMapOrder::groupFor(Type::Hillshade), Group::Terrain);
    QCOMPARE(LocalMapOrder::groupFor(Type::Slope), Group::Terrain);
    QCOMPARE(LocalMapOrder::groupFor(Type::GeoTiff), Group::Terrain);
    QCOMPARE(LocalMapOrder::groupFor(Type::Depth), Group::Nautical);
    QCOMPARE(LocalMapOrder::groupFor(Type::DepthContour), Group::Nautical);
    QCOMPARE(LocalMapOrder::groupFor(Type::Wikipedia), Group::Travel);
    QCOMPARE(LocalMapOrder::groupFor(Type::Travel), Group::Travel);
    QCOMPARE(LocalMapOrder::groupFor(Type::StarMap), Group::Stars);
    QCOMPARE(LocalMapOrder::groupFor(Type::Font), Group::Fonts);
    QCOMPARE(LocalMapOrder::groupFor(Type::Sqlite), Group::Online);
    QCOMPARE(LocalMapOrder::groupFor(Type::Gpx), Group::Tracks);
    QCOMPARE(LocalMapOrder::groupFor(Type::Weather), Group::Weather);
    QCOMPARE(LocalMapOrder::groupFor(Type::Voice), Group::Voices);

    QVERIFY(LocalMapOrder::precedes(false, Type::Standard, 1, "Zulu",
                                    false, Type::Roads, 100, "Alpha", LocalMapOrder::Sort::LargestFirst));
    QVERIFY(LocalMapOrder::precedes(false, Type::Standard, 1, "Zulu",
                                    true, Type::Standard, 100, "Alpha", LocalMapOrder::Sort::LargestFirst));
    QVERIFY(LocalMapOrder::precedes(false, Type::Standard, 8, "Beta",
                                    false, Type::Standard, 7, "Zulu", LocalMapOrder::Sort::LargestFirst));
    QVERIFY(LocalMapOrder::precedes(false, Type::Standard, 7, "Alpha",
                                    false, Type::Standard, 7, "Beta", LocalMapOrder::Sort::Name));
    QVERIFY(LocalMapOrder::precedes(false, Type::Standard, 7, "Zulu",
                                    false, Type::Standard, 7, "Beta", LocalMapOrder::Sort::NameDescending));
    QVERIFY(!LocalMapOrder::precedes(true, Type::Standard, 999, "Zulu",
                                     false, Type::Roads, 1, "Alpha", LocalMapOrder::Sort::Name));
}

void MapDownloadsTest::localOrderPolicyKeepsCaseInsensitiveTiesEquivalent()
{
    using MapCatalog::Type;
    QVERIFY(!LocalMapOrder::precedes(false, Type::Standard, 1, "Alpha",
                                     false, Type::Standard, 1, "alpha", LocalMapOrder::Sort::Name));
    QVERIFY(!LocalMapOrder::precedes(false, Type::Standard, 1, "alpha",
                                     false, Type::Standard, 1, "Alpha", LocalMapOrder::Sort::NameDescending));
}

void MapDownloadsTest::localRowsUseFirstMatchingCatalogEntry()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("maps/backup")));
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("tracks")));
    for (const auto &path : {QStringLiteral("maps/A.obf"), QStringLiteral("maps/backup/A.obf"),
                             QStringLiteral("tracks/T.gpx"), QStringLiteral("maps/backup/T.gpx")})
        QVERIFY(writeFile(directory.filePath(path), "fixture"));

    MapCatalog::Entry map;
    map.fileName = QStringLiteral("A.obf");
    map.title = QStringLiteral("First map");
    map.type = MapCatalog::Type::Standard;
    auto laterMap = map;
    laterMap.title = QStringLiteral("Later map");
    MapCatalog::Entry notTrack = map;
    notTrack.fileName = QStringLiteral("T.gpx");
    notTrack.title = QStringLiteral("Not a track");
    auto track = notTrack;
    track.type = MapCatalog::Type::Gpx;
    track.title = QStringLiteral("First track");
    auto laterTrack = track;
    laterTrack.title = QStringLiteral("Later track");

    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")));
    downloads.setSettings(settings);
    downloads.setPluginCatalog(QStringLiteral("test"), {{}, {map, laterMap, notTrack, track, laterTrack}});
    settings.setValue(QStringLiteral("downloads/installedSource/A.obf"),
                      QVariantMap{{QStringLiteral("source"), QStringLiteral("Saved source")}});
    downloads.setView(MapDownloads::LocalMaps);
    const int nameRole = downloads.roleNames().key("fileName", -1);
    const int titleRole = downloads.roleNames().key("mapTitle", -1);
    const int sourceRole = downloads.roleNames().key("sourceName", -1);
    QVERIFY(nameRole >= 0 && titleRole >= 0 && sourceRole >= 0);
    QCOMPARE(downloads.rowCount(), 4);
    for (int i = 0; i < downloads.rowCount(); ++i) {
        const auto row = downloads.index(i);
        const auto name = downloads.data(row, nameRole).toString();
        if (name == QLatin1String("A.obf")) {
            QCOMPARE(downloads.data(row, titleRole).toString(), QStringLiteral("First map"));
            QCOMPARE(downloads.data(row, sourceRole).toString(), QStringLiteral("Saved source"));
        } else {
            QCOMPARE(name, QStringLiteral("T.gpx"));
            QCOMPARE(downloads.data(row, titleRole).toString(), QStringLiteral("First track"));
        }
    }
}

void MapDownloadsTest::rejectsMalformedLocalSort()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("maps/backup")));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("downloads/localSort"), QStringLiteral("invalid"));
    MapDownloads invalid(directory.filePath(QStringLiteral("maps")));
    invalid.setSettings(settings);
    QCOMPARE(invalid.localSort(), MapDownloads::Name);
    settings.setValue(QStringLiteral("downloads/localSort"), 999);
    invalid.setSettings(settings);
    QCOMPARE(invalid.localSort(), MapDownloads::Name);
}

void MapDownloadsTest::sortsLocalResourcesBySize()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("maps/backup")));
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("tracks")));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("maps/A.obf")), "a"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("maps/B.obf")), "123456"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("maps/C.obf")), "123456"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("maps/D.road.obf")), "123456789"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("maps/backup/E.obf")), "1234567890"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("tracks/A.gpx")), "a"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(QStringLiteral("tracks/B.gpx")), "1234"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")));
    downloads.setSettings(settings);
    QCOMPARE(downloads.localSort(), MapDownloads::Name);
    downloads.setView(MapDownloads::LocalMaps);
    const int role = downloads.roleNames().key("fileName");
    QVERIFY(role >= 0);
    const auto names = [&downloads, role] {
        QStringList result;
        for (int i = 0; i < downloads.rowCount(); ++i)
            result.append(downloads.data(downloads.index(i), role).toString());
        return result;
    };
    QCOMPARE(names(), (QStringList{"A.obf", "B.obf", "C.obf", "D.road.obf", "A.gpx", "B.gpx", "E.obf"}));
    downloads.setLocalSort(MapDownloads::LargestFirst);
    QCOMPARE(names(), (QStringList{"B.obf", "C.obf", "A.obf", "D.road.obf", "B.gpx", "A.gpx", "E.obf"}));
    const int sizeRole = downloads.roleNames().key("localSizeLabel");
    QCOMPARE(downloads.data(downloads.index(0), sizeRole).toString(), QLocale().formattedDataSize(6));
    MapDownloads reopened(directory.filePath(QStringLiteral("maps")));
    reopened.setSettings(settings);
    QCOMPARE(reopened.localSort(), MapDownloads::LargestFirst);
    reopened.setView(MapDownloads::LocalMaps);
    QCOMPARE(reopened.data(reopened.index(0), role).toString(), QStringLiteral("B.obf"));
    downloads.setLocalSort(MapDownloads::NameDescending);
    QCOMPARE(names(), (QStringList{"C.obf", "B.obf", "A.obf", "D.road.obf", "B.gpx", "A.gpx", "E.obf"}));
    MapDownloads reverseReopened(directory.filePath(QStringLiteral("maps")));
    reverseReopened.setSettings(settings);
    QCOMPARE(reverseReopened.localSort(), MapDownloads::NameDescending);
    reverseReopened.setView(MapDownloads::LocalMaps);
    QCOMPARE(reverseReopened.data(reverseReopened.index(0), role).toString(), QStringLiteral("C.obf"));
    downloads.setLocalSort(static_cast<MapDownloads::LocalSort>(999));
    QCOMPARE(downloads.localSort(), MapDownloads::NameDescending);

    // C changes position, but the case-insensitive tie keeps A before B in both directions.
    settings.setValue(QStringLiteral("downloads/installedSource/A.obf"),
                      QVariantMap{{QStringLiteral("name"), QStringLiteral("Alpha")}});
    settings.setValue(QStringLiteral("downloads/installedSource/B.obf"),
                      QVariantMap{{QStringLiteral("name"), QStringLiteral("alpha")}});
    downloads.setLocalSort(MapDownloads::Name);
    const int titleRole = downloads.roleNames().key("mapTitle", -1);
    QVERIFY(titleRole >= 0);
    QCOMPARE(downloads.data(downloads.index(0), titleRole).toString(), QStringLiteral("Alpha"));
    QCOMPARE(downloads.data(downloads.index(1), titleRole).toString(), QStringLiteral("alpha"));
    QCOMPARE(names().mid(0, 3), (QStringList{"A.obf", "B.obf", "C.obf"}));
    downloads.setLocalSort(MapDownloads::NameDescending);
    QCOMPARE(names().mid(0, 3), (QStringList{"C.obf", "A.obf", "B.obf"}));
}

void MapDownloadsTest::groupsInstalledResources()
{
    using namespace MapDownloadFixtures;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("maps/backup")));
    QVERIFY(QDir(directory.path()).mkpath(QStringLiteral("tracks")));
    // Explicit expected order and labels, including types recovered from installed metadata.
    const QList<QPair<QString, QString>> expected = {
        {"99.obf", "Standard maps"}, {"90.road.obf", "Roads only"},
        {"81.srtm.obf", "Terrain"}, {"82.sqlitedb", "Terrain"},
        {"83.sqlitedb", "Terrain"}, {"84.tif", "Terrain"},
        {"71.depth.obf", "Nautical maps"}, {"72.obf", "Nautical maps"},
        {"61.wiki.obf", "Wikipedia and travel maps"}, {"62.travel.obf", "Wikipedia and travel maps"},
        {"50.stardb", "Star maps"}, {"40.otf", "Fonts"}, {"30.sqlitedb", "Online maps"},
        {"20.gpx", "GPX tracks"}, {"15.tifsqlite", "Weather forecasts"},
        {"10_0.voice.zip", "Recorded voices"}
    };
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    for (const auto &item : expected) {
        const auto &name = item.first;
        const auto installed = name.endsWith(".gpx") ? QStringLiteral("tracks/") : QStringLiteral("maps/");
        QVERIFY(writeFile(directory.filePath(installed + name), "fixture"));
        QVERIFY(writeFile(directory.filePath(QStringLiteral("maps/backup/") + name), "fixture"));
        QVariantMap metadata{{QStringLiteral("name"), name.left(2)}};
        if (name == QLatin1String("82.sqlitedb"))
            metadata.insert(QStringLiteral("resourceType"), int(MapCatalog::Type::Hillshade));
        if (name == QLatin1String("83.sqlitedb"))
            metadata.insert(QStringLiteral("resourceType"), int(MapCatalog::Type::Slope));
        if (name == QLatin1String("72.obf"))
            metadata.insert(QStringLiteral("resourceType"), int(MapCatalog::Type::DepthContour));
        settings.setValue(QStringLiteral("downloads/installedSource/") + name, metadata);
    }
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")));
    downloads.setSettings(settings);
    downloads.setView(MapDownloads::LocalMaps);
    const int groupRole = downloads.roleNames().key("localGroup");
    const int nameRole = downloads.roleNames().key("fileName");
    QVERIFY(groupRole >= 0);
    QVERIFY(nameRole >= 0);
    QCOMPARE(downloads.rowCount(), expected.size() * 2);
    for (int i = 0; i < downloads.rowCount(); ++i) {
        const auto &item = expected.at(i % expected.size());
        QCOMPARE(downloads.data(downloads.index(i), nameRole).toString(), item.first);
        const auto prefix = i < expected.size() ? QStringLiteral("Installed · ") : QStringLiteral("Backed up · ");
        QCOMPARE(downloads.data(downloads.index(i), groupRole).toString(), prefix + item.second);
    }
}
