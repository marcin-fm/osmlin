#include <OsmAndCore/GpxDocument.h>

#include "MapViewTest.h"
#include "backup/OsfArchive.h"
#include "fixtures/MapDownloadFixtures.h"
#include "tracks/TrackList.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

void MapViewTest::importsKmlAndKmzTracks()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray kml = R"(<kml xmlns="http://www.opengis.net/kml/2.2" xmlns:g="http://www.google.com/kml/ext/2.2">
        <Document><name>Weekend</name><Folder><name>Trips</name>
          <Placemark><name>Cabin</name><description>Near the lake &amp; forest</description>
            <Point><coordinates>24.1,56.9,42</coordinates></Point></Placemark>
          <Placemark><name>Walk</name><MultiGeometry>
            <LineString><coordinates>24.1,56.9 24.2,57</coordinates></LineString>
            <g:Track><when>2026-01-02T03:04:05Z</when><when>2026-01-02T03:14:05Z</when>
              <g:coord>24.2 57 16</g:coord><g:coord>24.3 57.1 18</g:coord></g:Track>
          </MultiGeometry></Placemark>
        </Folder></Document></kml>)";
    const auto kmlPath = directory.filePath(QStringLiteral("Weekend.KML"));
    QVERIFY(MapDownloadFixtures::writeFile(kmlPath, kml));
    const auto kmzPath = directory.filePath(QStringLiteral("Weekend.kmz"));
    {
        QFile output(kmzPath);
        QVERIFY(output.open(QIODevice::WriteOnly));
        auto zip = OsfArchive::openZipWriter(output);
        QVERIFY(zip);
        QBuffer input;
        input.setData(kml);
        QVERIFY(input.open(QIODevice::ReadOnly));
        QVERIFY(OsfArchive::writeEntry(zip.get(), QStringLiteral("doc.kml"), input));
        QCOMPARE(archive_write_close(zip.get()), ARCHIVE_OK);
    }

    const auto library = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(library);
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(kmlPath)));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(kmzPath)));
    QCOMPARE(tracks.rowCount(), 2);
    const QDir root(library);
    for (const auto &name : {QStringLiteral("Weekend.gpx"), QStringLiteral("Weekend (2).gpx")}) {
        const auto document = OsmAnd::GpxDocument::loadFrom(root.filePath(name));
        QVERIFY(document);
        QCOMPARE(document->points.size(), 1);
        const auto point = document->points.first();
        QCOMPARE(point->name, QStringLiteral("Cabin"));
        QCOMPARE(point->description, QStringLiteral("Near the lake & forest"));
        QCOMPARE(point->type, QStringLiteral("Trips"));
        QCOMPARE(point->position.latitude, 56.9);
        QCOMPARE(point->elevation, 42.0);
        QCOMPARE(document->tracks.size(), 1);
        QCOMPARE(document->tracks.first()->segments.size(), 2);
        const auto timed = document->tracks.first()->segments.last()->points;
        QCOMPARE(timed.size(), 2);
        QCOMPARE(timed.first()->timestamp, QDateTime::fromString(QStringLiteral("2026-01-02T03:04:05Z"), Qt::ISODate));
    }
    const auto invalid = directory.filePath(QStringLiteral("Invalid.kml"));
    QVERIFY(MapDownloadFixtures::writeFile(invalid, QByteArrayLiteral("<kml><Placemark><Point>")));
    QVERIFY(!tracks.importGpx(QUrl::fromLocalFile(invalid)));
    QCOMPARE(tracks.rowCount(), 2);
    QVERIFY(!root.exists(QStringLiteral("Invalid.gpx")));
    QCOMPARE(Tracks(library).rowCount(), 2);
}

void MapViewTest::importsTrackColoring_data()
{
    QTest::addColumn<QString>("input");
    QTest::addColumn<QString>("coloring");
    QTest::addColumn<QString>("unsupportedColoring");

    const auto row = [](const QString &input, const QString &coloring, const QString &unsupportedColoring) {
        const auto name = input.toLatin1();
        QTest::newRow(name.constData()) << input << coloring << unsupportedColoring;
    };
    row(QStringLiteral("route_info_surface"), QStringLiteral("routeInfo_surface"), QStringLiteral(""));
    row(QStringLiteral("routeInfo_surface"), QStringLiteral("routeInfo_surface"), QStringLiteral(""));
    row(QStringLiteral("route_info_roadClass"), QStringLiteral("routeInfo_roadClass"), QStringLiteral(""));
    row(QStringLiteral("routeInfo_roadClass"), QStringLiteral("routeInfo_roadClass"), QStringLiteral(""));
    row(QStringLiteral("route_info_smoothness"), QStringLiteral("routeInfo_smoothness"), QStringLiteral(""));
    row(QStringLiteral("routeInfo_smoothness"), QStringLiteral("routeInfo_smoothness"), QStringLiteral(""));
    row(QStringLiteral("route_info_tracktype"), QStringLiteral("routeInfo_tracktype"), QStringLiteral(""));
    row(QStringLiteral("routeInfo_tracktype"), QStringLiteral("routeInfo_tracktype"), QStringLiteral(""));
    row(QStringLiteral("route_info_winter_ice_road"), QStringLiteral("routeInfo_winter_ice_road"), QStringLiteral(""));
    row(QStringLiteral("routeInfo_winter_ice_road"), QStringLiteral("routeInfo_winter_ice_road"), QStringLiteral(""));
    row(QStringLiteral("route_info_vendor.Mixed"), QStringLiteral(""), QStringLiteral("route_info_vendor.Mixed"));
    row(QStringLiteral("routeInfo_vendor.Mixed"), QStringLiteral(""), QStringLiteral("routeInfo_vendor.Mixed"));
    row(QStringLiteral("routeInfo_Surface"), QStringLiteral(""), QStringLiteral("routeInfo_Surface"));
    row(QStringLiteral("altitude"), QStringLiteral("elevation"), QStringLiteral(""));
    row(QStringLiteral("elevation"), QStringLiteral(""), QStringLiteral(""));
}

void MapViewTest::importsTrackColoring()
{
    QFETCH(QString, input);
    QFETCH(QString, coloring);
    QFETCH(QString, unsupportedColoring);

    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("source.gpx"));
    const auto gpx = QStringLiteral(
        "<gpx version=\"1.1\" xmlns:osmand=\"https://osmand.net\">"
        "<extensions><osmand:coloring_type>%1</osmand:coloring_type></extensions>"
        "<trk><trkseg><trkpt lat=\"1\" lon=\"2\"/><trkpt lat=\"1\" lon=\"2.01\"/>"
        "</trkseg></trk></gpx>").arg(input).toUtf8();
    QVERIFY(MapDownloadFixtures::writeFile(source, gpx));

    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY2(tracks.importGpx(QUrl::fromLocalFile(source)), qPrintable(tracks.error()));
    const int trackRow = tracks.rowForFile(QStringLiteral("source.gpx"));
    QVERIFY(trackRow >= 0);
    const auto appearance = tracks.appearance(trackRow);
    QCOMPARE(appearance.contains(QStringLiteral("coloring")), !coloring.isEmpty());
    QCOMPARE(appearance.value(QStringLiteral("coloring")).toString(), coloring);
    QCOMPARE(appearance.contains(QStringLiteral("unsupportedColoring")), !unsupportedColoring.isEmpty());
    QCOMPARE(appearance.value(QStringLiteral("unsupportedColoring")).toString(), unsupportedColoring);
}
