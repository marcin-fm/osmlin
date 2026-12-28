#include <OsmAndCore/QtExtensions.h>
#include "tracks/rendering/TrackDisplayCoordinator.h"
#include <OsmAndCore/GpxDocument.h>

#include "MapViewTest.h"
#include "tracks/filter/TrackFilter.h"
#include "tracks/Tracks.h"
#include "TrackFilterTestFixture.h"
#include "TrackFilterReentryTest.h"

#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <QtTest>
#include <atomic>
#include <utility>

using namespace TrackFilterTestSupport;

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
    const auto source = tracks.document(0);
    QVERIFY(source);
    TrackFilter::Options options;
    options.maximumHdop = 2.0;
    const auto preview = TrackFilter::apply(*source, options);
    const auto saved = TrackFilter::applyForSavedCopy(*source, options);
    QCOMPARE(preview.retainedPoints, saved.retainedPoints);
    QStringList savedHdop;
    for (const auto &extension : saved.document->extensions) {
        if (extension->prefix == QStringLiteral("osmand")
            && extension->name == QStringLiteral("max_filter_hdop"))
            savedHdop.append(extension->value);
    }
    QCOMPARE(savedHdop, QStringList{QStringLiteral("2")});
    QCOMPARE(source->extensions, preview.document->extensions);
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

void MapViewTest::filterVisibilityReentrantHide()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importFixture(directory, tracks));
    const QString file = QStringLiteral("morning.gpx");
    QVERIFY(tracks.setGpsFilterSettings(file, {{QStringLiteral("hdop"), 3.0}}));
    QTRY_VERIFY(!tracks.m_display->filterForTesting().running());
    QCOMPARE(tracks.visibleSegments().first().points.size(), 3);
    QCOMPARE(tracks.visibleWaypointPins().size(), 1);

    auto launches = std::make_shared<std::atomic<int>>(0);
    tracks.m_display->filterForTesting().m_testHook = [launches] { ++*launches; };
    QStringList events;
    bool hide = true;
    bool hidden = false;
    connect(&tracks, &Tracks::visibilityChanged, &tracks, [&] {
        const auto segments = tracks.visibleSegments();
        events.append(QStringLiteral("visibility:%1:%2")
                          .arg(segments.isEmpty() ? 0 : segments.first().points.size())
                          .arg(tracks.visibleWaypointPins().size()));
        if (std::exchange(hide, false)) {
            hidden = tracks.setShownFiles({});
            events.append(QStringLiteral("after-hide:%1:%2")
                              .arg(tracks.visibleSegments().size())
                              .arg(tracks.visibleWaypointPins().size()));
        }
    });
    QVERIFY(tracks.setGpsFilterSettings(file, {{QStringLiteral("hdop"), 1.0}}));
    QVERIFY(hidden);
    QCOMPARE(events, (QStringList{QStringLiteral("visibility:4:1"),
                                  QStringLiteral("visibility:0:0"),
                                  QStringLiteral("after-hide:0:0"),
                                  QStringLiteral("visibility:0:0")}));
    QCOMPARE(launches->load(), 0);
    QVERIFY(!tracks.m_display->filterForTesting().running());
}

namespace {
// Hold the parsed source across invalidation. The worker owns its semaphores
// even if a failed assertion unwinds the test before the watcher finishes.
struct LoadedFilterBarrier
{
    QSemaphore loaded;
    QSemaphore resume;
    std::atomic<bool> released{false};
};

static void invalidateLoadedFilter(Tracks &tracks, FilteredTrackDisplay &display,
                                   const QString &file, bool remove)
{
    QTRY_VERIFY(!display.running());
    auto barrier = std::make_shared<LoadedFilterBarrier>();
    display.m_loadedTestHook = [barrier] {
        barrier->loaded.release();
        barrier->released = barrier->resume.tryAcquire(1, 10000);
    };
    const auto release = qScopeGuard([&] {
        display.m_loadedTestHook = {};
        barrier->resume.release();
    });
    QVERIFY(tracks.setGpsFilterSettings(file, {{QStringLiteral("hdop"), 1.0}}));
    QVERIFY(barrier->loaded.tryAcquire(1, 5000));
    display.m_loadedTestHook = {};
    if (remove) {
        QVERIFY(tracks.removeTrackFile(file));
    } else {
        QVERIFY(tracks.setGpsFilterSettings(file, {{QStringLiteral("hdop"), 3.0}}));
        QVERIFY(tracks.setShownFiles({}));
    }
    QVERIFY(display.running());
    barrier->resume.release();
    QTRY_VERIFY(!display.running());
    QVERIFY(barrier->released.load());
    QVERIFY(display.results().isEmpty());
    QVERIFY(tracks.visibleSegments().isEmpty());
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
    tracks.m_display->filterForTesting().m_testHook = [started, release, active, launches] {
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
    tracks.m_display->filterForTesting().m_testHook = {};
    QVERIFY(tracks.setJoinSegments(0, true));
    QTRY_COMPARE(tracks.visibleSegments().size(), 1);
    QTRY_COMPARE(tracks.visibleSegments().first().points.size(), 5);
    QVERIFY(tracks.setJoinSegments(0, false));
    QTRY_COMPARE(tracks.visibleSegments().size(), 2);

    invalidateLoadedFilter(tracks, tracks.m_display->filterForTesting(), file, false);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(tracks.setShownFiles({file}));
    QTRY_COMPARE(tracks.visibleSegments().first().points.size(), 3);
    {
        Tracks reopened(root);
        QCOMPARE(reopened.visibleSegments().first().points.size(), 4);
        QTRY_COMPARE(reopened.visibleSegments().first().points.size(), 3);
    }
    invalidateLoadedFilter(tracks, tracks.m_display->filterForTesting(), file, true);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(importFixture(directory, tracks));
    QCOMPARE(tracks.visibleSegments().first().points.size(), 4);

    QVERIFY(tracks.setGpsFilterSettings(file, filter));
    QVERIFY(QFile::remove(root + u'/' + file));
    // Re-trigger after source loss: retain the known original rather than disappearing.
    QVERIFY(tracks.setShownFiles({}));
    QVERIFY(tracks.setShownFiles({file}));
    QVERIFY(tracks.m_display->filterForTesting().running());
    QTRY_VERIFY(!tracks.m_display->filterForTesting().running());
    QCOMPARE(tracks.visibleSegments().first().points.size(), 4);
    // A replacement symlink must not cause an external GPX to be displayed.
    QVERIFY(QFile::link(directory.filePath(QStringLiteral("morning.gpx")), root + u'/' + file));
    QVERIFY(tracks.setShownFiles({}));
    QVERIFY(tracks.setShownFiles({file}));
    QVERIFY(tracks.m_display->filterForTesting().running());
    QTRY_VERIFY(!tracks.m_display->filterForTesting().running());
    QCOMPARE(tracks.visibleSegments().first().points.size(), 4);
}

void TrackFilterReentryTest::filtersRouteOnlyDisplay()
{
    const auto file = QStringLiteral("morning.gpx");
    const QVariantMap filter{{QStringLiteral("hdop"), 3.0}};
    const QTemporaryDir routeDirectory;
    QVERIFY(routeDirectory.isValid());
    Tracks routeTracks(routeDirectory.filePath(QStringLiteral("tracks")));
    const QByteArray routeOnly = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><rte><rtept lat="1" lon="1"/><rtept lat="1" lon="1.1"/></rte></gpx>)";
    QVERIFY(importFixture(routeDirectory, routeTracks, routeOnly));
    QCOMPARE(routeTracks.visibleSegments().size(), 1);
    QVERIFY(routeTracks.setGpsFilterSettings(file, filter));
    QTRY_COMPARE(routeTracks.visibleSegments().size(), 1);
    QCOMPARE(routeTracks.visibleSegments().first().points.size(), 2);
}

void TrackFilterReentryTest::rejectsReplacementAfterParsing()
{
    const auto file = QStringLiteral("morning.gpx");
    const QVariantMap filter{{QStringLiteral("hdop"), 3.0}};
    // Replace the source after parsing, before publication: never show old data.
    const QTemporaryDir replacementDirectory;
    QVERIFY(replacementDirectory.isValid());
    Tracks replacement(replacementDirectory.filePath("tracks"));
    QVERIFY(importFixture(replacementDirectory, replacement));
    auto loaded = std::make_shared<QSemaphore>();
    auto resume = std::make_shared<QSemaphore>();
    replacement.m_display->filterForTesting().m_loadedTestHook = [loaded, resume] {
        loaded->release();
        resume->tryAcquire(1, 10000);
    };
    QVERIFY(replacement.setGpsFilterSettings(file, filter));
    QVERIFY(loaded->tryAcquire(1, 5000));
    QVERIFY(QFile::remove(replacementDirectory.filePath("tracks/morning.gpx")));
    QVERIFY(QFile::copy(replacementDirectory.filePath("morning.gpx"),
                        replacementDirectory.filePath("tracks/morning.gpx")));
    resume->release();
    QTRY_VERIFY(!replacement.m_display->filterForTesting().running());
    QCOMPARE(replacement.visibleSegments().first().points.size(), 4);
    replacement.m_display->filterForTesting().m_loadedTestHook = {};
    QVERIFY(replacement.setShownFiles({}));
    QVERIFY(replacement.setShownFiles({file}));
    QTRY_COMPARE(replacement.visibleSegments().first().points.size(), 3);

    // An empty successful filter is distinct from a failed read.
    QVERIFY(replacement.setGpsFilterSettings(file, {{QStringLiteral("hdop"), 0.1}}));
    QTRY_VERIFY(!replacement.m_display->filterForTesting().running());
    QVERIFY(replacement.m_display->filterForTesting().results().contains(file));
    QVERIFY(replacement.visibleSegments().isEmpty());
}

void TrackFilterReentryTest::filtersBelowLinkedStorageRoot()
{
    const auto file = QStringLiteral("morning.gpx");
    const QVariantMap filter{{QStringLiteral("hdop"), 3.0}};
    // A configured storage path can contain a symlink; children cannot.
    const QTemporaryDir linkedDirectory;
    QVERIFY(linkedDirectory.isValid());
    QVERIFY(QDir().mkpath(linkedDirectory.filePath("real")));
    QVERIFY(QFile::link(linkedDirectory.filePath("real"), linkedDirectory.filePath("alias")));
    Tracks linked(linkedDirectory.filePath("alias/tracks"));
    QVERIFY(importFixture(linkedDirectory, linked));
    QVERIFY(linked.setGpsFilterSettings(file, filter));
    QTRY_COMPARE(linked.visibleSegments().first().points.size(), 3);
}

void TrackFilterReentryTest::keepsMetadataAfterEmptySegments()
{
    const auto file = QStringLiteral("morning.gpx");
    const QVariantMap filter{{QStringLiteral("hdop"), 3.0}};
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
    QTRY_VERIFY(!multiTracks.m_display->filterForTesting().running());
    QTRY_COMPARE(multiTracks.visibleSegments().size(), 1);
    const auto multiRendered = multiTracks.visibleSegments().first();
    QVERIFY(multiRendered.start);
    QVERIFY(multiRendered.finish);
    QCOMPARE(multiRendered.routeInfo.size(), 1);
}

static QByteArray roadMetadataTrack()
{
    return R"(<gpx version="1.1" creator="OsmAndRouterV2" xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net"><extensions><osmand:coloring_type>route_info_surface</osmand:coloring_type></extensions><trk><trkseg>
      <trkpt lat="0" lon="0"><hdop>1</hdop></trkpt><trkpt lat="0" lon=".001"><hdop>9</hdop></trkpt><trkpt lat="0" lon=".002"><hdop>1</hdop></trkpt>
      <extensions><osmand:route><osmand:segment startTrkptIdx="0" length="3" types="0"/></osmand:route>
      <osmand:types><osmand:type t="surface" v="gravel"/></osmand:types></extensions></trkseg></trk></gpx>)";
}

void TrackFilterReentryTest::retainsOriginalRouteEdges()
{
    const auto file = QStringLiteral("morning.gpx");
    const QVariantMap filter{{QStringLiteral("hdop"), 3.0}};
    const QTemporaryDir infoDirectory;
    QVERIFY(infoDirectory.isValid());
    Tracks infoTracks(infoDirectory.filePath("tracks"));
    QVERIFY(importFixture(infoDirectory, infoTracks, roadMetadataTrack()));
    QVERIFY(infoTracks.setGpsFilterSettings(file, filter));
    QTRY_VERIFY(!infoTracks.m_display->filterForTesting().running());
    QTRY_COMPARE(infoTracks.visibleSegments().size(), 1);
    const auto rendered = infoTracks.visibleSegments().first();
    QCOMPARE(rendered.points.size(), 2);
    QCOMPARE(rendered.originalIndices, (QList<int>{0, 2}));
    QCOMPARE(rendered.routeInfo.size(), 1);
    QCOMPARE(rendered.routeInfo.first().firstEdge, 0);
    QCOMPARE(rendered.routeInfo.first().endEdge, 2);
}

void TrackFilterReentryTest::dropsMetadataOnDiscontinuousJoin()
{
    const auto file = QStringLiteral("morning.gpx");
    const QVariantMap filter{{QStringLiteral("hdop"), 3.0}};
    const QTemporaryDir joinedDirectory;
    QVERIFY(joinedDirectory.isValid());
    QByteArray joinedInfo = roadMetadataTrack();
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
    QTRY_VERIFY(!joinedTracks.m_display->filterForTesting().running());
    QTRY_COMPARE(joinedTracks.visibleSegments().size(), 1);
    QCOMPARE(joinedTracks.visibleSegments().first().points.size(), 4);
    // Discontinuous segments cannot safely inherit joined road classification.
    QVERIFY(joinedTracks.visibleSegments().first().routeInfo.isEmpty());
}

void TrackFilterReentryTest::dropsMetadataAcrossFilteredGap()
{
    const auto file = QStringLiteral("morning.gpx");
    const QVariantMap filter{{QStringLiteral("hdop"), 3.0}};
    // A completely filtered middle segment must not assign its road metadata
    // to the joined edge, even when the remaining segments share an endpoint.
    const QTemporaryDir gapDirectory;
    QVERIFY(gapDirectory.isValid());
    QByteArray gapInfo = roadMetadataTrack();
    const auto start = gapInfo.indexOf("<trkseg>");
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
    QTRY_VERIFY(!gapTracks.m_display->filterForTesting().running());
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
    QVERIFY(QDir(path).entryList({QStringLiteral(".osmlin-filtered-*")},
                                QDir::Files | QDir::Hidden).isEmpty());
    QVERIFY(QDir(path).entryList({QStringLiteral(".osmlin-filtered-*")},
                                QDir::Files | QDir::Hidden).isEmpty());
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
    QVERIFY(QDir(path).entryList({QStringLiteral(".osmlin-filtered-*")},
                                QDir::Files | QDir::Hidden).isEmpty());
    QVERIFY(QDir(path).entryList({QStringLiteral(".osmlin-filtered-*")},
                                QDir::Files | QDir::Hidden).isEmpty());
    QVERIFY(competingNestedCopy.open(QIODevice::ReadOnly));
    QCOMPARE(competingNestedCopy.readAll(), competingBytes);
    competingNestedCopy.close();
    QVERIFY(competingNestedCopy.remove());
    QVERIFY(tracks.saveFilteredTrack(nestedFile, QStringLiteral("same-folder"), {}));
    Tracks reopenedFolders(path);
    QVERIFY(reopenedFolders.rowForFile(nestedFile) >= 0);
    QVERIFY(reopenedFolders.rowForFile(nestedCopy) >= 0);
}

void TrackFilterReentryTest::keepsPublishedCopyAfterSettingsFailure()
{
    QTemporaryDir settingsFailureDirectory;
    QVERIFY(settingsFailureDirectory.isValid());
    const auto settingsFailurePath = settingsFailureDirectory.filePath(QStringLiteral("tracks"));
    Tracks settingsFailureTracks(settingsFailurePath);
    QVERIFY(importFixture(settingsFailureDirectory, settingsFailureTracks));
    const auto settingsPath = QDir(settingsFailurePath).filePath(QStringLiteral("selection.ini"));
    if (QFileInfo::exists(settingsPath))
        QVERIFY(QFile::remove(settingsPath));
    QVERIFY(QDir().mkdir(settingsPath));
    QSignalSpy countChanged(&settingsFailureTracks, &Tracks::countChanged);
    const auto settingsFailureCopy = QStringLiteral("published before settings failure.gpx");
    QVERIFY(settingsFailureTracks.saveFilteredTrack(QStringLiteral("morning.gpx"),
                                                     QStringLiteral("published before settings failure"), {}));
    QCOMPARE(settingsFailureTracks.rowCount(), 2);
    QCOMPARE(countChanged.count(), 1);
    QCOMPARE(settingsFailureTracks.error(), QStringLiteral("Could not save track settings."));
    QVERIFY(QFileInfo::exists(QDir(settingsFailurePath).filePath(settingsFailureCopy)));
    QVERIFY(QDir(settingsFailurePath).entryList({QStringLiteral(".osmlin-filtered-*")},
                                                QDir::Files | QDir::Hidden).isEmpty());
}
