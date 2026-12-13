#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "tracks/TrackFilter.h"
#include "tracks/Tracks.h"

#include <QAccessible>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <QtTest>
#include <atomic>

namespace
{
const QByteArray fixture = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1" xmlns:demo="https://example.test/gpx">
    <metadata><name>Fixture</name></metadata>
    <wpt lat="0" lon="0"><name>Trailhead</name></wpt>
    <trk><name>Morning hike</name><trkseg>
        <trkpt lat="0" lon="0"><ele>-5</ele><hdop>1</hdop><time>2026-11-30T12:00:00Z</time></trkpt>
        <trkpt lat="0" lon="0.00005"><ele>20</ele><hdop>2</hdop><time>2026-11-30T12:00:01Z</time></trkpt>
        <trkpt lat="0" lon="0.00010"><ele>50</ele><hdop>9</hdop><time>2026-11-30T12:00:02Z</time></trkpt>
        <trkpt lat="0" lon="0.00040"><ele>5</ele><hdop>1</hdop><time>2026-11-30T12:00:45Z</time></trkpt>
        <extensions><demo:surface>gravel</demo:surface></extensions>
    </trkseg><trkseg>
        <trkpt lat="1" lon="1"><ele>0</ele><hdop>2</hdop></trkpt>
        <trkpt lat="1" lon="1.001"><ele>4</ele><hdop>2</hdop></trkpt>
    </trkseg></trk></gpx>)";

bool importFixture(const QTemporaryDir &directory, Tracks &tracks, const QByteArray &data = fixture)
{
    QFile source(directory.filePath(QStringLiteral("morning.gpx")));
    if (!source.open(QIODevice::WriteOnly) || source.write(data) != data.size())
        return false;
    source.close();
    return tracks.importGpx(QUrl::fromLocalFile(source.fileName()));
}
}

void MapViewTest::preservesSavedCopyGpsExtensionsInXml()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath(QStringLiteral("tracks"));
    auto data = fixture;
    data.replace("</gpx>", R"(<extensions xmlns:osmand="https://osmand.net/docs/technical/osmand-file-formats/osmand-gpx">
        <osmand:max_filter_hdop>99</osmand:max_filter_hdop>
        <demo:max_filter_hdop>vendor-value</demo:max_filter_hdop>
    </extensions></gpx>)");
    Tracks tracks(root);
    QVERIFY(importFixture(directory, tracks, data));
    QVERIFY(tracks.saveFilteredTrack(QStringLiteral("morning.gpx"), QStringLiteral("copy"),
                                     {{QStringLiteral("hdop"), 2.0}}));
    QFile copy(QDir(root).filePath(QStringLiteral("copy.gpx")));
    QVERIFY(copy.open(QIODevice::ReadOnly));
    QXmlStreamReader xml(&copy);
    QStringList osmandValues;
    QStringList vendorValues;
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement() || xml.name() != QLatin1String("max_filter_hdop"))
            continue;
        const auto uri = xml.namespaceUri().toString();
        const auto value = xml.readElementText();
        if (uri == QLatin1String("https://osmand.net"))
            osmandValues.append(value);
        if (uri == QLatin1String("https://example.test/gpx"))
            vendorValues.append(value);
    }
    QVERIFY2(!xml.hasError(), qPrintable(xml.errorString()));
    QCOMPARE(osmandValues, QStringList{QStringLiteral("2")});
    QCOMPARE(vendorValues, QStringList{QStringLiteral("vendor-value")});
    QFile original(QDir(root).filePath(QStringLiteral("morning.gpx")));
    QVERIFY(original.open(QIODevice::ReadOnly));
    QCOMPARE(original.readAll(), data);
}

void MapViewTest::preservesImportedGpsFilterExtensions()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath(QStringLiteral("tracks"));
    const auto name = QStringLiteral("morning.gpx");
    auto data = fixture;
    data.replace("</gpx>", R"(<extensions xmlns:osmand="https://osmand.net/docs/technical/osmand-file-formats/osmand-gpx">
        <osmand:smoothing_threshold>12</osmand:smoothing_threshold>
        <osmand:min_filter_speed>0.12345678901234567</osmand:min_filter_speed>
        <osmand:max_filter_speed>4</osmand:max_filter_speed>
        <osmand:min_filter_altitude>-5</osmand:min_filter_altitude>
        <osmand:max_filter_altitude>20</osmand:max_filter_altitude>
        <osmand:max_filter_hdop>2</osmand:max_filter_hdop>
        <demo:max_filter_hdop>vendor-value</demo:max_filter_hdop>
    </extensions></gpx>)");
    const auto checkExtensions = [&](Tracks &tracks) {
        const auto document = tracks.document(tracks.rowForFile(name));
        QVERIFY(document);
        const QMap<QString, QString> expected{
            {QStringLiteral("smoothing_threshold"), QStringLiteral("12")},
            {QStringLiteral("min_filter_speed"), QStringLiteral("0.12345678901234567")},
            {QStringLiteral("max_filter_speed"), QStringLiteral("4")},
            {QStringLiteral("min_filter_altitude"), QStringLiteral("-5")},
            {QStringLiteral("max_filter_altitude"), QStringLiteral("20")},
            {QStringLiteral("max_filter_hdop"), QStringLiteral("2")}};
        QMap<QString, QString> found;
        bool vendor = false;
        for (const auto &extension : document->extensions) {
            if (extension->prefix == QStringLiteral("osmand") && expected.contains(extension->name))
                found.insert(extension->name, extension->value);
            if (extension->prefix == QStringLiteral("demo") && extension->name == QStringLiteral("max_filter_hdop"))
                vendor = extension->value == QStringLiteral("vendor-value");
        }
        QCOMPARE(found, expected);
        QVERIFY(vendor);
    };
    {
        Tracks tracks(root);
        QVERIFY(importFixture(directory, tracks, data));
        checkExtensions(tracks);
        QVERIFY(tracks.setGpsFilterSettings(name, {{QStringLiteral("hdop"), 1.0}}));
        QVERIFY(tracks.setGpsFilterSettings(name, {}));
        checkExtensions(tracks);
    }
    {
        Tracks tracks(root);
        QVERIFY(tracks.gpsFilterSettings(name).isEmpty());
        checkExtensions(tracks);
        QFile original(QDir(root).filePath(name));
        QVERIFY(original.open(QIODevice::ReadOnly));
        QCOMPARE(original.readAll(), data);
    }
}

void MapViewTest::persistsGpsFilterSettings()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath(QStringLiteral("tracks"));
    const QVariantMap filter{{QStringLiteral("smoothing"), 12},
                             {QStringLiteral("altitude"), QVariantList{-5.0, 20.0}},
                             {QStringLiteral("hdop"), 3.0}};
    {
        Tracks tracks(root);
        QVERIFY(importFixture(directory, tracks));
        QVERIFY(tracks.setGpsFilterSettings(QStringLiteral("morning.gpx"), filter));
        QVERIFY(!tracks.setGpsFilterSettings(QStringLiteral("morning.gpx"),
                                             {{QStringLiteral("speed"), QVariantList{4, 2}}}));
        QCOMPARE(tracks.gpsFilterSettings(QStringLiteral("morning.gpx")), filter);
        QVERIFY(!tracks.setGpsFilterSettings(QStringLiteral("missing.gpx"), filter));
    }
    {
        Tracks tracks(root);
        QCOMPARE(tracks.gpsFilterSettings(QStringLiteral("morning.gpx")), filter);
        const auto ini = root + QStringLiteral("/selection.ini");
        QVERIFY(QFile::rename(ini, ini + QStringLiteral(".parked")));
        QVERIFY(QDir().mkdir(ini));
        QVERIFY(!tracks.setGpsFilterSettings(QStringLiteral("morning.gpx"), {}));
        QCOMPARE(tracks.gpsFilterSettings(QStringLiteral("morning.gpx")), filter);
        QVERIFY(QDir().rmdir(ini));
        QVERIFY(QFile::rename(ini + QStringLiteral(".parked"), ini));
    }
    {
        Tracks tracks(root);
        QCOMPARE(tracks.gpsFilterSettings(QStringLiteral("morning.gpx")), filter);
        QVERIFY(tracks.createFolder({}, QStringLiteral("Trips")));
        QVERIFY(tracks.moveTrack(QStringLiteral("morning.gpx"), QStringLiteral("Trips")));
        QCOMPARE(tracks.gpsFilterSettings(QStringLiteral("Trips/morning.gpx")), filter);
        QVERIFY(tracks.renameFolder(QStringLiteral("Trips"), QStringLiteral("Archive")));
    }
    {
        Tracks tracks(root);
        QCOMPARE(tracks.gpsFilterSettings(QStringLiteral("Archive/morning.gpx")), filter);
        QVERIFY(tracks.removeTrackFile(QStringLiteral("Archive/morning.gpx")));
    }
    {
        Tracks tracks(root);
        QVERIFY(tracks.importGpx(QUrl::fromLocalFile(directory.filePath(QStringLiteral("morning.gpx"))),
                                 QStringLiteral("Archive")));
        QVERIFY(tracks.gpsFilterSettings(QStringLiteral("Archive/morning.gpx")).isEmpty());
    }
}

void MapViewTest::filtersDisplayedTrackWithoutStaleResults()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath(QStringLiteral("tracks"));
    const auto file = QStringLiteral("morning.gpx");
    const QVariantMap filter{{QStringLiteral("hdop"), 3.0}};
    Tracks tracks(root);
    QVERIFY(importFixture(directory, tracks));
    QCOMPARE(tracks.visibleSegments().size(), 2);
    auto started = std::make_shared<QSemaphore>();
    auto release = std::make_shared<QSemaphore>();
    auto active = std::make_shared<std::atomic<int>>(0);
    auto launches = std::make_shared<std::atomic<int>>(0);
    tracks.m_filterTestHook = [started, release, active, launches] {
        ++*active;
        if (++*launches == 1) {
            started->release();
            release->tryAcquire(1, 10000);
        }
        --*active;
    };
    QVERIFY(tracks.setGpsFilterSettings(file, {{QStringLiteral("hdop"), 1.0}}));
    QVERIFY(started->tryAcquire(1, 5000));
    QVERIFY(tracks.setGpsFilterSettings(file, filter));
    QCOMPARE(tracks.visibleSegments().first().points.size(), 4); // pending: original geometry
    QCOMPARE(launches->load(), 1);
    release->release();
    QTRY_COMPARE(tracks.visibleSegments().first().points.size(), 3);
    QCOMPARE(launches->load(), 2);
    QCOMPARE(active->load(), 0);
    tracks.m_filterTestHook = {};
    QVERIFY(tracks.setJoinSegments(0, true));
    QTRY_COMPARE(tracks.visibleSegments().size(), 1);
    QTRY_COMPARE(tracks.visibleSegments().first().points.size(), 5);
    QVERIFY(tracks.setJoinSegments(0, false));
    QTRY_COMPARE(tracks.visibleSegments().size(), 2);

    // Queued old results cannot undo a rapid change, hide, or deletion.
    QVERIFY(tracks.setGpsFilterSettings(file, {{QStringLiteral("hdop"), 1.0}}));
    QVERIFY(tracks.setGpsFilterSettings(file, filter));
    QVERIFY(tracks.setShownFiles({}));
    QTest::qWait(100);
    QVERIFY(tracks.visibleSegments().isEmpty());
    QVERIFY(tracks.setShownFiles({file}));
    QTRY_COMPARE(tracks.visibleSegments().first().points.size(), 3);
    {
        Tracks reopened(root);
        QCOMPARE(reopened.visibleSegments().first().points.size(), 4);
        QTRY_COMPARE(reopened.visibleSegments().first().points.size(), 3);
    }
    QVERIFY(tracks.setGpsFilterSettings(file, {{QStringLiteral("hdop"), 1.0}}));
    QVERIFY(tracks.removeTrackFile(file));
    QTest::qWait(100);
    QVERIFY(tracks.visibleSegments().isEmpty());
    QVERIFY(importFixture(directory, tracks));
    QCOMPARE(tracks.visibleSegments().first().points.size(), 4);

    QVERIFY(tracks.setGpsFilterSettings(file, filter));
    QVERIFY(QFile::remove(root + u'/' + file));
    // Re-trigger after source loss: retain the known original rather than disappearing.
    QVERIFY(tracks.setShownFiles({}));
    QVERIFY(tracks.setShownFiles({file}));
    QVERIFY(tracks.m_filterRunning);
    QTRY_VERIFY(!tracks.m_filterRunning);
    QCOMPARE(tracks.visibleSegments().first().points.size(), 4);
    // A replacement symlink must not cause an external GPX to be displayed.
    QVERIFY(QFile::link(directory.filePath(QStringLiteral("morning.gpx")), root + u'/' + file));
    QVERIFY(tracks.setShownFiles({}));
    QVERIFY(tracks.setShownFiles({file}));
    QVERIFY(tracks.m_filterRunning);
    QTRY_VERIFY(!tracks.m_filterRunning);
    QCOMPARE(tracks.visibleSegments().first().points.size(), 4);

    const QTemporaryDir routeDirectory;
    QVERIFY(routeDirectory.isValid());
    Tracks routeTracks(routeDirectory.filePath(QStringLiteral("tracks")));
    const QByteArray routeOnly = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><rte><rtept lat="1" lon="1"/><rtept lat="1" lon="1.1"/></rte></gpx>)";
    QVERIFY(importFixture(routeDirectory, routeTracks, routeOnly));
    QCOMPARE(routeTracks.visibleSegments().size(), 1);
    QVERIFY(routeTracks.setGpsFilterSettings(file, filter));
    QTRY_COMPARE(routeTracks.visibleSegments().size(), 1);
    QCOMPARE(routeTracks.visibleSegments().first().points.size(), 2);

    // Replace the source after parsing, before publication: never show old data.
    const QTemporaryDir replacementDirectory;
    QVERIFY(replacementDirectory.isValid());
    Tracks replacement(replacementDirectory.filePath("tracks"));
    QVERIFY(importFixture(replacementDirectory, replacement));
    auto loaded = std::make_shared<QSemaphore>();
    auto resume = std::make_shared<QSemaphore>();
    replacement.m_filterLoadedTestHook = [loaded, resume] {
        loaded->release();
        resume->tryAcquire(1, 10000);
    };
    QVERIFY(replacement.setGpsFilterSettings(file, filter));
    QVERIFY(loaded->tryAcquire(1, 5000));
    QVERIFY(QFile::remove(replacementDirectory.filePath("tracks/morning.gpx")));
    QVERIFY(QFile::copy(replacementDirectory.filePath("morning.gpx"),
                        replacementDirectory.filePath("tracks/morning.gpx")));
    resume->release();
    QTRY_VERIFY(!replacement.m_filterRunning);
    QCOMPARE(replacement.visibleSegments().first().points.size(), 4);
    replacement.m_filterLoadedTestHook = {};
    QVERIFY(replacement.setShownFiles({}));
    QVERIFY(replacement.setShownFiles({file}));
    QTRY_COMPARE(replacement.visibleSegments().first().points.size(), 3);

    // An empty successful filter is distinct from a failed read.
    QVERIFY(replacement.setGpsFilterSettings(file, {{QStringLiteral("hdop"), 0.1}}));
    QTRY_VERIFY(!replacement.m_filterRunning);
    QVERIFY(replacement.m_filteredSegments.contains(file));
    QVERIFY(replacement.visibleSegments().isEmpty());

    // A configured storage path can contain a symlink; children cannot.
    const QTemporaryDir linkedDirectory;
    QVERIFY(linkedDirectory.isValid());
    QVERIFY(QDir().mkpath(linkedDirectory.filePath("real")));
    QVERIFY(QFile::link(linkedDirectory.filePath("real"), linkedDirectory.filePath("alias")));
    Tracks linked(linkedDirectory.filePath("alias/tracks"));
    QVERIFY(importFixture(linkedDirectory, linked));
    QVERIFY(linked.setGpsFilterSettings(file, filter));
    QTRY_COMPARE(linked.visibleSegments().first().points.size(), 3);

    const QTemporaryDir infoDirectory;
    QVERIFY(infoDirectory.isValid());
    const QByteArray info = R"(<gpx version="1.1" creator="OsmAndRouterV2" xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net"><extensions><osmand:coloring_type>route_info_surface</osmand:coloring_type></extensions><trk><trkseg>
      <trkpt lat="0" lon="0"><hdop>1</hdop></trkpt><trkpt lat="0" lon=".001"><hdop>9</hdop></trkpt><trkpt lat="0" lon=".002"><hdop>1</hdop></trkpt>
      <extensions><osmand:route><osmand:segment startTrkptIdx="0" length="3" types="0"/></osmand:route>
      <osmand:types><osmand:type t="surface" v="gravel"/></osmand:types></extensions></trkseg></trk></gpx>)";
    Tracks infoTracks(infoDirectory.filePath("tracks"));
    QVERIFY(importFixture(infoDirectory, infoTracks, info));
    QVERIFY(infoTracks.setGpsFilterSettings(file, filter));
    QTRY_VERIFY(!infoTracks.m_filterRunning);
    QTRY_COMPARE(infoTracks.visibleSegments().size(), 1);
    const auto rendered = infoTracks.visibleSegments().first();
    QCOMPARE(rendered.points.size(), 2);
    QCOMPARE(rendered.originalIndices, (QList<int>{0, 2}));
    QCOMPARE(rendered.routeInfo.size(), 1);
    QCOMPARE(rendered.routeInfo.first().firstEdge, 0);
    QCOMPARE(rendered.routeInfo.first().endEdge, 2);

    // Empty and fully filtered earlier segments must not shift route metadata.
    const QTemporaryDir multiDirectory;
    QVERIFY(multiDirectory.isValid());
    const QByteArray multi = R"(<gpx version="1.1" creator="OsmAndRouterV2" xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net"><extensions><osmand:coloring_type>route_info_surface</osmand:coloring_type></extensions><trk>
      <trkseg/>
      <trkseg><trkpt lat="0" lon="0"><hdop>9</hdop></trkpt><trkpt lat="0" lon=".001"><hdop>9</hdop></trkpt></trkseg>
      <trkseg><trkpt lat="0" lon=".002"><hdop>1</hdop></trkpt><trkpt lat="0" lon=".003"><hdop>1</hdop></trkpt>
      <extensions><osmand:route><osmand:segment length="2" types="0"/></osmand:route><osmand:types><osmand:type t="surface" v="gravel"/></osmand:types></extensions></trkseg></trk>
      <rte><rtept lat="0" lon="0"><extensions><osmand:trkpt_idx>0</osmand:trkpt_idx></extensions></rtept><rtept lat="0" lon=".001"><extensions><osmand:trkpt_idx>1</osmand:trkpt_idx></extensions></rtept></rte>
      <rte><rtept lat="0" lon=".002"><extensions><osmand:trkpt_idx>0</osmand:trkpt_idx></extensions></rtept><rtept lat="0" lon=".003"><extensions><osmand:trkpt_idx>1</osmand:trkpt_idx></extensions></rtept></rte></gpx>)";
    Tracks multiTracks(multiDirectory.filePath("tracks"));
    QVERIFY(importFixture(multiDirectory, multiTracks, multi));
    QVERIFY(multiTracks.setGpsFilterSettings(file, filter));
    QTRY_VERIFY(!multiTracks.m_filterRunning);
    QTRY_COMPARE(multiTracks.visibleSegments().size(), 1);
    QCOMPARE(multiTracks.visibleSegments().first().routeInfo.size(), 1);

    const QTemporaryDir joinedDirectory;
    QVERIFY(joinedDirectory.isValid());
    QByteArray joinedInfo = info;
    const auto start = joinedInfo.indexOf("<trkseg>");
    const auto end = joinedInfo.indexOf("</trkseg>") + int(strlen("</trkseg>"));
    auto second = joinedInfo.mid(start, end - start);
    second.replace("lon=\".002\"", "lon=\".007\"");
    second.replace("lon=\".001\"", "lon=\".006\"");
    second.replace("lon=\"0\"", "lon=\".005\"");
    joinedInfo.insert(end, second);
    Tracks joinedTracks(joinedDirectory.filePath("tracks"));
    QVERIFY(importFixture(joinedDirectory, joinedTracks, joinedInfo));
    QVERIFY(joinedTracks.setJoinSegments(0, true));
    QVERIFY(joinedTracks.setGpsFilterSettings(file, filter));
    QTRY_VERIFY(!joinedTracks.m_filterRunning);
    QTRY_COMPARE(joinedTracks.visibleSegments().size(), 1);
    QCOMPARE(joinedTracks.visibleSegments().first().points.size(), 4);
    // Discontinuous segments cannot safely inherit joined road classification.
    QVERIFY(joinedTracks.visibleSegments().first().routeInfo.isEmpty());

    // A completely filtered middle segment must not assign its road metadata
    // to the joined edge, even when the remaining segments share an endpoint.
    const QTemporaryDir gapDirectory;
    QVERIFY(gapDirectory.isValid());
    QByteArray gapInfo = info;
    const auto firstEnd = gapInfo.indexOf("</trkseg>") + int(strlen("</trkseg>"));
    auto skipped = gapInfo.mid(start, firstEnd - start);
    skipped.replace("<hdop>1</hdop>", "<hdop>9</hdop>");
    auto connected = gapInfo.mid(start, firstEnd - start);
    connected.replace("lon=\".002\"", "lon=\".004\"");
    connected.replace("lon=\".001\"", "lon=\".003\"");
    connected.replace("lon=\"0\"", "lon=\".002\"");
    gapInfo.insert(firstEnd, skipped + connected);
    Tracks gapTracks(gapDirectory.filePath("tracks"));
    QVERIFY(importFixture(gapDirectory, gapTracks, gapInfo));
    QVERIFY(gapTracks.setJoinSegments(0, true));
    QVERIFY(gapTracks.setGpsFilterSettings(file, filter));
    QTRY_VERIFY(!gapTracks.m_filterRunning);
    QTRY_COMPARE(gapTracks.visibleSegments().size(), 1);
    QVERIFY(gapTracks.visibleSegments().first().routeInfo.isEmpty());
}

void MapViewTest::filtersGpxTrackPoints()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(directory, tracks));
    const auto source = tracks.document(0);
    QVERIFY(source);

    const auto limits = TrackFilter::limits(*source);
    QVERIFY(limits.speed && limits.altitude && limits.hdop);
    QCOMPARE(limits.altitude->minimum, -5);
    QCOMPARE(limits.altitude->maximum, 50);
    QCOMPARE(limits.hdop->maximum, 9);
    QCOMPARE(limits.hdop->minimum, 1);
    // Load separate documents because the imported GPX points are immutable.
    // Android floors the minimum and ceils the maximum of positive samples.
    const auto checkHdop = [](QByteArray data, double minimum, double maximum, bool expected) {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Tracks imported(dir.filePath(QStringLiteral("tracks")));
        QVERIFY(importFixture(dir, imported, data));
        const auto document = imported.document(0);
        QVERIFY(document);
        const auto range = TrackFilter::limits(*document).hdop;
        QCOMPARE(bool(range), expected);
        if (range) {
            QCOMPARE(range->minimum, minimum);
            QCOMPARE(range->maximum, maximum);
        }
    };
    QByteArray fractional = fixture;
    fractional.replace("<hdop>1</hdop>", "<hdop>1.4</hdop>");
    fractional.replace("<hdop>2</hdop>", "<hdop>1.4</hdop>");
    fractional.replace("<hdop>9</hdop>", "<hdop>1.4</hdop>");
    checkHdop(fractional, 1, 2, true);
    QByteArray belowOne = fractional;
    belowOne.replace("<hdop>1.4</hdop>", "<hdop>0.4</hdop>");
    checkHdop(belowOne, 0, 1, true);
    QByteArray noHdop = fractional;
    noHdop.replace("<hdop>1.4</hdop>", "<hdop>0</hdop>");
    checkHdop(noHdop, 0, 0, false);
    // Android parses HDOP into a float before analysis and filtering: these
    // values straddling 2 round to exactly 2, but NaN still fails a live filter.
    const QByteArray preciseHdop = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"><hdop>1.99999999</hdop></trkpt>
        <trkpt lat="0" lon="0.001"><hdop>2.00000001</hdop></trkpt>
        <trkpt lat="0" lon="0.002"/></trkseg></trk></gpx>)";
    QTemporaryDir preciseDirectory;
    QVERIFY(preciseDirectory.isValid());
    Tracks preciseTracks(preciseDirectory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(preciseDirectory, preciseTracks, preciseHdop));
    const auto preciseDocument = preciseTracks.document(0);
    QVERIFY(preciseDocument);
    const auto preciseLimits = TrackFilter::limits(*preciseDocument).hdop;
    QVERIFY(preciseLimits);
    QCOMPARE(preciseLimits->minimum, 2);
    QCOMPARE(preciseLimits->maximum, 2);
    TrackFilter::Options preciseOptions;
    preciseOptions.maximumHdop = 2;
    QCOMPARE(TrackFilter::apply(*preciseDocument, preciseOptions).retainedPoints, 2);
    // Android initializes the minimum to 99999 even if every elevation is higher.
    const QByteArray highElevation = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"><ele>100000</ele></trkpt>
        <trkpt lat="0" lon="0.001"><ele>100001</ele></trkpt></trkseg></trk></gpx>)";
    QTemporaryDir highDirectory;
    QVERIFY(highDirectory.isValid());
    Tracks highTracks(highDirectory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(highDirectory, highTracks, highElevation));
    const auto highDocument = highTracks.document(0);
    QVERIFY(highDocument);
    const auto highLimits = TrackFilter::limits(*highDocument).altitude;
    QVERIFY(highLimits);
    QCOMPARE(highLimits->minimum, 99999);
    QCOMPARE(highLimits->maximum, 100001);
    QCOMPARE(TrackFilter::apply(*source, {}).retainedPoints, 6);

    TrackFilter::Options smoothing;
    smoothing.smoothingMeters = 10;
    const auto smoothed = TrackFilter::apply(*source, smoothing);
    QCOMPARE(smoothed.inputPoints, 6);
    QCOMPARE(smoothed.retainedPoints, 5);
    const auto segments = smoothed.document->tracks.constFirst()->segments;
    QCOMPARE(segments.constFirst()->points.at(1)->elevation, 50);
    QCOMPARE(segments.constLast()->points.size(), 2);
    const auto originalSegment = source->tracks.constFirst()->segments.constFirst();
    QVERIFY(!originalSegment->extensions.isEmpty());
    QCOMPARE(segments.constFirst()->extensions, originalSegment->extensions);

    TrackFilter::Options constrained;
    constrained.maximumHdop = 2;
    constrained.speed = TrackFilter::Range{0, 2};
    constrained.altitude = TrackFilter::Range{-5, 5};
    const auto filtered = TrackFilter::apply(*source, constrained);
    QCOMPARE(filtered.retainedPoints, 4);
    QCOMPARE(filtered.document->tracks.constFirst()->segments.constFirst()->points.size(), 2);
    QCOMPARE(filtered.document->points.constFirst()->name, QStringLiteral("Trailhead"));
    QCOMPARE(source->tracks.constFirst()->segments.constFirst()->points.size(), 4);

    // An absent measurement disables that filter, rather than deleting the track.
    const QByteArray missing = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.001"/></trkseg></trk></gpx>)";
    QTemporaryDir missingDirectory;
    QVERIFY(missingDirectory.isValid());
    Tracks missingTracks(missingDirectory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(missingDirectory, missingTracks, missing));
    const auto missingDocument = missingTracks.document(0);
    QVERIFY(missingDocument);
    const auto missingLimits = TrackFilter::limits(*missingDocument);
    QVERIFY(!missingLimits.speed && !missingLimits.altitude && !missingLimits.hdop);
    TrackFilter::Options missingOptions;
    missingOptions.speed = TrackFilter::Range{1, 2};
    missingOptions.altitude = TrackFilter::Range{10, 20};
    missingOptions.maximumHdop = 1;
    QCOMPARE(TrackFilter::apply(*missingDocument, missingOptions).retainedPoints, 2);

    // Missing measurement criteria must not disable distance smoothing.
    const QByteArray missingWithMiddle = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.00001"/>
        <trkpt lat="0" lon="0.001"/></trkseg></trk></gpx>)";
    QTemporaryDir smoothingMissingDirectory;
    QVERIFY(smoothingMissingDirectory.isValid());
    Tracks smoothingMissingTracks(smoothingMissingDirectory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(smoothingMissingDirectory, smoothingMissingTracks, missingWithMiddle));
    const auto smoothingMissingDocument = smoothingMissingTracks.document(0);
    QVERIFY(smoothingMissingDocument);
    const auto smoothingMissingLimits = TrackFilter::limits(*smoothingMissingDocument);
    QVERIFY(!smoothingMissingLimits.speed && !smoothingMissingLimits.altitude && !smoothingMissingLimits.hdop);
    auto smoothingWithMissing = missingOptions;
    smoothingWithMissing.smoothingMeters = 10;
    const auto smoothingMissingResult = TrackFilter::apply(*smoothingMissingDocument, smoothingWithMissing);
    QCOMPARE(smoothingMissingResult.inputPoints, 3);
    QCOMPARE(smoothingMissingResult.retainedPoints, 2);
    const auto remaining = smoothingMissingResult.document->tracks.constFirst()->segments.constFirst()->points;
    QCOMPARE(remaining.constFirst()->position.longitude, 0.0);
    QCOMPARE(remaining.constLast()->position.longitude, 0.001);
    QCOMPARE(TrackFilter::apply(*smoothingMissingDocument, missingOptions).retainedPoints, 3);

    // Android does not analyze a single nonempty segment with just one point.
    const QByteArray singleton = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg/><trkseg><trkpt lat="0" lon="0"><ele>15</ele><hdop>2</hdop>
        <speed>3</speed></trkpt></trkseg></trk></gpx>)";
    QTemporaryDir singletonDirectory;
    QVERIFY(singletonDirectory.isValid());
    Tracks singletonTracks(singletonDirectory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(singletonDirectory, singletonTracks, singleton));
    const auto singletonDocument = singletonTracks.document(0);
    QVERIFY(singletonDocument);
    const auto singletonLimits = TrackFilter::limits(*singletonDocument);
    QVERIFY(!singletonLimits.speed && !singletonLimits.altitude && !singletonLimits.hdop);
    TrackFilter::Options singletonOptions;
    singletonOptions.speed = TrackFilter::Range{4, 5};
    singletonOptions.altitude = TrackFilter::Range{20, 30};
    singletonOptions.maximumHdop = 1;
    QCOMPARE(TrackFilter::apply(*singletonDocument, singletonOptions).retainedPoints, 1);
    QByteArray pair = singleton;
    pair.replace("</trkpt></trkseg>", "</trkpt><trkpt lat=\"0\" lon=\"0.001\"><ele>25</ele><hdop>3</hdop></trkpt></trkseg>");
    QTemporaryDir pairDirectory;
    QVERIFY(pairDirectory.isValid());
    Tracks pairTracks(pairDirectory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(pairDirectory, pairTracks, pair));
    const auto pairDocument = pairTracks.document(0);
    QVERIFY(pairDocument);
    const auto pairLimits = TrackFilter::limits(*pairDocument);
    QVERIFY(pairLimits.altitude && pairLimits.hdop);
    QCOMPARE(TrackFilter::apply(*pairDocument, singletonOptions).retainedPoints, 0);

    // The general analysis spans segment gaps, while singleton filtering uses
    // the original point speed and does not advance the attribute index.
    const QByteArray gaps = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"><time>2020-01-01T00:00:00Z</time></trkpt>
        <trkpt lat="0" lon="0"><time>2020-01-01T00:00:10Z</time></trkpt></trkseg>
        <trkseg><trkpt lat="0" lon="0.001"><time>2020-01-01T00:00:20Z</time></trkpt>
        <trkpt lat="0" lon="0.001"><time>2020-01-01T00:00:30Z</time></trkpt></trkseg></trk></gpx>)";
    QTemporaryDir gapDirectory;
    Tracks gapTracks(gapDirectory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(gapDirectory, gapTracks, gaps));
    const auto gapDocument = gapTracks.document(0);
    QVERIFY(gapDocument);
    QVERIFY(TrackFilter::limits(*gapDocument).speed);
    TrackFilter::Options slow;
    slow.speed = TrackFilter::Range{0, 1};
    QCOMPARE(TrackFilter::apply(*gapDocument, slow).retainedPoints, 3);

    QByteArray singletonGap = gaps;
    singletonGap.replace("</trkseg>\n        <trkseg>", "</trkseg>\n        <trkseg><trkpt lat=\"0\" lon=\"0.0005\"><time>2020-01-01T00:00:15Z</time></trkpt></trkseg>\n        <trkseg>");
    QTemporaryDir singletonGapDirectory;
    Tracks singletonGapTracks(singletonGapDirectory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(singletonGapDirectory, singletonGapTracks, singletonGap));
    const auto singletonGapDocument = singletonGapTracks.document(0);
    QVERIFY(singletonGapDocument);
    QCOMPARE(TrackFilter::apply(*singletonGapDocument, slow).retainedPoints, 3);

    // Missing times are zero in Android, so a later timed point obtains a
    // small derived speed; a following missing time produces no speed.
    const QByteArray missingTime = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"/>
        <trkpt lat="0" lon="0.001"><time>2020-01-01T00:00:00Z</time></trkpt>
        <trkpt lat="0" lon="0.002"/></trkseg></trk></gpx>)";
    QTemporaryDir missingTimeDirectory;
    Tracks missingTimeTracks(missingTimeDirectory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(missingTimeDirectory, missingTimeTracks, missingTime));
    const auto missingTimeDocument = missingTimeTracks.document(0);
    QVERIFY(missingTimeDocument);
    QVERIFY(TrackFilter::limits(*missingTimeDocument).speed);
    TrackFilter::Options positiveSpeed;
    positiveSpeed.speed = TrackFilter::Range{0.000000001, 1};
    QCOMPARE(TrackFilter::apply(*missingTimeDocument, positiveSpeed).retainedPoints, 1);

    // GPX fractional timestamps stay millisecond-precise through parsing and
    // Android's shared analysis derives speed using fractional seconds.
    const QByteArray fractionalTimes = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"><time>2020-01-01T00:00:00.000Z</time></trkpt>
        <trkpt lat="0" lon="0.001"><time>2020-01-01T00:00:00.500Z</time></trkpt>
        <trkpt lat="0" lon="0.002"><time>2020-01-01T00:00:02.000Z</time></trkpt></trkseg></trk></gpx>)";
    QTemporaryDir fractionalTimesDirectory;
    Tracks fractionalTimesTracks(fractionalTimesDirectory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(fractionalTimesDirectory, fractionalTimesTracks, fractionalTimes));
    const auto fractionalTimesDocument = fractionalTimesTracks.document(0);
    QVERIFY(fractionalTimesDocument);
    const auto fractionalPoints = fractionalTimesDocument->tracks.constFirst()->segments.constFirst()->points;
    QCOMPARE(fractionalPoints.size(), 3);
    QVERIFY(fractionalPoints.at(0)->timestamp.isValid());
    QVERIFY(fractionalPoints.at(1)->timestamp.isValid());
    QVERIFY(fractionalPoints.at(2)->timestamp.isValid());
    QCOMPARE(fractionalPoints.at(1)->timestamp.msecsTo(fractionalPoints.at(0)->timestamp), -500);
    QCOMPARE(fractionalPoints.at(1)->timestamp.msecsTo(fractionalPoints.at(2)->timestamp), 1500);
    const auto fractionalLimits = TrackFilter::limits(*fractionalTimesDocument);
    QVERIFY(fractionalLimits.speed);
    QCOMPARE(fractionalLimits.speed->maximum, 223.0);
    // Equidistant intervals derive about 222 m/s and 74 m/s respectively.
    // Disjoint filter bands prove those speeds feed the actual filter path.
    TrackFilter::Options halfSecondSpeed;
    halfSecondSpeed.speed = TrackFilter::Range{200, 250};
    const auto halfSecondResult = TrackFilter::apply(*fractionalTimesDocument, halfSecondSpeed);
    QCOMPARE(halfSecondResult.retainedPoints, 1);
    QCOMPARE(halfSecondResult.document->tracks.constFirst()->segments.constFirst()->points.constFirst()->timestamp,
             fractionalPoints.at(1)->timestamp);
    TrackFilter::Options oneAndHalfSecondSpeed;
    oneAndHalfSecondSpeed.speed = TrackFilter::Range{50, 100};
    const auto oneAndHalfSecondResult = TrackFilter::apply(*fractionalTimesDocument, oneAndHalfSecondSpeed);
    QCOMPARE(oneAndHalfSecondResult.retainedPoints, 1);
    QCOMPARE(oneAndHalfSecondResult.document->tracks.constFirst()->segments.constFirst()->points.constFirst()->timestamp,
             fractionalPoints.at(2)->timestamp);

    // Android stores speed as float, including singleton segments; a value
    // just above 1 in GPX rounds to exactly 1 before filtering.
    const QByteArray precision = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"><speed>1.00000001</speed></trkpt>
        <trkpt lat="0" lon="0.001"><speed>1.00000001</speed></trkpt></trkseg>
        <trkseg><trkpt lat="0" lon="0.002"><speed>1.00000001</speed></trkpt></trkseg></trk></gpx>)";
    QTemporaryDir precisionDirectory;
    Tracks precisionTracks(precisionDirectory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(precisionDirectory, precisionTracks, precision));
    const auto precisionDocument = precisionTracks.document(0);
    QVERIFY(precisionDocument);
    QVERIFY(TrackFilter::limits(*precisionDocument).speed);
    QCOMPARE(TrackFilter::apply(*precisionDocument, slow).retainedPoints, 3);
    TrackFilter::Options below;
    below.speed = TrackFilter::Range{0, 0.99};
    QCOMPARE(TrackFilter::apply(*precisionDocument, below).retainedPoints, 0);

    // Altitude attributes use float precision, while singletons use their own
    // value without advancing the shared general-analysis attribute index.
    const QByteArray altitudePrecision = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"><ele>1.00000001</ele></trkpt></trkseg>
        <trkseg><trkpt lat="0" lon="0.001"><ele>2</ele></trkpt>
        <trkpt lat="0" lon="0.002"><ele>1.00000001</ele></trkpt>
        <trkpt lat="0" lon="0.003"/></trkseg></trk></gpx>)";
    QTemporaryDir altitudePrecisionDirectory;
    Tracks altitudePrecisionTracks(altitudePrecisionDirectory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(altitudePrecisionDirectory, altitudePrecisionTracks, altitudePrecision));
    const auto altitudePrecisionDocument = altitudePrecisionTracks.document(0);
    QVERIFY(altitudePrecisionDocument);
    TrackFilter::Options altitudeAtOne;
    altitudeAtOne.altitude = TrackFilter::Range{1, 1};
    QCOMPARE(TrackFilter::apply(*altitudePrecisionDocument, altitudeAtOne).retainedPoints, 3);
    TrackFilter::Options altitudeBelowOne;
    altitudeBelowOne.altitude = TrackFilter::Range{0, 0.99};
    QCOMPARE(TrackFilter::apply(*altitudePrecisionDocument, altitudeBelowOne).retainedPoints, 0);
    QByteArray altitudeMissing = altitudePrecision;
    altitudeMissing.replace("<trkseg><trkpt lat=\"0\" lon=\"0\"><ele>1.00000001</ele></trkpt></trkseg>", "");
    QTemporaryDir altitudeMissingDirectory;
    Tracks altitudeMissingTracks(altitudeMissingDirectory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(altitudeMissingDirectory, altitudeMissingTracks, altitudeMissing));
    const auto altitudeMissingDocument = altitudeMissingTracks.document(0);
    QVERIFY(altitudeMissingDocument);
    QCOMPARE(TrackFilter::apply(*altitudeMissingDocument, altitudeAtOne).retainedPoints, 1);

    // Android initializes maxElevation to -100, so a track entirely at or
    // below that value does not enable its elevation filter.
    const QByteArray belowSea = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"><ele>-120</ele></trkpt>
        <trkpt lat="0" lon="0.001"><ele>-100</ele></trkpt></trkseg></trk></gpx>)";
    QTemporaryDir belowDirectory;
    QVERIFY(belowDirectory.isValid());
    Tracks belowTracks(belowDirectory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(belowDirectory, belowTracks, belowSea));
    const auto belowDocument = belowTracks.document(0);
    QVERIFY(belowDocument);
    QVERIFY(!TrackFilter::limits(*belowDocument).altitude);
    QCOMPARE(TrackFilter::apply(*belowDocument, missingOptions).retainedPoints, 2);

    QByteArray aboveSentinel = belowSea;
    aboveSentinel.replace("<ele>-100</ele>", "<ele>-99</ele>");
    QTemporaryDir aboveDirectory;
    QVERIFY(aboveDirectory.isValid());
    Tracks aboveTracks(aboveDirectory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(aboveDirectory, aboveTracks, aboveSentinel));
    const auto aboveDocument = aboveTracks.document(0);
    QVERIFY(aboveDocument);
    QVERIFY(TrackFilter::limits(*aboveDocument).altitude);
    QCOMPARE(TrackFilter::limits(*aboveDocument).altitude->minimum, -120);
    QCOMPARE(TrackFilter::apply(*aboveDocument, missingOptions).retainedPoints, 0);

    // A criterion with some data still filters missing or out-of-range points.
    const QByteArray mixed = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"><ele>15</ele></trkpt>
        <trkpt lat="0" lon="0.001"><ele>25</ele></trkpt></trkseg></trk></gpx>)";
    QTemporaryDir mixedDirectory;
    QVERIFY(mixedDirectory.isValid());
    Tracks mixedTracks(mixedDirectory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(mixedDirectory, mixedTracks, mixed));
    const auto mixedDocument = mixedTracks.document(0);
    QVERIFY(mixedDocument);
    QCOMPARE(TrackFilter::apply(*mixedDocument, missingOptions).retainedPoints, 1);

    // Each unavailable criterion must be ignored independently, without
    // disabling a different criterion for which measurements are present.
    const auto checkOnlyAvailable = [](const QByteArray &points, const TrackFilter::Options &active,
                                       bool speed, bool altitude, bool hdop) {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Tracks imported(dir.filePath(QStringLiteral("tracks")));
        const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg>)"
            + points + "</trkseg></trk></gpx>";
        QVERIFY(importFixture(dir, imported, gpx));
        const auto document = imported.document(0);
        QVERIFY(document);
        const auto available = TrackFilter::limits(*document);
        QCOMPARE(bool(available.speed), speed);
        QCOMPARE(bool(available.altitude), altitude);
        QCOMPARE(bool(available.hdop), hdop);
        QCOMPARE(TrackFilter::apply(*document, active).retainedPoints, 1);
        auto all = active;
        if (!speed)
            all.speed = TrackFilter::Range{100, 200};
        if (!altitude)
            all.altitude = TrackFilter::Range{100, 200};
        if (!hdop)
            all.maximumHdop = 0.1;
        QCOMPARE(TrackFilter::apply(*document, all).retainedPoints, 1);
    };
    TrackFilter::Options speedOnly;
    speedOnly.speed = TrackFilter::Range{0, 0.1};
    checkOnlyAvailable(R"(<trkpt lat="0" lon="0"><time>2020-01-01T00:00:00Z</time></trkpt>
        <trkpt lat="0" lon="0.001"><time>2020-01-01T00:00:10Z</time></trkpt>)",
                       speedOnly, true, false, false);
    TrackFilter::Options altitudeOnly;
    altitudeOnly.altitude = TrackFilter::Range{10, 20};
    checkOnlyAvailable(R"(<trkpt lat="0" lon="0"><ele>15</ele></trkpt>
        <trkpt lat="0" lon="0.001"><ele>25</ele></trkpt>)", altitudeOnly, false, true, false);
    TrackFilter::Options hdopOnly;
    hdopOnly.maximumHdop = 2;
    checkOnlyAvailable(R"(<trkpt lat="0" lon="0"><hdop>1</hdop></trkpt>
        <trkpt lat="0" lon="0.001"><hdop>3</hdop></trkpt>)", hdopOnly, false, false, true);
}

void MapViewTest::savesFilteredTrackCopy()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(path);
    auto sourceFixture = fixture;
    sourceFixture.replace("xmlns:demo=\"https://example.test/gpx\"",
        "xmlns:demo=\"https://example.test/gpx\" "
        "xmlns:osmand=\"https://osmand.net/docs/technical/osmand-file-formats/osmand-gpx\"");
    sourceFixture.replace("</gpx>",
        "<extensions>"
        "<osmand:smoothing_threshold>77</osmand:smoothing_threshold>"
        "<osmand:min_filter_speed>88</osmand:min_filter_speed>"
        "<osmand:max_filter_speed>99</osmand:max_filter_speed>"
        "<osmand:min_filter_altitude>111</osmand:min_filter_altitude>"
        "<osmand:max_filter_altitude>222</osmand:max_filter_altitude>"
        "<osmand:max_filter_hdop>333</osmand:max_filter_hdop>"
        "<demo:max_filter_hdop>vendor-value</demo:max_filter_hdop>"
        "<demo:surface>basalt</demo:surface>"
        "</extensions></gpx>");
    QVERIFY(sourceFixture.contains("<osmand:max_filter_hdop>333</osmand:max_filter_hdop>"));
    QVERIFY(importFixture(directory, tracks, sourceFixture));
    const auto originalName = QStringLiteral("morning.gpx");
    const auto copyName = QStringLiteral("Precise fixes");
    const auto plainCopyName = QStringLiteral("Unfiltered options");
    QFile original(path + QLatin1Char('/') + originalName);
    QVERIFY(original.open(QIODevice::ReadOnly));
    const auto originalBytes = original.readAll();
    original.close();

    const QVariantMap options{
        {QStringLiteral("smoothing"), 17},
        {QStringLiteral("speed"), QVariantList{0.12345678901234567, 123.45678901234567}},
        {QStringLiteral("altitude"), QVariantList{-5.123456789012345, 50.123456789012345}},
        {QStringLiteral("hdop"), 9.2345678901234567}
    };
    QCOMPARE(tracks.previewGpsFilter(originalName, options).value(QStringLiteral("retained")).toInt(), 1);
    QVERIFY(tracks.previewGpsFilter(originalName, {{QStringLiteral("smoothing"), 101}}).isEmpty());
    QVERIFY(!tracks.saveFilteredTrack(originalName, QStringLiteral("morning"), options));
    QVERIFY(!tracks.saveFilteredTrack(originalName, copyName, {{QStringLiteral("hdop"), 0.1}}));
    const auto copyFile = copyName + QStringLiteral(".gpx");
    QFile competingCopy(QDir(path).filePath(copyFile));
    const auto competingBytes = QByteArrayLiteral("another writer's file");
    tracks.m_filteredCopyPublishTestHook = [&] {
        QVERIFY(competingCopy.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        QCOMPARE(competingCopy.write(competingBytes), competingBytes.size());
        competingCopy.close();
    };
    QVERIFY(!tracks.saveFilteredTrack(originalName, copyName, options));
    tracks.m_filteredCopyPublishTestHook = {};
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(!tracks.error().isEmpty());
    QVERIFY(competingCopy.open(QIODevice::ReadOnly));
    QCOMPARE(competingCopy.readAll(), competingBytes);
    competingCopy.close();
    QVERIFY(original.open(QIODevice::ReadOnly));
    QCOMPARE(original.readAll(), originalBytes);
    original.close();
    QVERIFY(competingCopy.remove());
    QVERIFY(QDir(path).entryList({QStringLiteral(".osmlin-filtered-*")},
                                QDir::Files | QDir::Hidden).isEmpty());
    QVERIFY(tracks.saveFilteredTrack(originalName, copyName, options));
    const int copyRow = tracks.rowForFile(copyFile);
    QVERIFY(copyRow >= 0);
    QCOMPARE(tracks.data(tracks.index(copyRow, 0), Tracks::Name).toString(), copyName);
    QVERIFY(!tracks.saveFilteredTrack(originalName, copyName, options));
    QVERIFY(tracks.saveFilteredTrack(originalName, plainCopyName, {}));
    QCOMPARE(tracks.rowCount(), 3);

    Tracks reopened(path);
    const auto copy = reopened.document(reopened.rowForFile(copyName + QStringLiteral(".gpx")));
    QVERIFY(copy);
    QCOMPARE(TrackFilter::apply(*copy, {}).retainedPoints, 1);
    const auto extensions = copy->getValues();
    QCOMPARE(extensions.value(QStringLiteral("smoothing_threshold")).toString(), QStringLiteral("17"));
    QCOMPARE(extensions.value(QStringLiteral("min_filter_speed")).toString(),
             QString::number(0.12345678901234567, 'g', 17));
    QCOMPARE(extensions.value(QStringLiteral("max_filter_speed")).toString(),
             QString::number(123.45678901234567, 'g', 17));
    QCOMPARE(extensions.value(QStringLiteral("min_filter_altitude")).toString(),
             QString::number(-5.123456789012345, 'g', 17));
    QCOMPARE(extensions.value(QStringLiteral("max_filter_altitude")).toString(),
             QString::number(50.123456789012345, 'g', 17));
    QCOMPARE(extensions.value(QStringLiteral("max_filter_hdop")).toString(),
             QString::number(9.2345678901234567, 'g', 17));
    QCOMPARE(extensions.value(QStringLiteral("min_filter_speed")).toString().toDouble(), 0.12345678901234567);
    QCOMPARE(extensions.value(QStringLiteral("max_filter_speed")).toString().toDouble(), 123.45678901234567);
    QCOMPARE(extensions.value(QStringLiteral("min_filter_altitude")).toString().toDouble(), -5.123456789012345);
    QCOMPARE(extensions.value(QStringLiteral("max_filter_altitude")).toString().toDouble(), 50.123456789012345);
    QCOMPARE(extensions.value(QStringLiteral("max_filter_hdop")).toString().toDouble(), 9.2345678901234567);
    bool keptVendorCollision = false;
    bool keptVendorExtension = false;
    for (const auto &extension : copy->extensions) {
        if (extension->prefix == QStringLiteral("demo") && extension->name == QStringLiteral("max_filter_hdop"))
            keptVendorCollision = extension->value == QStringLiteral("vendor-value");
        if (extension->prefix == QStringLiteral("demo") && extension->name == QStringLiteral("surface"))
            keptVendorExtension = extension->value == QStringLiteral("basalt");
    }
    QVERIFY(keptVendorCollision);
    QVERIFY(keptVendorExtension);

    const auto plainCopy = reopened.document(reopened.rowForFile(plainCopyName + QStringLiteral(".gpx")));
    QVERIFY(plainCopy);
    bool foundSmoothingDefault = false;
    for (const auto &extension : plainCopy->extensions) {
        if (extension->prefix == QStringLiteral("osmand")
            && extension->name == QStringLiteral("smoothing_threshold")) {
            foundSmoothingDefault = extension->value == QStringLiteral("0");
        }
    }
    QVERIFY(foundSmoothingDefault);
    for (const auto &extension : plainCopy->extensions) {
        if (extension->prefix == QStringLiteral("osmand")) {
            QVERIFY(extension->name != QStringLiteral("min_filter_speed"));
            QVERIFY(extension->name != QStringLiteral("max_filter_speed"));
            QVERIFY(extension->name != QStringLiteral("min_filter_altitude"));
            QVERIFY(extension->name != QStringLiteral("max_filter_altitude"));
            QVERIFY(extension->name != QStringLiteral("max_filter_hdop"));
        }
    }
    QCOMPARE(copy->points.constFirst()->name, QStringLiteral("Trailhead"));
    QVERIFY(original.open(QIODevice::ReadOnly));
    QCOMPARE(original.readAll(), originalBytes);
    original.close();

    // A dialog retaining the old path must not create a copy after a rename.
    QCOMPARE(tracks.renameTrack(tracks.rowForFile(originalName), QStringLiteral("renamed")),
             QStringLiteral("renamed"));
    const auto renamed = QStringLiteral("renamed.gpx");
    const auto retryName = QStringLiteral("Retry after rename");
    QVERIFY(!tracks.saveFilteredTrack(originalName, retryName, options));
    QVERIFY(!QFileInfo::exists(path + QLatin1Char('/') + retryName + QStringLiteral(".gpx")));
    QVERIFY(tracks.saveFilteredTrack(renamed, retryName, options));
    const auto retryPath = path + QLatin1Char('/') + retryName + QStringLiteral(".gpx");
    QFile retry(retryPath);
    QVERIFY(retry.open(QIODevice::ReadOnly));
    const auto retryBytes = retry.readAll();
    QVERIFY(!retryBytes.isEmpty());
    retry.close();

    QVERIFY(tracks.removeTrackFile(renamed));
    const auto deletedRetry = QStringLiteral("Retry after delete");
    QVERIFY(!tracks.saveFilteredTrack(renamed, deletedRetry, options));
    QVERIFY(!QFileInfo::exists(path + QLatin1Char('/') + deletedRetry + QStringLiteral(".gpx")));
    QVERIFY(retry.open(QIODevice::ReadOnly));
    QCOMPARE(retry.readAll(), retryBytes);

    const auto trips = QStringLiteral("Trips");
    const auto nested = QStringLiteral("Trips/Day");
    QVERIFY(tracks.createFolder({}, trips));
    QVERIFY(tracks.createFolder(trips, QStringLiteral("Day")));
    const auto name = QStringLiteral("Precise fixes");
    const auto rootCopy = QStringLiteral("Retry after rename.gpx");
    QCOMPARE(tracks.filteredTrackNameError(rootCopy, name, {}),
             QStringLiteral("A track with that name already exists."));
    QVERIFY(tracks.filteredTrackNameError(rootCopy, name, nested).isEmpty());
    for (const auto &unavailable : {QStringLiteral("../escape"), QStringLiteral("missing")}) {
        QCOMPARE(tracks.filteredTrackNameError(rootCopy, name, unavailable),
                 QStringLiteral("The destination track folder is unavailable."));
        QVERIFY(!tracks.saveFilteredTrack(rootCopy, name, {}, unavailable));
    }
    QVERIFY(tracks.saveFilteredTrack(rootCopy, name, {}, nested));
    QVERIFY(!tracks.saveFilteredTrack(rootCopy, name, {}, nested));
    const auto nestedFile = QStringLiteral("Trips/Day/Precise fixes.gpx");
    const auto nestedCopy = QStringLiteral("Trips/Day/same-folder.gpx");
    QFile competingNestedCopy(QDir(path).filePath(nestedCopy));
    tracks.m_filteredCopyPublishTestHook = [&] {
        QVERIFY(competingNestedCopy.open(QIODevice::WriteOnly | QIODevice::NewOnly));
        QCOMPARE(competingNestedCopy.write(competingBytes), competingBytes.size());
        competingNestedCopy.close();
    };
    QVERIFY(!tracks.saveFilteredTrack(rootCopy, QStringLiteral("same-folder"), {}, nested));
    tracks.m_filteredCopyPublishTestHook = {};
    QCOMPARE(tracks.error(), QStringLiteral("A track with that name already exists."));
    QVERIFY(competingNestedCopy.open(QIODevice::ReadOnly));
    QCOMPARE(competingNestedCopy.readAll(), competingBytes);
    competingNestedCopy.close();
    QVERIFY(competingNestedCopy.remove());
    QVERIFY(tracks.saveFilteredTrack(nestedFile, QStringLiteral("same-folder"), {}));
    Tracks reopenedFolders(path);
    QVERIFY(reopenedFolders.rowForFile(nestedFile) >= 0);
    QVERIFY(reopenedFolders.rowForFile(nestedCopy) >= 0);
}

void MapViewTest::filtersTrackWithTouch()
{
    using namespace MapViewTestSupport;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(directory, tracks));
    QVERIFY(tracks.createFolder({}, QStringLiteral("Trips")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 640},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);

    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QVERIFY(!tracks.importGpx(QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing.gpx")))));
    auto *error = item("tracksError");
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), tracks.error());
    const auto tap = [&](const QPoint &position) {
        QVERIFY(QRect(QPoint(), window->size()).contains(position));
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    tap(item("trackEntry")->mapToScene(QPointF(40, item("trackEntry")->height() / 2)).toPoint());
    QTRY_VERIFY(item("openTrackGpsFilter") && item("openTrackGpsFilter")->isVisible());
    waitForLayers(window);
    QVERIFY(!window->grabWindow().isNull());
    tap(sceneCenter(item("openTrackGpsFilter")));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("trackGpsFilterDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *slider = item("gpsFilterSmoothing");
    QVERIFY(slider && slider->isVisible());
    auto *smoothingDescription = item("gpsFilterSmoothingDescription");
    QVERIFY(smoothingDescription && smoothingDescription->isVisible());
    QVERIFY(smoothingDescription->property("text").toString().contains(QStringLiteral("oversimplify")));
    auto *scroll = item("gpsFilterScroll");
    QVERIFY(scroll);
    auto *flick = scroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(flick && flick->property("atYEnd").isValid());
    for (const auto *key : {"speed", "altitude"}) {
        const QByteArray toggleName = QByteArray("gpsFilterEnable-") + key;
        const QByteArray descriptionName = QByteArray("gpsFilterDescription-") + key;
        auto *toggle = item(toggleName.constData());
        auto *description = item(descriptionName.constData());
        QVERIFY(toggle && toggle->isVisible());
        QVERIFY(description && !description->isVisible());
        tap(sceneCenter(toggle));
        QTRY_VERIFY(toggle->property("checked").toBool());
        QTRY_VERIFY(description->isVisible());
        QVERIFY(description->property("text").toString().contains(QStringLiteral("selected range")));
        QVERIFY(!window->grabWindow().isNull());
        tap(sceneCenter(toggle));
        QTRY_VERIFY(!toggle->property("checked").toBool());
        QTRY_VERIFY(!description->isVisible());
    }
    auto *hdopToggle = item("gpsFilterEnable-hdop");
    QVERIFY(hdopToggle && hdopToggle->isVisible());
    auto *hdopDescription = item("gpsFilterDescription-hdop");
    QVERIFY(hdopDescription && !hdopDescription->isVisible());
    tap(sceneCenter(hdopToggle));
    QTRY_VERIFY(hdopToggle->property("checked").toBool());
    QTRY_VERIFY(hdopDescription->isVisible());
    QTRY_VERIFY(item("gpsFilterAvailableRange-hdop") && item("gpsFilterAvailableRange-hdop")->isVisible());
    auto *availableRange = item("gpsFilterAvailableRange-hdop");
    QCOMPARE(availableRange->property("text").toString(),
             QStringLiteral("Available range: 1.00 to 9.00"));
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter-guidance.png"));
    auto *hdopMaximum = item("gpsFilterMaximum-hdop");
    QVERIFY(hdopMaximum && hdopMaximum->setProperty("text", QStringLiteral("0.1")));
    QVERIFY(QMetaObject::invokeMethod(dialog, "refresh"));
    auto *summary = item("gpsFilterSummary");
    QVERIFY(summary && summary->isVisible());
    QTRY_COMPARE(summary->property("text").toString(), QStringLiteral("0 of 6 track points kept"));
    auto *emptyCopyName = item("gpsFilterCopyName");
    QVERIFY(emptyCopyName);
    QCOMPARE(emptyCopyName->property("validationError").toString(), QString());
    auto *emptySave = item("saveFilteredTrack");
    QVERIFY(emptySave && !emptySave->isEnabled());
    tap(sceneCenter(hdopToggle));
    QTRY_VERIFY(!hdopDescription->isVisible());
    waitForLayers(window);
    QVERIFY(!window->grabWindow().isNull());
    auto *handle = qobject_cast<QQuickItem *>(slider->property("handle").value<QObject *>());
    QVERIFY(handle && handle->isVisible());
    const QPoint start = sceneCenter(handle);
    const QPoint end = sceneCenter(slider);
    QVERIFY(QRect(QPoint(), window->size()).contains(start));
    QVERIFY(QRect(QPoint(), window->size()).contains(end));
    auto drag = QTest::touchEvent(window, touch, false);
    drag.press(0, start, window).commit();
    drag.move(0, (start + end) / 2, window).commit();
    drag.move(0, end, window).commit();
    drag.release(0, end, window).commit();
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter.png"));
    QTRY_VERIFY(slider->property("value").toDouble() > 25);
    QTRY_VERIFY(item("gpsFilterSummary")->property("text").toString().startsWith(QStringLiteral("4 of 6")));
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter.png"));
    auto *save = item("saveFilteredTrack");
    QVERIFY(save && save->isVisible() && save->isEnabled());
    const auto scrollToBottom = [&] {
        if (flick->property("atYEnd").toBool())
            return;
        const QPoint top = flick->mapToScene({flick->width() * 0.9, flick->height() * 0.2}).toPoint();
        const QPoint bottom = flick->mapToScene({flick->width() * 0.9, flick->height() * 0.8}).toPoint();
        auto swipe = QTest::touchEvent(window, touch, false);
        swipe.press(0, bottom, window).commit();
        for (int step = 1; step <= 8; ++step) {
            QTest::qWait(16);
            swipe.move(0, bottom + (top - bottom) * step / 8, window).commit();
        }
        swipe.release(0, top, window).commit();
        QTRY_VERIFY(flick->property("atYEnd").toBool() && !flick->property("moving").toBool());
    };
    scrollToBottom();
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter-bottom.png"));
    auto *copyName = item("gpsFilterCopyName");
    QVERIFY(copyName);
    QCOMPARE(copyName->property("text").toString(), QStringLiteral("morning-copy"));
    QVERIFY(copyName->setProperty("text", QStringLiteral("morning")));
    auto *copyError = item("gpsFilterError");
    QTRY_VERIFY(copyError && copyError->isVisible());
    QTRY_VERIFY(!save->isEnabled());
    auto *accessibleCopyError = QAccessible::queryAccessibleInterface(copyError);
    QVERIFY(accessibleCopyError);
    QCOMPARE(accessibleCopyError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleCopyError->text(QAccessible::Name),
             QStringLiteral("A track with that name already exists."));
    QCOMPARE(tracks.rowCount(), 1);
    scrollToBottom();
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter-copy-name-error.png"));

    for (const auto &invalid : {QStringLiteral("  "), QStringLiteral("../invalid")}) {
        QVERIFY(copyName->setProperty("text", invalid));
        QTRY_COMPARE(copyError->property("text").toString(), QStringLiteral("Enter a valid track name."));
        QVERIFY(!save->isEnabled());
    }

    // A file added after editing the name is still rejected at save time.
    QVERIFY(copyName->setProperty("text", QStringLiteral("late collision")));
    QTRY_VERIFY(save->isEnabled() && !copyError->isVisible());
    QFile lateCollision(directory.filePath(QStringLiteral("tracks/late collision.gpx")));
    QVERIFY(lateCollision.open(QIODevice::WriteOnly));
    QCOMPARE(lateCollision.write("existing file"), 13);
    lateCollision.close();
    scrollToBottom();
    tap(sceneCenter(save));
    QTRY_VERIFY(copyError->isVisible());
    QCOMPARE(accessibleCopyError->text(QAccessible::Name), tracks.error());
    QCOMPARE(tracks.error(), QStringLiteral("A track with that name already exists."));
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(lateCollision.open(QIODevice::ReadOnly));
    QCOMPARE(lateCollision.readAll(), QByteArrayLiteral("existing file"));
    lateCollision.close();
    QVERIFY(lateCollision.remove());

    QVERIFY(copyName->setProperty("text", QStringLiteral("morning")));
    QTRY_VERIFY(!save->isEnabled() && copyError->isVisible());
    scrollToBottom();
    auto *destination = item("gpsFilterCopyDestination");
    QVERIFY(destination && destination->isVisible());
    auto *accessibleDestination = QAccessible::queryAccessibleInterface(destination);
    QVERIFY(accessibleDestination);
    QCOMPARE(accessibleDestination->text(QAccessible::Name), QStringLiteral("Destination"));
    auto *popup = destination->property("popup").value<QObject *>();
    QVERIFY(popup);
    tap(sceneCenter(destination));
    QTRY_VERIFY(popup->property("visible").toBool());
    auto *choices = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(choices);
    QTRY_VERIFY(sceneItem(choices, QStringLiteral("gpsFilterDestination-Trips")));
    tap(sceneCenter(sceneItem(choices, QStringLiteral("gpsFilterDestination-Trips"))));
    QTRY_COMPARE(destination->property("currentValue").toString(), QStringLiteral("Trips"));
    QTRY_VERIFY(save->isEnabled() && !copyError->isVisible());
    scrollToBottom();
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter-copy-destination.png"));

    auto *newFolder = item("gpsFilterOpenNewFolder");
    QVERIFY(newFolder && newFolder->isVisible());
    tap(sceneCenter(newFolder));
    auto *newFolderDialog = window->findChild<QObject *>(QStringLiteral("gpsFilterNewFolderDialog"));
    QVERIFY(newFolderDialog);
    QTRY_VERIFY(newFolderDialog->property("opened").toBool());
    auto *folderName = item("gpsFilterNewFolderName");
    auto *createFolder = item("gpsFilterCreateFolder");
    auto *folderError = item("gpsFilterFolderError");
    QVERIFY(folderName && createFolder && folderError);
    auto *accessibleFolderError = QAccessible::queryAccessibleInterface(folderError);
    QVERIFY(accessibleFolderError);
    QCOMPARE(accessibleFolderError->role(), QAccessible::AlertMessage);
    QVERIFY(folderName->setProperty("text", QStringLiteral("../escape")));
    tap(sceneCenter(createFolder));
    QTRY_VERIFY(folderError->isVisible());
    QCOMPARE(accessibleFolderError->text(QAccessible::Name),
             QStringLiteral("Enter a valid track folder name."));
    QCOMPARE(destination->property("currentValue").toString(), QStringLiteral("Trips"));
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter-new-folder-error.png"));
    QVERIFY(folderName->setProperty("text", QStringLiteral("Trips")));
    QTRY_VERIFY(!folderError->isVisible());
    tap(sceneCenter(createFolder));
    QTRY_VERIFY(folderError->isVisible());
    QCOMPARE(accessibleFolderError->text(QAccessible::Name),
             QStringLiteral("Could not create the folder. The name may already be in use."));
    QCOMPARE(destination->property("currentValue").toString(), QStringLiteral("Trips"));
    QVERIFY(folderName->setProperty("text", QStringLiteral("  New trip  ")));
    QTRY_VERIFY(!folderError->isVisible());
    tap(sceneCenter(createFolder));
    QTRY_VERIFY(!newFolderDialog->property("visible").toBool());
    QTRY_COMPARE(destination->property("currentValue").toString(), QStringLiteral("New trip"));
    QVERIFY(tracks.folders().contains(QStringLiteral("New trip")));
    scrollToBottom();
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter-new-folder-selected.png"));
    tap(sceneCenter(save));
    QTRY_COMPARE(tracks.rowCount(), 2);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(tracks.rowForFile(QStringLiteral("New trip/morning.gpx")) >= 0);

    const auto importAndOpen = [&](const QString &name, const QByteArray &points) {
        QFile source(directory.filePath(name + QStringLiteral(".gpx")));
        QVERIFY(source.open(QIODevice::WriteOnly));
        const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg>)"
            + points + "</trkseg></trk></gpx>";
        QCOMPARE(source.write(gpx), gpx.size());
        source.close();
        QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
        QVERIFY(QMetaObject::invokeMethod(dialog, "start", Q_ARG(QString, name + QStringLiteral(".gpx")),
                                          Q_ARG(QString, name)));
        QTRY_VERIFY(dialog->property("opened").toBool());
    };
    const auto checkAvailability = [&](const QByteArray &key, bool available) {
        const auto *label = item((QByteArray("gpsFilterNoData-") + key).constData());
        const auto *toggle = item((QByteArray("gpsFilterEnable-") + key).constData());
        QVERIFY(label && toggle);
        QCOMPARE(label->isVisible(), !available);
        QCOMPARE(toggle->isVisible(), available);
        if (!available)
            QVERIFY(label->property("text").toString().endsWith(QStringLiteral(": No data")));
    };
    importAndOpen(QStringLiteral("no-data"), R"(<trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.001"/>)");
    for (const auto *key : {"speed", "altitude", "hdop"})
        checkAvailability(key, false);
    QVERIFY(slider->isVisible());
    QCOMPARE(dialog->property("summary").toMap().value(QStringLiteral("retained")).toInt(), 2);
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter-no-data.png"));
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());

    importAndOpen(QStringLiteral("altitude-only"),
                  R"(<trkpt lat="0" lon="0"><ele>4</ele></trkpt><trkpt lat="0" lon="0.001"><ele>7</ele></trkpt>)");
    checkAvailability("speed", false);
    checkAvailability("altitude", true);
    checkAvailability("hdop", false);
    QCOMPARE(dialog->property("summary").toMap().value(QStringLiteral("retained")).toInt(), 2);
    saveScreenshot(window, QStringLiteral("phone-track-gps-filter-mixed-data.png"));
}
