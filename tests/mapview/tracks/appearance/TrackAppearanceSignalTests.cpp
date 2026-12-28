#include "MapViewTest.h"
#include "tracks/Tracks.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

void MapViewTest::batchTrackSettingsSignal()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = "<gpx version=\"1.1\"><trk><trkseg>"
        "<trkpt lat=\"56\" lon=\"24\"/><trkpt lat=\"56.01\" lon=\"24.01\"/>"
        "</trkseg></trk></gpx>";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("one.gpx"), gpx));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("two.gpx"), gpx));
    Tracks tracks(directory.path());
    const int one = tracks.rowForFile("one.gpx");
    const int two = tracks.rowForFile("two.gpx");
    QVERIFY(one >= 0);
    QVERIFY(two >= 0);
    QSignalSpy changed(&tracks, &Tracks::backupSettingsChanged);
    QVERIFY(changed.isValid());
    QVERIFY(tracks.setBatchAppearance({"one.gpx", "two.gpx"}, {{"width", "bold"}}));
    QCOMPARE(changed.size(), 1);
    QCOMPARE(tracks.appearance(one).value("width").toString(), QStringLiteral("bold"));
    QCOMPARE(tracks.appearance(two).value("width").toString(), QStringLiteral("bold"));
    Tracks reopened(directory.path());
    QCOMPARE(reopened.appearance(reopened.rowForFile("one.gpx")).value("width").toString(), QStringLiteral("bold"));
    QCOMPARE(reopened.appearance(reopened.rowForFile("two.gpx")).value("width").toString(), QStringLiteral("bold"));
    QVERIFY(tracks.setBatchAppearance({"one.gpx", "two.gpx"}, {{"width", "bold"}}));
    QCOMPARE(changed.size(), 1);
    const QVariantMap distanceSplit{{QStringLiteral("type"), QStringLiteral("distance")},
                                    {QStringLiteral("interval"), 500.0}};
    QVERIFY(tracks.setBatchAppearance({"one.gpx", "two.gpx"}, {{"split", distanceSplit}}));
    QCOMPARE(changed.size(), 2);
    QCOMPARE(tracks.splitOptions(one), distanceSplit);
    QCOMPARE(tracks.splitOptions(two), distanceSplit);
    QVERIFY(tracks.setBatchAppearance({"one.gpx", "two.gpx"}, {{"split", distanceSplit}}));
    QCOMPARE(changed.size(), 2);
    QVERIFY(!tracks.setBatchAppearance({"one.gpx", "missing.gpx"}, {{"width", "thin"}}));
    QCOMPARE(changed.size(), 2);
    QCOMPARE(tracks.appearance(one).value("width").toString(), QStringLiteral("bold"));
    QCOMPARE(tracks.appearance(two).value("width").toString(), QStringLiteral("bold"));

    QSignalSpy visibility(&tracks, &Tracks::visibilityChanged);
    QVERIFY(visibility.isValid());
    const QVariantMap rejectedSplit{{QStringLiteral("type"), QStringLiteral("time")},
                                    {QStringLiteral("interval"), 30}};
    const auto oneAppearance = tracks.appearance(one);
    const auto twoAppearance = tracks.appearance(two);
    QVERIFY(!tracks.setBatchAppearance({"one.gpx", "two.gpx"},
                                       {{"width", "thin"}, {"split", rejectedSplit}, {"showArrows", "true"}}));
    QCOMPARE(changed.size(), 2);
    QCOMPARE(visibility.size(), 0);
    QCOMPARE(tracks.appearance(one), oneAppearance);
    QCOMPARE(tracks.appearance(two), twoAppearance);
    QCOMPARE(tracks.splitOptions(one), distanceSplit);
    QCOMPARE(tracks.splitOptions(two), distanceSplit);
}

void MapViewTest::trackAppearanceSignalContracts()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = "<gpx version=\"1.1\"><trk><trkseg>"
        "<trkpt lat=\"56\" lon=\"24\"/><trkpt lat=\"56.01\" lon=\"24.01\"/>"
        "</trkseg></trk></gpx>";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("visible.gpx"), gpx));
    QStringList signalOrder;
    Tracks tracks(directory.path());
    const int row = tracks.rowForFile("visible.gpx");
    QVERIFY(row >= 0);
    QVERIFY(tracks.setAppearance(row, QStringLiteral("#123456"), QStringLiteral("12")));

    connect(&tracks, &Tracks::visibilityChanged, &tracks, [&] {
        signalOrder.append(QStringLiteral("visibility"));
    });
    connect(&tracks, &Tracks::backupSettingsChanged, &tracks, [&] {
        signalOrder.append(QStringLiteral("settings"));
    });

    QVERIFY(tracks.setAppearance(row, QStringLiteral("#123456"), QStringLiteral("12")));
    QCOMPARE(signalOrder, QStringList{QStringLiteral("visibility")});

    signalOrder.clear();
    QVERIFY(tracks.setBatchAppearance({"visible.gpx"}, {{"width", "12"}}));
    QVERIFY(signalOrder.isEmpty());

    const QVariantMap split{{"type", "distance"}, {"interval", 500.0}};
    QVERIFY(tracks.setBatchAppearance({"visible.gpx", "visible.gpx"}, {{"width", "bold"}, {"split", split}}));
    QCOMPARE(signalOrder, (QStringList{QStringLiteral("visibility"), QStringLiteral("settings")}));
    QCOMPARE(tracks.appearance(row).value("width").toString(), QStringLiteral("bold"));
    QCOMPARE(tracks.splitOptions(row), split);
}
