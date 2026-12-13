#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "routing/RouteProvider.h"
#include "tracks/TrackList.h"

#include <QAccessible>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>
#include <cmath>

using namespace MapViewTestSupport;

namespace {

void applyChartChoice(QQuickWindow *window, QPointingDevice *touch, const char *selector,
                      std::initializer_list<const char *> choices)
{
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [&](const char *name, bool checkSelection) {
        QTRY_VERIFY(item(name) && item(name)->isVisible() && item(name)->isEnabled());
        const auto checked = item(name)->property("checked").toBool();
        const auto metric = QByteArray(name).startsWith("trackChartMetric-");
        const auto point = sceneCenter(item(name));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        if (checkSelection)
            QTRY_COMPARE(item(name)->property("checked").toBool(), !metric || !checked);
    };

    tap(selector, false);
    auto *sheet = window->findChild<QObject *>(QStringLiteral("trackChartAxisSheet"));
    QVERIFY(sheet);
    QTRY_VERIFY(sheet->property("opened").toBool());
    QVERIFY(!window->grabWindow().isNull());
    for (const auto *choice : choices)
        tap(choice, true);
    tap("applyTrackChartAxes", false);
    QTRY_VERIFY(!sheet->property("visible").toBool());
}

} // namespace

void MapViewTest::routeElevationChartAndMissingData()
{
    QVERIFY(Tracks::routeChart(nullptr).isEmpty());
    OsmAnd::GpxDocument document;
    auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    auto first = std::make_shared<OsmAnd::GpxDocument::WptPt>();
    auto second = std::make_shared<OsmAnd::GpxDocument::WptPt>();
    first->position = {56.0, 24.0};
    second->position = {56.0, 24.01};
    segment->points = {first, second};
    track->segments.append(segment);
    document.tracks.append(track);
    QVERIFY(Tracks::routeChart(&document).isEmpty());
    first->elevation = 10;
    second->elevation = 30;
    const auto chart = Tracks::routeChart(&document);
    const auto sections = chart.value(QStringLiteral("elevation")).toList();
    QCOMPARE(sections.size(), 1);
    const auto samples = sections.first().toList();
    QCOMPARE(samples.size(), 2);
    QCOMPARE(samples.first().toMap().value(QStringLiteral("value")).toDouble(), 10.0);
    QCOMPARE(samples.last().toMap().value(QStringLiteral("value")).toDouble(), 30.0);
    QCOMPARE(samples.last().toMap().value(QStringLiteral("location")).toPointF(), QPointF(24.01, 56.0));
    QVERIFY(samples.last().toMap().value(QStringLiteral("distance")).toDouble() > 0);
    QVERIFY(chart.value(QStringLiteral("speed")).toList().isEmpty());
    QCOMPARE(chart.value(QStringLiteral("startTimestamp")).toLongLong(), 0);
}

void MapViewTest::clearsLiveRouteChartSelection()
{
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {0, 0}, 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *planner = map->routePlanner();
    const auto makeRoute = [](double lon) {
        auto document = std::make_shared<OsmAnd::GpxDocument>();
        auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
        auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
        for (int i = 0; i < 3; ++i) {
            auto point = std::make_shared<OsmAnd::GpxDocument::WptPt>();
            point->position = {0, lon + i * 0.001};
            point->elevation = 10 + i * 10;
            segment->points.append(point);
        }
        track->segments.append(segment);
        document->tracks.append(track);
        return document;
    };
    planner->m_route.gpx = makeRoute(0);
    planner->m_destinationSet = true;
    planner->setState(RoutePlanner::Ready);
    emit planner->routeChanged();
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("routeDirections") && item("routeDirections")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(item("routeDirections"), "clicked"));
    QTRY_VERIFY(item("routeDirectionsPage"));
    waitForLayers(window);
    auto *elevation = window->findChild<QObject *>(QStringLiteral("routeElevationAction"));
    QVERIFY(elevation && QMetaObject::invokeMethod(elevation, "trigger"));
    QTRY_VERIFY(item("routeElevationPage"));
    waitForLayers(window);
    auto *page = item("routeElevationPage");
    auto *plot = item("trackChartPlot");
    QVERIFY(plot && plot->isVisible());
    tap(plot->mapToScene(QPointF(plot->width() * 0.5, plot->height() / 2)).toPoint());
    QTRY_VERIFY(!page->property("selected").isNull());
    QTRY_VERIFY(item("showTrackChartPoint")->isEnabled());
    const auto oldAnalysis = page->property("analysis").toMap();
    QVERIFY(page->setProperty("selectedSlope", true));
    planner->m_route.gpx = makeRoute(1);
    emit planner->routeChanged();
    QTRY_VERIFY(page->property("analysis").toMap() != oldAnalysis);
    QTRY_VERIFY(page->property("selected").isNull());
    QVERIFY(!page->property("selectedSlope").toBool());
    QVERIFY(!item("showTrackChartPoint")->isEnabled());
    tap(plot->mapToScene(QPointF(plot->width() * 0.5, plot->height() / 2)).toPoint());
    QTRY_VERIFY(!page->property("selected").isNull());
    QVERIFY(page->setProperty("selectedSlope", true));
    planner->clear();
    QTRY_VERIFY(page->property("analysis").toMap().isEmpty());
    QTRY_VERIFY(page->property("selected").isNull());
    QVERIFY(!page->property("selectedSlope").toBool());
    QVERIFY(!item("showTrackChartPoint")->isEnabled());
}

void MapViewTest::analyzesTrackSections()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto import = [&directory, &tracks](const QString &name, const QByteArray &points) {
        QFile source(directory.filePath(name + QStringLiteral(".gpx")));
        if (!source.open(QIODevice::WriteOnly))
            return false;
        const auto gpx = QByteArray(R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">)")
            + points + "</gpx>";
        if (source.write(gpx) != gpx.size())
            return false;
        source.close();
        return tracks.importGpx(QUrl::fromLocalFile(source.fileName()));
    };
    QVERIFY(tracks.chart(-1).isEmpty());
    QVERIFY(import(QStringLiteral("mixed"), R"(
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>0</ele><time>2026-11-30T12:00:00Z</time></trkpt>
            <trkpt lat="0" lon="0.001"><time>2026-11-30T12:01:00Z</time></trkpt>
            <trkpt lat="0" lon="0.002"><ele>20</ele><time>2026-11-30T12:00:30Z</time></trkpt>
        </trkseg><trkseg>
            <trkpt lat="1" lon="1"><ele>42</ele><extensions><speed>3.5</speed></extensions></trkpt>
            <trkpt lat="1" lon="1.001"><ele>62</ele></trkpt>
        </trkseg></trk>)"));
    const auto mixed = tracks.chart(tracks.rowForFile(QStringLiteral("mixed.gpx")));
    const auto elevation = mixed.value(QStringLiteral("elevation")).toList();
    const auto speed = mixed.value(QStringLiteral("speed")).toList();
    const auto slope = mixed.value(QStringLiteral("slope")).toList();
    QCOMPARE(elevation.size(), 3);
    QCOMPARE(speed.size(), 2);
    QCOMPARE(slope.size(), 1);
    QCOMPARE(mixed.value(QStringLiteral("elapsed")).toDouble(), 60);
    const auto firstElevation = elevation.at(0).toList();
    const auto afterGap = elevation.at(1).toList();
    const auto secondElevation = elevation.at(2).toList();
    QCOMPARE(firstElevation.size(), 1);
    QCOMPARE(afterGap.size(), 1);
    QCOMPARE(secondElevation.size(), 2);
    QCOMPARE(firstElevation.first().toMap().value(QStringLiteral("value")).toDouble(), 0);
    QCOMPARE(firstElevation.first().toMap().value(QStringLiteral("timestamp")).toLongLong(),
             QDateTime::fromString(QStringLiteral("2026-11-30T12:00:00Z"), Qt::ISODate).toMSecsSinceEpoch());
    QCOMPARE(afterGap.first().toMap().value(QStringLiteral("timestamp")).toLongLong(),
             QDateTime::fromString(QStringLiteral("2026-11-30T12:01:00Z"), Qt::ISODate).toMSecsSinceEpoch());
    // A backward correction contributes no time, and the entirely untimed
    // final section must not invent a boundary or point timestamp.
    QCOMPARE(afterGap.first().toMap().value(QStringLiteral("timestamp")).toLongLong(),
             mixed.value(QStringLiteral("endTimestamp")).toLongLong());
    QVERIFY(!secondElevation.first().toMap().contains(QStringLiteral("timestamp")));
    QVERIFY(!secondElevation.last().toMap().contains(QStringLiteral("timestamp")));
    QCOMPARE(mixed.value(QStringLiteral("endTimestamp")).toLongLong()
                 - mixed.value(QStringLiteral("startTimestamp")).toLongLong(), 60000);
    QCOMPARE(secondElevation.first().toMap().value(QStringLiteral("distance")),
             afterGap.last().toMap().value(QStringLiteral("distance")));
    const auto distance = mixed.value(QStringLiteral("distance")).toDouble();
    QVERIFY(distance > 330 && distance < 340);
    const auto computed = speed.at(0).toList();
    QCOMPARE(computed.size(), 1);
    QVERIFY(std::abs(computed.first().toMap().value(QStringLiteral("value")).toDouble() - 1.8553) < 0.001);
    const auto recorded = speed.at(1).toList();
    QCOMPARE(recorded.size(), 1);
    QCOMPARE(recorded.first().toMap().value(QStringLiteral("value")).toDouble(), 3.5);
    QVERIFY(!slope.at(0).toList().isEmpty());

    QVERIFY(import(QStringLiteral("elevation-gap"), R"(
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>10</ele><time>2026-12-01T01:00:00Z</time></trkpt>
            <trkpt lat="0" lon="0.001"><time>2026-12-01T01:01:00Z</time></trkpt>
            <trkpt lat="0" lon="0.002"><ele>30</ele><time>2026-12-01T01:02:00Z</time></trkpt>
        </trkseg></trk>)"));
    const auto elevationGap = tracks.chart(tracks.rowForFile(QStringLiteral("elevation-gap.gpx")));
    QCOMPARE(elevationGap.value(QStringLiteral("elevation")).toList().size(), 2);
    const auto gapSlopes = elevationGap.value(QStringLiteral("slope")).toList();
    QCOMPARE(gapSlopes.size(), 1);
    const auto interpolatedSlopes = gapSlopes.first().toList();
    QVERIFY(interpolatedSlopes.size() > 5);
    const auto gapOrigin = elevationGap.value(QStringLiteral("startTimestamp")).toLongLong();
    for (qsizetype i = 0; i < interpolatedSlopes.size(); ++i)
        QCOMPARE(interpolatedSlopes.at(i).toMap().value(QStringLiteral("timestamp")).toLongLong(),
                 gapOrigin + qint64(120000.0 * i / interpolatedSlopes.size()));

    QVERIFY(import(QStringLiteral("leading-elevation-gap"), R"(
        <trk><trkseg>
            <trkpt lat="0" lon="0"><time>2026-12-01T01:00:00Z</time></trkpt>
            <trkpt lat="0" lon="0.001"><ele>10</ele><time>2026-12-01T01:01:00Z</time></trkpt>
            <trkpt lat="0" lon="0.002"><ele>20</ele><time>2026-12-01T01:02:00Z</time></trkpt>
        </trkseg></trk>)"));
    const auto leading = tracks.chart(tracks.rowForFile(QStringLiteral("leading-elevation-gap.gpx")));
    const auto leadingSlopes = leading.value(QStringLiteral("slope")).toList().first().toList();
    const auto leadingOrigin = leading.value(QStringLiteral("startTimestamp")).toLongLong();
    QVERIFY(leadingSlopes.size() > 5);
    QCOMPARE(leadingSlopes.first().toMap().value(QStringLiteral("distance")).toDouble(), 0.0);
    QCOMPARE(leadingSlopes.first().toMap().value(QStringLiteral("value")).toDouble(), 0.0);
    for (qsizetype i = 0; i < leadingSlopes.size(); ++i) {
        const auto sample = leadingSlopes.at(i).toMap();
        QCOMPARE(sample.value(QStringLiteral("timestamp")).toLongLong(),
                 leadingOrigin + qint64(120000.0 * i / leadingSlopes.size()));
        QCOMPARE(sample.value(QStringLiteral("elapsed")).toDouble(), 120.0 * i / leadingSlopes.size());
    }

    QVERIFY(import(QStringLiteral("trailing-elevation-gap"), R"(
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>10</ele><time>2026-12-01T01:00:00Z</time></trkpt>
            <trkpt lat="0" lon="0.001"><ele>20</ele><time>2026-12-01T01:01:00Z</time></trkpt>
            <trkpt lat="0" lon="0.002"><time>2026-12-01T01:02:00Z</time></trkpt>
        </trkseg></trk>)"));
    const auto trailingElevation = tracks.chart(tracks.rowForFile(QStringLiteral("trailing-elevation-gap.gpx")));
    const auto trailingElevationSlopes = trailingElevation.value(QStringLiteral("slope")).toList().first().toList();
    const auto trailingElevationOrigin = trailingElevation.value(QStringLiteral("startTimestamp")).toLongLong();
    QVERIFY(trailingElevationSlopes.size() > 5);
    const double trailingSlopeValue = trailingElevationSlopes.first().toMap().value(QStringLiteral("value")).toDouble();
    QVERIFY(trailingSlopeValue > 0);
    for (qsizetype i = 0; i < trailingElevationSlopes.size(); ++i) {
        const auto sample = trailingElevationSlopes.at(i).toMap();
        QCOMPARE(sample.value(QStringLiteral("distance")).toDouble(), 5.0 * i);
        QVERIFY(std::abs(sample.value(QStringLiteral("value")).toDouble() - trailingSlopeValue) < 1e-8);
        QCOMPARE(sample.value(QStringLiteral("timestamp")).toLongLong(),
                 trailingElevationOrigin + qint64(120000.0 * i / trailingElevationSlopes.size()));
    }
    const auto lastSlopeDistance = trailingElevationSlopes.last().toMap().value(QStringLiteral("distance")).toDouble();
    qInfo() << "Trailing elevation slope grid:" << trailingElevationSlopes.size()
            << "samples, last" << lastSlopeDistance
            << "m, track" << trailingElevation.value(QStringLiteral("distance")).toDouble() << "m";
    QCOMPARE(trailingElevationSlopes.size(), 45);
    QCOMPARE(lastSlopeDistance, 220.0);
    QVERIFY(trailingElevation.value(QStringLiteral("distance")).toDouble() > lastSlopeDistance);

    QVERIFY(import(QStringLiteral("trailing-segment-correction"), R"(
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>1</ele><time>2026-12-01T01:00:00Z</time></trkpt>
            <trkpt lat="0" lon="0.001"><ele>2</ele><time>2026-12-01T00:59:00Z</time></trkpt>
            <trkpt lat="0" lon="0.002"><ele>3</ele><time>2026-12-01T01:01:00Z</time></trkpt>
        </trkseg><trkseg>
            <trkpt lat="0" lon="0.003"><ele>4</ele><time>2026-12-01T01:02:00Z</time></trkpt>
            <trkpt lat="0" lon="0.004"><ele>5</ele></trkpt>
        </trkseg></trk>)"));
    const int trailingCorrectionRow = tracks.rowForFile(QStringLiteral("trailing-segment-correction.gpx"));
    const auto checkTrailingCorrection = [&tracks, trailingCorrectionRow](bool joined) {
        const auto chart = tracks.chart(trailingCorrectionRow);
        const auto sections = chart.value(QStringLiteral("elevation")).toList();
        QCOMPARE(sections.size(), joined ? 1 : 2);
        QVariantList samples;
        for (const auto &section : sections)
            samples.append(section.toList());
        QCOMPARE(samples.size(), 5);
        const auto origin = chart.value(QStringLiteral("startTimestamp")).toLongLong();
        const QList<qint64> expected{0, 0, 120000, 180000, 180000};
        for (qsizetype i = 0; i < samples.size(); ++i) {
            const auto sample = samples.at(i).toMap();
            if (!joined && i == samples.size() - 1)
                QVERIFY(!sample.contains(QStringLiteral("timestamp")));
            else
                QCOMPARE(sample.value(QStringLiteral("timestamp")).toLongLong(), origin + expected.at(i));
        }
        QCOMPARE(chart.value(QStringLiteral("endTimestamp")).toLongLong(), origin + 180000);
        QCOMPARE(chart.value(QStringLiteral("slopeTimeSpan")).toDouble(), 180.0);
    };
    checkTrailingCorrection(false);
    QVERIFY(tracks.setJoinSegments(trailingCorrectionRow, true));
    checkTrailingCorrection(true);

    QVERIFY(import(QStringLiteral("trailing-missing"), R"(
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>1</ele><time>2026-12-01T01:00:00Z</time></trkpt>
            <trkpt lat="0" lon="0.001"><ele>2</ele><time>2026-12-01T01:01:00Z</time></trkpt>
            <trkpt lat="0" lon="0.002"><ele>3</ele></trkpt>
        </trkseg></trk>)"));
    const auto trailing = tracks.chart(tracks.rowForFile(QStringLiteral("trailing-missing.gpx")));
    const auto trailingPoints = trailing.value(QStringLiteral("elevation")).toList().first().toList();
    QCOMPARE(trailingPoints.last().toMap().value(QStringLiteral("timestamp")).toLongLong(),
             trailingPoints.at(1).toMap().value(QStringLiteral("timestamp")).toLongLong());
    QCOMPARE(trailing.value(QStringLiteral("endTimestamp")).toLongLong(),
             trailingPoints.last().toMap().value(QStringLiteral("timestamp")).toLongLong());
    const auto trailingSlope = trailing.value(QStringLiteral("slope")).toList().first().toList();
    const auto trailingOrigin = trailing.value(QStringLiteral("startTimestamp")).toLongLong();
    for (qsizetype i = 0; i < trailingSlope.size(); ++i) {
        const double offset = 60000.0 * i / trailingSlope.size();
        QCOMPARE(trailingSlope.at(i).toMap().value(QStringLiteral("timestamp")).toLongLong(),
                 trailingOrigin + qint64(offset));
        QCOMPARE(trailingSlope.at(i).toMap().value(QStringLiteral("elapsed")).toDouble(), offset / 1000.0);
    }

    QVERIFY(import(QStringLiteral("resumed-time"), R"(
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>1</ele><time>2026-12-01T01:00:00Z</time></trkpt>
            <trkpt lat="0" lon="0.001"><ele>2</ele><time>2026-12-01T01:01:00Z</time></trkpt>
            <trkpt lat="0" lon="0.002"><ele>3</ele></trkpt>
            <trkpt lat="0" lon="0.003"><ele>4</ele><time>2026-12-01T01:10:00Z</time></trkpt>
            <trkpt lat="0" lon="0.004"><ele>5</ele><time>2026-12-01T01:12:00Z</time></trkpt>
        </trkseg></trk>)"));
    const auto resumed = tracks.chart(tracks.rowForFile(QStringLiteral("resumed-time.gpx")));
    const auto resumedPoints = resumed.value(QStringLiteral("elevation")).toList().first().toList();
    const auto resumedOrigin = resumed.value(QStringLiteral("startTimestamp")).toLongLong();
    QCOMPARE(resumedPoints.size(), 5);
    QCOMPARE(resumedPoints.at(1).toMap().value(QStringLiteral("timestamp")).toLongLong(), resumedOrigin + 60000);
    QVERIFY(!resumedPoints.at(2).toMap().contains(QStringLiteral("timestamp")));
    QCOMPARE(resumedPoints.at(3).toMap().value(QStringLiteral("timestamp")).toLongLong(), resumedOrigin + 60000);
    QCOMPARE(resumedPoints.at(4).toMap().value(QStringLiteral("timestamp")).toLongLong(), resumedOrigin + 180000);
    QCOMPARE(resumed.value(QStringLiteral("endTimestamp")).toLongLong(), resumedOrigin + 180000);
    const auto resumedSpeeds = resumed.value(QStringLiteral("speed")).toList();
    QCOMPARE(resumedSpeeds.size(), 2);
    QCOMPARE(resumedSpeeds.last().toList().last().toMap().value(QStringLiteral("timestamp")).toLongLong(),
             resumedOrigin + 180000);

    QVERIFY(import(QStringLiteral("clock"), R"(
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>1</ele><time>2026-11-30T23:59:00Z</time></trkpt>
            <trkpt lat="0" lon="0.001"><ele>2</ele></trkpt>
            <trkpt lat="0" lon="0.002"><ele>3</ele><time>2026-12-01T00:01:00Z</time></trkpt>
        </trkseg><trkseg>
            <trkpt lat="1" lon="1"><ele>4</ele><time>2026-12-01T01:00:00Z</time></trkpt>
            <trkpt lat="1" lon="1.001"><ele>5</ele><time>2026-12-01T01:01:00Z</time></trkpt>
        </trkseg></trk>)"));
    const int clockRow = tracks.rowForFile(QStringLiteral("clock.gpx"));
    const auto clock = tracks.chart(clockRow);
    const auto clockSections = clock.value(QStringLiteral("elevation")).toList();
    QCOMPARE(clockSections.size(), 2);
    const auto firstClock = clockSections.first().toList();
    QVERIFY(!firstClock.at(1).toMap().contains(QStringLiteral("timestamp")));
    const auto clockSlope = clock.value(QStringLiteral("slope")).toList();
    QCOMPARE(clockSlope.size(), 1);
    QCOMPARE(firstClock.at(2).toMap().value(QStringLiteral("timestamp")).toLongLong()
                 - firstClock.at(0).toMap().value(QStringLiteral("timestamp")).toLongLong(), 0);
    const auto secondClock = clockSections.last().toList();
    QCOMPARE(secondClock.first().toMap().value(QStringLiteral("timestamp")).toLongLong()
                 - firstClock.last().toMap().value(QStringLiteral("timestamp")).toLongLong(), 3540000);
    QCOMPARE(clock.value(QStringLiteral("endTimestamp")).toLongLong()
                 - clock.value(QStringLiteral("startTimestamp")).toLongLong(), 3600000);
    const auto clockChoices = tracks.overview(clockRow).value(QStringLiteral("segmentChoices")).toList();
    QCOMPARE(clockChoices.size(), 2);
    const auto clockSegment = tracks.segmentChart(clockRow, clockChoices.last().toMap());
    QCOMPARE(clockSegment.value(QStringLiteral("endTimestamp")).toLongLong()
                 - clockSegment.value(QStringLiteral("startTimestamp")).toLongLong(), 60000);

    QVERIFY(import(QStringLiteral("boundary-missing"), R"(
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>1</ele><time>2026-12-01T01:00:00Z</time></trkpt>
            <trkpt lat="0" lon="0.001"><ele>2</ele><time>2026-12-01T01:01:00Z</time></trkpt>
            <trkpt lat="0" lon="0.002"><ele>3</ele></trkpt>
        </trkseg><trkseg>
            <trkpt lat="0" lon="0.003"><ele>4</ele><time>2026-12-01T01:10:00Z</time></trkpt>
            <trkpt lat="0" lon="0.004"><ele>5</ele><time>2026-12-01T01:12:00Z</time></trkpt>
        </trkseg><trkseg>
            <trkpt lat="0" lon="0.005"><ele>6</ele><time>2026-12-01T01:15:00Z</time></trkpt>
            <trkpt lat="0" lon="0.006"><ele>7</ele><time>2026-12-01T01:16:00Z</time></trkpt>
        </trkseg></trk>)"));
    const int boundaryRow = tracks.rowForFile(QStringLiteral("boundary-missing.gpx"));
    const auto checkBoundary = [&tracks, boundaryRow](bool joined) {
        const auto chart = tracks.chart(boundaryRow);
        const auto sections = chart.value(QStringLiteral("elevation")).toList();
        QCOMPARE(sections.size(), joined ? 1 : 3);
        QVariantList points;
        for (const auto &section : sections)
            points.append(section.toList());
        QCOMPARE(points.size(), 7);
        const auto origin = chart.value(QStringLiteral("startTimestamp")).toLongLong();
        const QList<qint64> offsets{0, 60000, -1, 60000, 180000, 360000, 420000};
        for (qsizetype i = 0; i < offsets.size(); ++i) {
            const auto point = points.at(i).toMap();
            if (offsets.at(i) < 0)
                QVERIFY(!point.contains(QStringLiteral("timestamp")));
            else
                QCOMPARE(point.value(QStringLiteral("timestamp")).toLongLong(), origin + offsets.at(i));
        }
        QCOMPARE(chart.value(QStringLiteral("endTimestamp")).toLongLong(), origin + 420000);
        QCOMPARE(chart.value(QStringLiteral("slopeTimeSpan")).toDouble(), 960.0);
        const auto slopes = chart.value(QStringLiteral("slope")).toList();
        QCOMPARE(slopes.size(), 1);
        const auto samples = slopes.first().toList();
        QVERIFY(samples.size() > 5);
        for (qsizetype i = 0; i < samples.size(); ++i) {
            const auto sample = samples.at(i).toMap();
            QCOMPARE(sample.value(QStringLiteral("timestamp")).toLongLong(),
                     origin + qint64(960000.0 * i / samples.size()));
            QCOMPARE(sample.value(QStringLiteral("elapsed")).toDouble(), 960.0 * i / samples.size());
        }
    };
    checkBoundary(false);
    QVERIFY(tracks.setJoinSegments(boundaryRow, true));
    checkBoundary(true);

    QVERIFY(import(QStringLiteral("timed-segments"), R"(
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>1</ele><time>2026-12-01T01:00:00Z</time></trkpt>
            <trkpt lat="0" lon="0.001"><ele>2</ele><time>2026-12-01T01:01:00Z</time></trkpt>
        </trkseg><trkseg>
            <trkpt lat="1" lon="1"><ele>3</ele><time>2026-12-01T00:59:00Z</time></trkpt>
            <trkpt lat="1" lon="1.001"><ele>4</ele><time>2026-12-01T01:01:00Z</time></trkpt>
        </trkseg></trk>)"));
    const auto timedSegments = tracks.chart(tracks.rowForFile(QStringLiteral("timed-segments.gpx")));
    const auto timedSections = timedSegments.value(QStringLiteral("elevation")).toList();
    QCOMPARE(timedSections.size(), 2);
    const auto origin = QDateTime::fromString(QStringLiteral("2026-12-01T00:59:00Z"), Qt::ISODate).toMSecsSinceEpoch();
    QCOMPARE(timedSections.first().toList().last().toMap().value(QStringLiteral("timestamp")).toLongLong(), origin + 60000);
    QCOMPARE(timedSections.last().toList().first().toMap().value(QStringLiteral("timestamp")).toLongLong(), origin + 60000);
    QCOMPARE(timedSections.last().toList().last().toMap().value(QStringLiteral("timestamp")).toLongLong(), origin + 180000);
    const auto generalSlopes = timedSegments.value(QStringLiteral("slope")).toList();
    QCOMPARE(generalSlopes.size(), 1);
    const auto generalSamples = generalSlopes.first().toList();
    QVERIFY(generalSamples.size() > 5);
    for (qsizetype i = 0; i < generalSamples.size(); ++i) {
        const auto sample = generalSamples.at(i).toMap();
        QCOMPARE(sample.value(QStringLiteral("timestamp")).toLongLong(),
                 origin + qint64(120000.0 * i / generalSamples.size()));
        QCOMPARE(sample.value(QStringLiteral("elapsed")).toDouble(),
                 120.0 * i / generalSamples.size());
    }
    QCOMPARE(generalSamples.first().toMap().value(QStringLiteral("location")).toPointF(), QPointF(0, 0));
    QCOMPARE(generalSamples.last().toMap().value(QStringLiteral("location")).toPointF(), QPointF(1.001, 1));
    QVERIFY(import(QStringLiteral("general-endpoint-gap"), R"(
        <trk><trkseg>
            <trkpt lat="0" lon="0"><time>2026-12-01T01:00:00Z</time></trkpt>
            <trkpt lat="0" lon="0.001"><ele>2</ele><time>2026-12-01T01:01:00Z</time></trkpt>
            <trkpt lat="0" lon="0.002"><ele>3</ele><time>2026-12-01T01:02:00Z</time></trkpt>
        </trkseg><trkseg>
            <trkpt lat="1" lon="1"><ele>4</ele><time>2026-12-01T01:03:00Z</time></trkpt>
            <trkpt lat="1" lon="1.001"><ele>5</ele><time>2026-12-01T01:04:00Z</time></trkpt>
            <trkpt lat="1" lon="1.002"><time>2026-12-01T01:05:00Z</time></trkpt>
        </trkseg></trk>)"));
    const auto endpointGap = tracks.chart(tracks.rowForFile(QStringLiteral("general-endpoint-gap.gpx")));
    const auto endpointSlopes = endpointGap.value(QStringLiteral("slope")).toList();
    QCOMPARE(endpointSlopes.size(), 1);
    const auto endpointSamples = endpointSlopes.first().toList();
    QVERIFY(endpointSamples.size() > 5);
    const auto endpointOrigin = endpointGap.value(QStringLiteral("startTimestamp")).toLongLong();
    QCOMPARE(endpointSamples.first().toMap().value(QStringLiteral("distance")).toDouble(), 0.0);
    QCOMPARE(endpointSamples.first().toMap().value(QStringLiteral("value")).toDouble(), 0.0);
    const double endpointDistance = endpointGap.value(QStringLiteral("distance")).toDouble();
    const double finalDistance = endpointSamples.last().toMap().value(QStringLiteral("distance")).toDouble();
    QVERIFY(finalDistance > endpointDistance - 5.0);
    for (qsizetype i = 0; i < endpointSamples.size(); ++i) {
        const auto sample = endpointSamples.at(i).toMap();
        QCOMPARE(sample.value(QStringLiteral("timestamp")).toLongLong(),
                 endpointOrigin + qint64(300000.0 * i / endpointSamples.size()));
        QCOMPARE(sample.value(QStringLiteral("elapsed")).toDouble(), 300.0 * i / endpointSamples.size());
    }
    QVERIFY(endpointSamples.last().toMap().value(QStringLiteral("value")).toDouble() > 0);
    QCOMPARE(endpointSamples.last().toMap().value(QStringLiteral("location")).toPointF(), QPointF(1.002, 1));
    QVERIFY(import(QStringLiteral("general-insufficient-elevation"), R"(
        <trk><trkseg>
            <trkpt lat="0" lon="0"><time>2026-12-01T01:00:00Z</time></trkpt>
            <trkpt lat="0" lon="0.001"><ele>2</ele><time>2026-12-01T01:01:00Z</time></trkpt>
        </trkseg><trkseg>
            <trkpt lat="1" lon="1"><time>2026-12-01T01:02:00Z</time></trkpt>
            <trkpt lat="1" lon="1.001"><time>2026-12-01T01:03:00Z</time></trkpt>
        </trkseg></trk>)"));
    const auto insufficient = tracks.chart(tracks.rowForFile(QStringLiteral("general-insufficient-elevation.gpx")));
    QVERIFY(insufficient.value(QStringLiteral("slope")).toList().isEmpty());
    const int timedRow = tracks.rowForFile(QStringLiteral("timed-segments.gpx"));
    QVERIFY(tracks.setJoinSegments(timedRow, true));
    const auto joinedChart = tracks.chart(timedRow);
    const auto joinedSlopes = joinedChart.value(QStringLiteral("slope")).toList();
    QCOMPARE(joinedSlopes.size(), 1);
    const auto joinedSamples = joinedSlopes.first().toList();
    QVERIFY(joinedSamples.size() > 5);
    for (qsizetype i = 0; i < joinedSamples.size(); ++i) {
        const double offset = 120000.0 * i / joinedSamples.size();
        const auto sample = joinedSamples.at(i).toMap();
        QCOMPARE(sample.value(QStringLiteral("timestamp")).toLongLong(), origin + qint64(offset));
        QCOMPARE(sample.value(QStringLiteral("elapsed")).toDouble(), offset / 1000.0);
    }

    QVERIFY(import(QStringLiteral("clock-correction"), R"(
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>1</ele><time>2026-12-01T01:00:00Z</time></trkpt>
            <trkpt lat="0" lon="0.001"><ele>2</ele><time>2026-12-01T00:59:00Z</time></trkpt>
            <trkpt lat="0" lon="0.002"><ele>3</ele><time>2026-12-01T01:01:00Z</time></trkpt>
        </trkseg></trk>)"));
    const auto corrected = tracks.chart(tracks.rowForFile(QStringLiteral("clock-correction.gpx")));
    const auto correctionPoints = corrected.value(QStringLiteral("elevation")).toList().first().toList();
    QCOMPARE(correctionPoints.first().toMap().value(QStringLiteral("timestamp")).toLongLong(),
             QDateTime::fromString(QStringLiteral("2026-12-01T00:59:00Z"), Qt::ISODate).toMSecsSinceEpoch());
    QCOMPARE(correctionPoints.at(1).toMap().value(QStringLiteral("timestamp")).toLongLong(),
             correctionPoints.first().toMap().value(QStringLiteral("timestamp")).toLongLong());
    QCOMPARE(correctionPoints.at(2).toMap().value(QStringLiteral("timestamp")).toLongLong()
                 - correctionPoints.first().toMap().value(QStringLiteral("timestamp")).toLongLong(), 120000);
    const auto correctionSlopes = corrected.value(QStringLiteral("slope")).toList().first().toList();
    const auto slopeOrigin = corrected.value(QStringLiteral("startTimestamp")).toLongLong();
    const auto slopeSpan = 120000.0;
    for (qsizetype i = 0; i < correctionSlopes.size(); ++i) {
        const auto sample = correctionSlopes.at(i).toMap();
        QCOMPARE(sample.value(QStringLiteral("timestamp")).toLongLong(),
                 slopeOrigin + qint64(slopeSpan * i / correctionSlopes.size()));
        QCOMPARE(sample.value(QStringLiteral("elapsed")).toDouble(),
                 slopeSpan * i / correctionSlopes.size() / 1000.0);
    }

    QVERIFY(import(QStringLiteral("untimed"), R"(
        <rte><rtept lat="0" lon="0"><ele>6</ele></rtept>
        <rtept lat="0.00005" lon="0"><ele>8</ele></rtept></rte>)"));
    const int untimedRow = tracks.rowForFile(QStringLiteral("untimed.gpx"));
    const auto untimed = tracks.chart(untimedRow);
    QCOMPARE(untimed.value(QStringLiteral("elapsed")).toDouble(), 0);
    QCOMPARE(untimed.value(QStringLiteral("startTimestamp")).toLongLong(), 0);
    QVERIFY(!untimed.value(QStringLiteral("elevation")).toList().isEmpty());
    QVERIFY(untimed.value(QStringLiteral("speed")).toList().isEmpty());
    QVERIFY(untimed.value(QStringLiteral("slope")).toList().isEmpty());
    QVERIFY(tracks.overview(untimedRow).value(QStringLiteral("hasCharts")).toBool());

    QVERIFY(import(QStringLiteral("single-time"), R"(
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>1</ele></trkpt>
            <trkpt lat="0" lon="0.001"><ele>2</ele><time>2026-12-01T01:00:00Z</time></trkpt>
        </trkseg></trk>)"));
    const auto singleTime = tracks.chart(tracks.rowForFile(QStringLiteral("single-time.gpx")));
    QCOMPARE(singleTime.value(QStringLiteral("startTimestamp")).toLongLong(),
             singleTime.value(QStringLiteral("endTimestamp")).toLongLong());
    QVERIFY(singleTime.value(QStringLiteral("startTimestamp")).toLongLong() > 0);

    QVERIFY(import(QStringLiteral("waypoint"), R"(<wpt lat="1" lon="2"><ele>6</ele></wpt>)"));
    const int waypointRow = tracks.rowForFile(QStringLiteral("waypoint.gpx"));
    QVERIFY(!tracks.overview(waypointRow).value(QStringLiteral("hasCharts")).toBool());
    QVERIFY(tracks.chart(waypointRow).value(QStringLiteral("elevation")).toList().isEmpty());
}

void MapViewTest::splitsTrackIntervals()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(directory.filePath(QStringLiteral("weekend.gpx")));
    QVERIFY(source.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <extensions><split_type>time</split_type><split_interval>30</split_interval></extensions>
        <trk><trkseg>
            <trkpt lat="0" lon="179.999"><time>2026-11-30T12:00:00Z</time></trkpt>
            <trkpt lat="0" lon="-179.998"><time>2026-11-30T12:01:30Z</time></trkpt>
        </trkseg><trkseg>
            <trkpt lat="1" lon="1"/><trkpt lat="1" lon="1.001"/>
        </trkseg></trk></gpx>)";
    QCOMPARE(source.write(gpx), gpx.size());
    source.close();
    const auto path = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(path);
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
    QVERIFY(tracks.intervals(-1).isEmpty());
    QCOMPARE(tracks.splitOptions(0).value(QStringLiteral("type")).toString(), QStringLiteral("time"));
    QCOMPARE(tracks.splitOptions(0).value(QStringLiteral("interval")).toDouble(), 30);
    const auto segments = tracks.overview(0).value(QStringLiteral("segmentChoices")).toList();
    QCOMPARE(segments.size(), 2);
    const auto firstSegment = segments.first().toMap();
    const auto secondSegment = segments.last().toMap();
    const auto firstChart = tracks.segmentChart(0, firstSegment);
    const auto secondChart = tracks.segmentChart(0, secondSegment);
    QCOMPARE(firstChart.value(QStringLiteral("elapsed")).toDouble(), 90);
    QCOMPARE(secondChart.value(QStringLiteral("elapsed")).toDouble(), 0);
    QCOMPARE(firstChart.value(QStringLiteral("endTimestamp")).toLongLong()
                 - firstChart.value(QStringLiteral("startTimestamp")).toLongLong(), 90000);
    QCOMPARE(secondChart.value(QStringLiteral("startTimestamp")).toLongLong(), 0);
    QCOMPARE(tracks.segmentIntervals(0, firstSegment, QStringLiteral("time"), 30)
                 .value(QStringLiteral("rows")).toList().size(), 3);
    QCOMPARE(tracks.segmentIntervals(0, secondSegment, QStringLiteral("time"), 30)
                 .value(QStringLiteral("rows")).toList().size(), 1);
    QVERIFY(tracks.segmentIntervals(0, firstSegment, QStringLiteral("distance"), 0).isEmpty());
    auto stale = firstSegment;
    stale.insert(QStringLiteral("revision"), QByteArray("stale"));
    QVERIFY(tracks.segmentChart(0, stale).isEmpty());
    QVERIFY(tracks.segmentIntervals(0, stale, QStringLiteral("time"), 30).isEmpty());
    QFile imported(directory.filePath(QStringLiteral("tracks/weekend.gpx")));
    QVERIFY(imported.open(QIODevice::ReadOnly));
    QCOMPARE(imported.readAll(), gpx);
    imported.close();
    QVERIFY(imported.open(QIODevice::Append));
    QCOMPARE(imported.write("\n"), qint64(1));
    imported.close();
    QVERIFY(tracks.segmentChart(0, firstSegment).isEmpty());
    QVERIFY(tracks.segmentIntervals(0, firstSegment, QStringLiteral("time"), 30).isEmpty());
    const auto rows = [&tracks] { return tracks.intervals(0).value(QStringLiteral("rows")).toList(); };
    const auto byTime = rows();
    QCOMPARE(byTime.size(), 4);
    for (int i = 0; i < 3; ++i)
        QCOMPARE(byTime.at(i).toMap().value(QStringLiteral("time")).toDouble(), 30);
    const auto firstEnd = byTime.first().toMap().value(QStringLiteral("end")).toPointF();
    QVERIFY(std::abs(std::abs(firstEnd.x()) - 180) < 0.000001);
    QCOMPARE(firstEnd, byTime.at(1).toMap().value(QStringLiteral("start")).toPointF());
    QCOMPARE(byTime.last().toMap().value(QStringLiteral("time")).toDouble(), 0);
    const QPointF secondSection(1, 1);
    QCOMPARE(byTime.last().toMap().value(QStringLiteral("start")).toPointF(), secondSection);
    QCOMPARE(tracks.intervals(0).value(QStringLiteral("truncated")).toBool(), false);
    QVERIFY(tracks.setSplitOptions(0, QStringLiteral("distance"), 100));
    const auto byDistance = rows();
    QCOMPARE(byDistance.size(), 6);
    QCOMPARE(byDistance.first().toMap().value(QStringLiteral("distance")).toDouble(), 100);
    QCOMPARE(byDistance.at(4).toMap().value(QStringLiteral("start")).toPointF(), secondSection);
    QVERIFY(!tracks.setSplitOptions(0, QStringLiteral("time"), 15.5));
    QVERIFY(!tracks.setSplitOptions(0, QStringLiteral("distance"), 0));
    QVERIFY(!tracks.setSplitOptions(0, QStringLiteral("distance"), qInf()));
    QCOMPARE(rows(), byDistance);
    QVERIFY(!tracks.renameTrack(0, QStringLiteral("Renamed")).isEmpty());
    Tracks reopened(path);
    QCOMPARE(reopened.splitOptions(0), tracks.splitOptions(0));
    QCOMPARE(reopened.intervals(0), tracks.intervals(0));
    QVERIFY(reopened.setSplitOptions(0, QStringLiteral("no_split"), 0));
    QVERIFY(reopened.intervals(0).isEmpty());
    Tracks disabled(path);
    QCOMPARE(disabled.splitOptions(0).value(QStringLiteral("type")).toString(), QStringLiteral("no_split"));
    QVERIFY(disabled.intervals(0).isEmpty());

    QCOMPARE(UnitFormatter::trackDistanceIntervals(UnitFormatter::KilometersMeters),
             (QList<double>{20, 50, 100, 200, 500, 1000, 2000, 5000, 10000}));
    QCOMPARE(UnitFormatter::trackDistanceIntervals(UnitFormatter::MilesMeters).at(4), 402.336);
    QCOMPARE(UnitFormatter::trackDistanceIntervals(UnitFormatter::MilesFeet).at(4), 402.336);
    QCOMPARE(UnitFormatter::trackDistanceIntervals(UnitFormatter::MilesYards).at(4), 402.336);
}

void MapViewTest::splitsTrackByElevation()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(directory.filePath(QStringLiteral("hills.gpx")));
    QVERIFY(source.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <extensions><split_type>uphill_downhill</split_type></extensions>
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>100</ele></trkpt>
            <trkpt lat="0" lon="0.001"><ele>130</ele></trkpt>
            <trkpt lat="0" lon="0.002"><ele>160</ele></trkpt>
            <trkpt lat="0" lon="0.00201"><ele>900</ele></trkpt>
            <trkpt lat="0" lon="0.003"><ele>190</ele></trkpt>
            <trkpt lat="0" lon="0.004"><ele>170</ele></trkpt>
            <trkpt lat="0" lon="0.005"><ele>140</ele></trkpt>
            <trkpt lat="0" lon="0.006"><ele>100</ele></trkpt>
        </trkseg><trkseg>
            <trkpt lat="1" lon="1"/><trkpt lat="1" lon="1.001"/>
            <trkpt lat="1" lon="1.002"/><trkpt lat="1" lon="1.003"/>
        </trkseg></trk></gpx>)";
    QCOMPARE(source.write(gpx), gpx.size());
    source.close();
    const auto path = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(path);
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
    const auto type = QStringLiteral("uphill_downhill");
    QCOMPARE(tracks.splitOptions(0).value(QStringLiteral("type")).toString(), type);
    const auto result = tracks.intervals(0);
    const auto rows = result.value(QStringLiteral("rows")).toList();
    QCOMPARE(rows.size(), 2);
    QVERIFY(!result.value(QStringLiteral("truncated")).toBool());
    const auto uphill = rows.first().toMap();
    const auto downhill = rows.last().toMap();
    QCOMPARE(uphill.value(QStringLiteral("title")).toString(), QStringLiteral("Uphill 1"));
    QCOMPARE(downhill.value(QStringLiteral("title")).toString(), QStringLiteral("Downhill 1"));
    QVERIFY(uphill.value(QStringLiteral("grade")).toDouble() > 0);
    QVERIFY(uphill.value(QStringLiteral("grade")).toDouble() < 70);
    QVERIFY(downhill.value(QStringLiteral("grade")).toDouble() < 0);
    QCOMPARE(downhill.value(QStringLiteral("start")), uphill.value(QStringLiteral("end")));
    QCOMPARE(downhill.value(QStringLiteral("end")).toPointF(), QPointF(0.006, 0));
    const auto overview = tracks.overview(0);
    // The reversals beside the rejected 900 m spike leave 160 m as the smoothed summit.
    QCOMPARE(overview.value("elevationGain").toDouble(), 60);
    QCOMPARE(overview.value("elevationLoss").toDouble(), 60);
    TrackList list;
    list.setTracks(&tracks);
    list.setSearching(true);
    for (const QString type : {QStringLiteral("UPHILL"), QStringLiteral("DOWNHILL")}) {
        list.setOrganization({{"type", type}, {"stepSize", 50}});
        QCOMPARE(list.groups().size(), 1);
        QCOMPARE(list.groups().first().toMap().value("key").toString(), QStringLiteral("50"));
    }
    QVERIFY(tracks.setSplitOptions(0, type, 0));
    Tracks reopened(path);
    QCOMPARE(reopened.intervals(0), result);

    // Each segment is approximated independently; sparse and missing
    // elevation data do not invent climbs or bridge segment boundaries.
    QFile cases(directory.filePath(QStringLiteral("elevation-cases.gpx")));
    QVERIFY(cases.open(QIODevice::WriteOnly));
    const QByteArray caseGpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>0</ele></trkpt>
            <trkpt lat="0" lon="0.001"><ele>10</ele></trkpt>
            <trkpt lat="0" lon="0.002"><ele>20</ele></trkpt>
            <trkpt lat="0" lon="0.003"><ele>30</ele></trkpt>
        </trkseg><trkseg>
            <trkpt lat="1" lon="1"><ele>100</ele></trkpt>
            <trkpt lat="1" lon="1.001"><ele>90</ele></trkpt>
            <trkpt lat="1" lon="1.002"><ele>80</ele></trkpt>
            <trkpt lat="1" lon="1.003"><ele>70</ele></trkpt>
        </trkseg><trkseg>
            <trkpt lat="2" lon="2"><ele>500</ele></trkpt>
            <trkpt lat="2" lon="2.001"><ele>600</ele></trkpt>
            <trkpt lat="2" lon="2.002"><ele>700</ele></trkpt>
        </trkseg><trkseg>
            <trkpt lat="3" lon="3"/>
            <trkpt lat="3" lon="3.001"><ele>10</ele></trkpt>
            <trkpt lat="3" lon="3.002"><ele>20</ele></trkpt>
            <trkpt lat="3" lon="3.003"><ele>30</ele></trkpt>
        </trkseg></trk></gpx>)";
    QCOMPARE(cases.write(caseGpx), caseGpx.size());
    cases.close();
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(cases.fileName())));
    const auto summary = tracks.overview(tracks.rowForFile(QStringLiteral("elevation-cases.gpx")));
    QCOMPARE(summary.value("elevationGain").toDouble(), 30);
    QCOMPARE(summary.value("elevationLoss").toDouble(), 30);
    QCOMPARE(summary.value("minElevation").toDouble(), 0);
    QCOMPARE(summary.value("maxElevation").toDouble(), 700);
}

void MapViewTest::selectsTrackIntervalWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile input(directory.filePath(QStringLiteral("morning.gpx")));
    QVERIFY(input.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg>
            <trkpt lat="56.92607" lon="24.159547"><ele>5</ele><time>2026-11-30T12:00:00Z</time></trkpt>
            <trkpt lat="56.926096667" lon="24.160031333"><ele>12</ele><time>2026-11-30T12:00:15Z</time></trkpt>
            <trkpt lat="56.926123333" lon="24.160515667"><ele>18</ele><time>2026-11-30T12:00:30Z</time></trkpt>
            <trkpt lat="56.92615" lon="24.1610"><ele>25</ele><time>2026-11-30T12:00:45Z</time></trkpt>
        </trkseg></trk></gpx>)";
    QCOMPARE(input.write(gpx), gpx.size());
    input.close();
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(input.fileName())));
    tracks.setShown(0, false);

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    window->showMaximized();
    QTRY_VERIFY(window->visibility() == QWindow::Maximized || window->visibility() == QWindow::FullScreen);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    tap(item("trackEntry")->mapToScene(QPointF(40, item("trackEntry")->height() / 2)).toPoint());
    QTRY_VERIFY(item("trackSplit") && item("trackSplit")->isVisible());
    waitForLayers(window);
    QVERIFY(!window->grabWindow().isNull());
    QTRY_VERIFY(item("splitTrackSegment-0") && item("splitTrackSegment-0")->isVisible());
    tap(sceneCenter(item("splitTrackSegment-0")));
    QTRY_VERIFY(item("trackSplitType") && item("trackSplitType")->isVisible());
    auto *segmentType = item("trackSplitType");
    auto *segmentPopup = segmentType->property("popup").value<QObject *>();
    QVERIFY(segmentPopup);
    tap(sceneCenter(segmentType));
    QTRY_VERIFY(segmentPopup->property("visible").toBool());
    auto *segmentChoices = segmentPopup->property("contentItem").value<QQuickItem *>();
    QVERIFY(segmentChoices);
    auto *segmentTime = sceneItem(segmentChoices, QStringLiteral("trackSplitType-time"));
    QTRY_VERIFY(segmentTime && segmentTime->isVisible());
    tap(sceneCenter(segmentTime));
    QTRY_COMPARE(item("trackSplitInterval")->property("currentValue").toDouble(), 15);
    auto *accessibleInterval = QAccessible::queryAccessibleInterface(item("trackSplitInterval"));
    QVERIFY(accessibleInterval);
    QCOMPARE(accessibleInterval->role(), QAccessible::ComboBox);
    QCOMPARE(accessibleInterval->text(QAccessible::Name), QStringLiteral("Time interval"));
    tap(sceneCenter(item("saveTrackSplit")));
    QTRY_VERIFY(item("trackInterval-1") && item("trackInterval-1")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-track-segment-intervals.png"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!item("trackInterval-1") || !item("trackInterval-1")->isVisible());
    tap(sceneCenter(item("trackSplit")));
    QTRY_VERIFY(item("trackSplitType") && item("trackSplitType")->isVisible());
    auto *type = item("trackSplitType");
    auto *popup = type->property("popup").value<QObject *>();
    QVERIFY(popup);
    tap(sceneCenter(type));
    QTRY_VERIFY(popup->property("visible").toBool());
    auto *choices = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(choices);
    auto *byElevation = sceneItem(choices, QStringLiteral("trackSplitType-uphill_downhill"));
    QTRY_VERIFY(byElevation && byElevation->isVisible());
    tap(sceneCenter(byElevation));
    QTRY_VERIFY(!popup->property("visible").toBool());
    QTRY_VERIFY(!item("trackSplitInterval")->isVisible());
    const auto settings = directory.filePath(QStringLiteral("tracks/selection.ini"));
    const auto parkedSettings = settings + QStringLiteral(".parked");
    QVERIFY(QFile::rename(settings, parkedSettings));
    QVERIFY(QDir().mkdir(settings));
    tap(sceneCenter(item("saveTrackSplit")));
    auto *splitError = item("trackSplitError");
    QTRY_VERIFY(splitError && splitError->isVisible());
    auto *accessibleSplitError = QAccessible::queryAccessibleInterface(splitError);
    QVERIFY(accessibleSplitError);
    QCOMPARE(accessibleSplitError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleSplitError->text(QAccessible::Name), tracks.error());
    QVERIFY(QDir().rmdir(settings));
    QVERIFY(QFile::rename(parkedSettings, settings));
    tap(sceneCenter(item("saveTrackSplit")));
    QTRY_VERIFY(item("openTrackIntervals") && item("openTrackIntervals")->isVisible());
    tap(sceneCenter(item("openTrackIntervals")));
    QTRY_VERIFY(item("trackInterval-0") && item("trackInterval-0")->isVisible());
    QVERIFY(item("trackInterval-0")->property("text").toString().startsWith(QStringLiteral("Uphill 1:")));
    saveScreenshot(window, QStringLiteral("phone-track-slope.png"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!item("trackInterval-0") || !item("trackInterval-0")->isVisible());
    tap(sceneCenter(item("trackSplit")));
    QTRY_VERIFY(type->isVisible());
    tap(sceneCenter(type));
    QTRY_VERIFY(popup->property("visible").toBool());
    choices = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(choices);
    auto *distance = sceneItem(choices, QStringLiteral("trackSplitType-distance"));
    QTRY_VERIFY(distance && distance->isVisible());
    tap(sceneCenter(distance));
    QTRY_COMPARE(accessibleInterval->text(QAccessible::Name), QStringLiteral("Distance interval"));
    tap(sceneCenter(type));
    QTRY_VERIFY(popup->property("visible").toBool());
    choices = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(choices);
    auto *timed = sceneItem(choices, QStringLiteral("trackSplitType-time"));
    QTRY_VERIFY(timed && timed->isVisible());
    tap(sceneCenter(timed));
    QTRY_VERIFY(!popup->property("visible").toBool());
    QTRY_COMPARE(item("trackSplitInterval")->property("currentValue").toDouble(), 15);
    QCOMPARE(accessibleInterval->text(QAccessible::Name), QStringLiteral("Time interval"));
    saveScreenshot(window, QStringLiteral("phone-track-split.png"));
    tap(sceneCenter(item("saveTrackSplit")));
    QTRY_VERIFY(item("openTrackIntervals") && item("openTrackIntervals")->isVisible());
    tap(sceneCenter(item("openTrackIntervals")));
    QTRY_VERIFY(item("trackInterval-1") && item("trackInterval-1")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-track-intervals.png"));
    tap(sceneCenter(item("trackInterval-1")));
    QTRY_VERIFY(tracks.isShown(0));
    const QPointF expected(24.160031333, 56.926096667);
    QTRY_VERIFY(QLineF(map->center(), expected).length() < 0.00001);
    QTRY_VERIFY(item("placePanel")->isVisible());
}

void MapViewTest::selectsTrackChartPointWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile input(directory.filePath(QStringLiteral("afternoon.gpx")));
    QVERIFY(input.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>4</ele><time>2026-11-30T12:00:00Z</time></trkpt>
            <trkpt lat="0" lon="0.001"><ele>9</ele><time>2026-11-30T12:00:30Z</time></trkpt>
            <trkpt lat="0" lon="0.0015"><ele>7</ele></trkpt>
            <trkpt lat="0" lon="0.002"><ele>6</ele><time>2026-11-30T12:01:00Z</time></trkpt>
        </trkseg></trk></gpx>)";
    QCOMPARE(input.write(gpx), gpx.size());
    input.close();
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(input.fileName())));
    tracks.setShown(0, false);

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {0, 0}, 16);
    QTRY_VERIFY(map->mapAvailable());

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    tap(item("trackEntry")->mapToScene(QPointF(40, item("trackEntry")->height() / 2)).toPoint());
    QTRY_VERIFY(item("openTrackAnalysis") && item("openTrackAnalysis")->isVisible());
    waitForLayers(window);
    QVERIFY(!window->grabWindow().isNull());
    tap(sceneCenter(item("openTrackAnalysis")));
    QTRY_VERIFY(item("trackChartPlot") && item("trackChartPlot")->isVisible());
    waitForLayers(window);
    QVERIFY(!window->grabWindow().isNull());
    auto *plot = item("trackChartPlot");
    QFile trailingFile(directory.filePath(QStringLiteral("trailing.gpx")));
    QVERIFY(trailingFile.open(QIODevice::WriteOnly));
    const QByteArray trailingGpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg>
      <trkpt lat="0" lon="0"><ele>1</ele><time>2026-12-01T01:00:00Z</time></trkpt>
      <trkpt lat="0" lon="0.001"><ele>2</ele><time>2026-12-01T01:01:00Z</time></trkpt>
      <trkpt lat="0" lon="0.002"><ele>3</ele></trkpt>
      </trkseg></trk></gpx>)";
    QCOMPARE(trailingFile.write(trailingGpx), trailingGpx.size());
    trailingFile.close();
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(trailingFile.fileName())));
    auto *analysisPage = item("trackAnalysisPage");
    const auto savedAnalysis = analysisPage->property("analysis");
    QVERIFY(analysisPage->setProperty("analysis", tracks.chart(tracks.rowForFile(QStringLiteral("trailing.gpx")))));
    const auto chooseAxis = [&](const char *choice) {
        applyChartChoice(window, touch, "chooseTrackChartAxis", {choice});
    };
    const auto chooseMetrics = [&](std::initializer_list<const char *> choices) {
        applyChartChoice(window, touch, "chooseTrackChartMetrics", choices);
    };
    chooseAxis("trackChartAxis-timestamp");
    QTRY_COMPARE(analysisPage->property("axis").toString(), QStringLiteral("timestamp"));
    tap(plot->mapToScene(QPointF(plot->width() * 0.97, plot->height() * 0.1)).toPoint());
    QTRY_VERIFY(item("showTrackChartPoint")->isEnabled());
    const auto trailingTime = QDateTime::fromString(QStringLiteral("2026-12-01T01:01:00Z"), Qt::ISODate).toLocalTime();
    QVERIFY(item("trackChartSelection")->property("text").toString().contains(
        QLocale().toString(trailingTime.time(), QLocale::LongFormat)));
    QVERIFY(item("trackChartSelection")->property("text").toString().contains(QStringLiteral("3 m")));
    saveScreenshot(window, QStringLiteral("track-analysis-trailing-missing.png"));
    QVERIFY(analysisPage->setProperty("analysis", savedAnalysis));
    chooseAxis("trackChartAxis-distance");
    QTRY_COMPARE(analysisPage->property("axis").toString(), QStringLiteral("distance"));
    QFile gapFile(directory.filePath(QStringLiteral("filled-gap.gpx")));
    QVERIFY(gapFile.open(QIODevice::WriteOnly));
    const QByteArray gapGpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg>
      <trkpt lat="0" lon="0"><ele>30</ele></trkpt>
      <trkpt lat="0" lon="0.001"><ele>50</ele></trkpt>
      <trkpt lat="0" lon="0.002"></trkpt>
      <trkpt lat="0" lon="0.003"><ele>30</ele></trkpt>
      <trkpt lat="0" lon="0.004"><ele>50</ele></trkpt>
      </trkseg></trk></gpx>)";
    QCOMPARE(gapFile.write(gapGpx), gapGpx.size());
    gapFile.close();
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(gapFile.fileName())));
    QVERIFY(analysisPage->setProperty("analysis", tracks.chart(tracks.rowForFile(QStringLiteral("filled-gap.gpx")))));
    QTRY_COMPARE(analysisPage->property("sectionCount").toInt(), 2);
    waitForLayers(window);
    const auto filledSectionsWithoutBridge = [&] {
        const QImage frame = window->grabWindow();
        if (frame.isNull())
            return false;
        const auto colorAt = [&](qreal x) {
            const auto scene = plot->mapToScene(QPointF(plot->width() * x, plot->height() * 0.75));
            const auto pixel = (scene * frame.devicePixelRatio()).toPoint();
            return frame.rect().contains(pixel) ? frame.pixelColor(pixel) : QColor();
        };
        const QColor left = colorAt(0.125);
        const QColor gap = colorAt(0.5);
        const QColor right = colorAt(0.875);
        const QColor highlight = plot->property("highlight").value<QColor>();
        if (!left.isValid() || !gap.isValid() || !right.isValid() || !highlight.isValid())
            return false;
        const auto blended = [&](const QColor &actual) {
            return qAbs(actual.red() - (gap.red() + highlight.red()) / 2) <= 8
                && qAbs(actual.green() - (gap.green() + highlight.green()) / 2) <= 8
                && qAbs(actual.blue() - (gap.blue() + highlight.blue()) / 2) <= 8;
        };
        const auto difference = qMax(qAbs(highlight.red() - gap.red()),
                                qMax(qAbs(highlight.green() - gap.green()),
                                     qAbs(highlight.blue() - gap.blue())));
        return difference > 40 && blended(left) && blended(right);
    };
    QTRY_VERIFY_WITH_TIMEOUT(filledSectionsWithoutBridge(), 10000);
    saveScreenshot(window, QStringLiteral("track-analysis-filled-gap.png"));
    tap(plot->mapToScene(QPointF(plot->width() * 0.15, plot->height() / 2)).toPoint());
    QTRY_VERIFY(item("showTrackChartPoint")->isEnabled());
    QVERIFY(analysisPage->property("selected").toMap().value(QStringLiteral("location")).toPointF().x() < 0.0025);
    tap(plot->mapToScene(QPointF(plot->width() * 0.85, plot->height() / 2)).toPoint());
    QTRY_VERIFY(analysisPage->property("selected").toMap().value(QStringLiteral("location")).toPointF().x() > 0.0025);
    QVERIFY(analysisPage->setProperty("analysis", savedAnalysis));
    QFile segmentsFile(directory.filePath(QStringLiteral("segments.gpx")));
    QVERIFY(segmentsFile.open(QIODevice::WriteOnly));
    const QByteArray segmentsGpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk>
      <trkseg><trkpt lat="0" lon="0"><ele>1</ele><time>2026-12-01T01:00:00Z</time></trkpt>
      <trkpt lat="0" lon="0.001"><ele>2</ele><time>2026-12-01T01:01:00Z</time></trkpt></trkseg>
      <trkseg><trkpt lat="0" lon="0.002"><ele>3</ele><time>2026-12-01T00:59:00Z</time></trkpt>
      <trkpt lat="0" lon="0.003"><ele>4</ele><time>2026-12-01T01:01:00Z</time></trkpt></trkseg>
      </trk></gpx>)";
    QCOMPARE(segmentsFile.write(segmentsGpx), segmentsGpx.size());
    segmentsFile.close();
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(segmentsFile.fileName())));
    QVERIFY(analysisPage->setProperty("analysis", tracks.chart(tracks.rowForFile(QStringLiteral("segments.gpx")))));
    chooseAxis("trackChartAxis-timestamp");
    QTRY_COMPARE(analysisPage->property("axis").toString(), QStringLiteral("timestamp"));
    tap(plot->mapToScene(QPointF(plot->width() * 0.97, plot->height() / 2)).toPoint());
    QTRY_VERIFY(item("showTrackChartPoint")->isEnabled());
    const auto selectedGapTime = QDateTime::fromString(QStringLiteral("2026-12-01T01:02:00Z"), Qt::ISODate).toLocalTime();
    QVERIFY(item("trackChartSelection")->property("text").toString().contains(
        QLocale().toString(selectedGapTime.time(), QLocale::LongFormat)));
    saveScreenshot(window, QStringLiteral("track-analysis-segment-clock.png"));
    QVERIFY(analysisPage->setProperty("analysis", savedAnalysis));
    chooseAxis("trackChartAxis-distance");
    QTRY_COMPARE(analysisPage->property("axis").toString(), QStringLiteral("distance"));
    tap(plot->mapToScene(QPointF(plot->width() * 0.75, plot->height() / 2)).toPoint());
    auto *show = item("showTrackChartPoint");
    QTRY_VERIFY(show && show->isEnabled());
    chooseAxis("trackChartAxis-timestamp");
    QTRY_COMPARE(item("trackAnalysisPage")->property("axis").toString(), QStringLiteral("timestamp"));
    QVERIFY(!show->isEnabled());
    chooseAxis("trackChartAxis-distance");
    QTRY_COMPARE(item("trackAnalysisPage")->property("axis").toString(), QStringLiteral("distance"));
    chooseMetrics({"trackChartMetric-elevation", "trackChartMetric-slope"});
    QTRY_COMPARE(item("trackAnalysisPage")->property("metric").toString(), QStringLiteral("slope"));
    chooseMetrics({"trackChartMetric-slope", "trackChartMetric-speed"});
    QTRY_COMPARE(analysisPage->property("metric").toString(), QStringLiteral("speed"));
    chooseAxis("trackChartAxis-elapsed");
    QTRY_COMPARE(item("trackAnalysisPage")->property("axis").toString(), QStringLiteral("elapsed"));
    chooseMetrics({"trackChartMetric-speed", "trackChartMetric-elevation"});
    QTRY_COMPARE(item("trackAnalysisPage")->property("metric").toString(), QStringLiteral("elevation"));
    tap(plot->mapToScene(QPointF(plot->width() * 0.97, plot->height() * 0.85)).toPoint());
    QTRY_VERIFY(show && show->isEnabled());
    QVERIFY(item("trackChartSelection")->property("text").toString().contains(QStringLiteral("0:00:30")));
    chooseAxis("trackChartAxis-timestamp");
    QTRY_COMPARE(item("trackAnalysisPage")->property("axis").toString(), QStringLiteral("timestamp"));
    QVERIFY(show->isEnabled());
    const auto selectedTime = QDateTime::fromString(QStringLiteral("2026-11-30T12:00:30Z"), Qt::ISODate).toLocalTime();
    QVERIFY(item("trackChartSelection")->property("text").toString().contains(
        QLocale().toString(selectedTime.time(), QLocale::LongFormat)));
    saveScreenshot(window, QStringLiteral("track-analysis-time-of-day.png"));
    QVERIFY(show->isEnabled());
    QCOMPARE(item("trackAnalysisPage")->property("sectionCount").toInt(), 2);
    chooseAxis("trackChartAxis-distance");
    QTRY_COMPARE(item("trackAnalysisPage")->property("axis").toString(), QStringLiteral("distance"));
    QVERIFY(show->isEnabled());
    chooseMetrics({"trackChartMetric-slope"});
    QTRY_VERIFY(item("trackAnalysisPage")->property("combined").toBool());
    QVERIFY(item("trackChartSlopeRange")->isVisible());
    QVariant gap;
    QVERIFY(QMetaObject::invokeMethod(analysisPage, "slopeAt", Q_RETURN_ARG(QVariant, gap),
                                      Q_ARG(double, -1.0)));
    QVERIFY(gap.isNull());
    tap(plot->mapToScene(QPointF(plot->width() * 0.5, plot->height() / 2)).toPoint());
    QTRY_VERIFY(item("trackChartSelection")->property("text").toString().contains(QStringLiteral("Slope ")));
    saveScreenshot(window, QStringLiteral("track-analysis-combined.png"));
    tap(plot->mapToScene(QPointF(plot->width() * 0.97, plot->height() * 0.85)).toPoint());
    QVERIFY(show->isEnabled());
    chooseAxis("trackChartAxis-timestamp");
    QTRY_COMPARE(item("trackAnalysisPage")->property("axis").toString(), QStringLiteral("timestamp"));
    QVERIFY(show->isEnabled());
    saveScreenshot(window, QStringLiteral("phone-track-analysis.png"));
    QFile missingTimeFile(directory.filePath(QStringLiteral("segments-missing-time.gpx")));
    QVERIFY(missingTimeFile.open(QIODevice::WriteOnly));
    auto missingTimeGpx = segmentsGpx;
    missingTimeGpx.replace("<time>2026-12-01T01:00:00Z</time>", "");
    QCOMPARE(missingTimeFile.write(missingTimeGpx), missingTimeGpx.size());
    missingTimeFile.close();
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(missingTimeFile.fileName())));
    QVERIFY(analysisPage->setProperty("analysis", tracks.chart(tracks.rowForFile(QStringLiteral("segments-missing-time.gpx")))));
    QVERIFY(analysisPage->property("combined").toBool());
    QCOMPARE(analysisPage->property("extent").toDouble(), 120000.0);
    const auto combinedOrigin = analysisPage->property("axisStart").toDouble();
    QVariant lateSlope;
    QVERIFY(QMetaObject::invokeMethod(analysisPage, "slopeAt", Q_RETURN_ARG(QVariant, lateSlope),
                                      Q_ARG(double, combinedOrigin + 90000.0)));
    QVERIFY(!lateSlope.isNull());
    saveScreenshot(window, QStringLiteral("track-analysis-combined-missing-time.png"));
    chooseAxis("trackChartAxis-elapsed");
    QTRY_COMPARE(analysisPage->property("axis").toString(), QStringLiteral("elapsed"));
    QCOMPARE(analysisPage->property("extent").toDouble(), 120.0);
    QVERIFY(QMetaObject::invokeMethod(analysisPage, "slopeAt", Q_RETURN_ARG(QVariant, lateSlope),
                                      Q_ARG(double, 90.0)));
    QVERIFY(!lateSlope.isNull());
    chooseAxis("trackChartAxis-timestamp");
    QTRY_COMPARE(analysisPage->property("axis").toString(), QStringLiteral("timestamp"));
    chooseMetrics({"trackChartMetric-elevation"});
    QTRY_COMPARE(analysisPage->property("metric").toString(), QStringLiteral("slope"));
    QCOMPARE(analysisPage->property("extent").toDouble(), 120000.0);
    tap(plot->mapToScene(QPointF(plot->width() * 0.97, plot->height() / 2)).toPoint());
    QTRY_VERIFY(show->isEnabled());
    const auto selectedLocation = analysisPage->property("selected").toMap().value(QStringLiteral("location")).toPointF();
    QVERIFY(selectedLocation.x() >= 0.002);
    saveScreenshot(window, QStringLiteral("track-analysis-general-slope.png"));
    tap(sceneCenter(show));
    QTRY_VERIFY(tracks.isShown(0));
    QTRY_VERIFY(QLineF(map->center(), selectedLocation).length() < 0.00001);
    QTRY_VERIFY(!item("trackAnalysisPage"));
    QTRY_VERIFY(item("placePanel")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-track-chart-point.png"));
}

void MapViewTest::selectsCombinedSlopeOnlyWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile input(directory.filePath(QStringLiteral("missing.gpx")));
    QVERIFY(input.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1"><trk>
      <trkseg><trkpt lat="0" lon="0"><ele>1</ele><time>2026-12-01T00:59:00Z</time></trkpt>
      <trkpt lat="0" lon="0.001"><ele>2</ele><time>2026-12-01T01:00:00Z</time></trkpt></trkseg>
      <trkseg><trkpt lat="0" lon="0.002"><ele>3</ele></trkpt>
      <trkpt lat="0" lon="0.003"><ele>4</ele><time>2026-12-01T01:01:00Z</time></trkpt></trkseg></trk></gpx>)";
    QCOMPARE(input.write(gpx), gpx.size());
    input.close();
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(input.fileName())));
    const int row = tracks.rowForFile(QStringLiteral("missing.gpx"));
    QVERIFY(row >= 0);
    tracks.setShown(row, false);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {0, 0}, 16);
    QTRY_VERIFY(map->mapAvailable());
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(item("trackEntry") && item("trackEntry")->isVisible());
    QCOMPARE(item("trackEntry")->property("fileName").toString(), QStringLiteral("missing.gpx"));
    tap(item("trackEntry")->mapToScene(QPointF(40, item("trackEntry")->height() / 2)).toPoint());
    QTRY_VERIFY(item("openTrackAnalysis") && item("openTrackAnalysis")->isVisible());
    waitForLayers(window);
    tap(sceneCenter(item("openTrackAnalysis")));
    QTRY_VERIFY(item("trackChartPlot") && item("trackChartPlot")->isVisible());
    waitForLayers(window);
    auto *page = item("trackAnalysisPage");
    QCOMPARE(page->property("trackRow").toInt(), row);
    auto *plot = item("trackChartPlot");
    applyChartChoice(window, touch, "chooseTrackChartMetrics", {"trackChartMetric-slope"});
    QTRY_VERIFY(page->property("combined").toBool());
    applyChartChoice(window, touch, "chooseTrackChartAxis", {"trackChartAxis-timestamp"});
    QTRY_COMPARE(page->property("axis").toString(), QStringLiteral("timestamp"));
    const auto sections = page->property("sections").toList();
    const auto slopeSections = page->property("slopeSections").toList();
    QVERIFY(!sections.isEmpty() && !slopeSections.isEmpty());
    const auto elevation = sections.first().toList();
    QVERIFY(elevation.size() >= 2);
    const auto a = elevation.first().toMap().value(QStringLiteral("timestamp")).toDouble();
    const auto b = elevation.last().toMap().value(QStringLiteral("timestamp")).toDouble();
    QVERIFY(b > a);
    const auto slope = slopeSections.first().toList();
    const double overlap = (a + b) / 2;
    QVERIFY(overlap > slope.first().toMap().value(QStringLiteral("timestamp")).toDouble());
    QVERIFY(overlap < slope.last().toMap().value(QStringLiteral("timestamp")).toDouble());
    const double origin = page->property("axisStart").toDouble();
    const double extent = page->property("extent").toDouble();
    const double inset = plot->property("inset").toDouble();
    const auto tapTime = [&](double value) {
        const double x = inset + (value - origin) / extent * (plot->width() - 2 * inset);
        tap(plot->mapToScene(QPointF(x, plot->height() / 2)).toPoint());
    };
    tapTime(overlap);
    QTRY_VERIFY(!page->property("selected").isNull());
    QVERIFY(!page->property("selectedSlope").toBool());
    const double lastElevation = elevation.last().toMap().value(QStringLiteral("timestamp")).toDouble();
    const double lastSlope = slope.last().toMap().value(QStringLiteral("timestamp")).toDouble();
    QVERIFY(lastSlope > lastElevation);
    tapTime((lastSlope + lastElevation) / 2);
    QTRY_VERIFY(page->property("selectedSlope").toBool());
    const auto selected = page->property("selected").toMap();
    const auto location = selected.value(QStringLiteral("location")).toPointF();
    QVERIFY(location.x() >= 0.002);
    const auto text = item("trackChartSelection")->property("text").toString();
    QVERIFY(text.contains(QStringLiteral("Elevation unavailable")));
    QVERIFY(text.contains(QStringLiteral("Slope ") + QLocale().toString(selected.value(QStringLiteral("value")).toDouble(), 'f', 1) + QStringLiteral("%")));
    saveScreenshot(window, QStringLiteral("track-analysis-combined-slope-only.png"));
    auto *show = item("showTrackChartPoint");
    QVERIFY(show && show->isEnabled());
    tap(sceneCenter(show));
    QTRY_VERIFY(tracks.isShown(row));
    QTRY_VERIFY(QLineF(map->center(), location).length() < 0.00001);
    QTRY_VERIFY(!item("trackAnalysisPage"));
    QTRY_VERIFY(item("placePanel")->isVisible());
}

void MapViewTest::joinsSinglePointTrackSegments()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(directory.filePath(QStringLiteral("survey.gpx")));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <extensions><is_join_segments>true</is_join_segments></extensions>
        <trk><trkseg/><trkseg>
            <trkpt lat="0" lon="0"><time>2026-11-30T12:00:00Z</time></trkpt>
        </trkseg><trkseg>
            <trkpt lat="0" lon="0.001"><time>2026-11-30T12:01:00Z</time></trkpt>
        </trkseg></trk></gpx>)";
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write(gpx), gpx.size());
    source.close();

    const auto path = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(path);
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
    QVERIFY(!tracks.setJoinSegments(-1, true));
    QVERIFY(tracks.overview(0).value(QStringLiteral("canJoinSegments")).toBool());
    QVERIFY(!tracks.overview(0).value(QStringLiteral("joinSegments")).toBool());
    QVERIFY(tracks.visibleSegments().isEmpty());
    QCOMPARE(tracks.overview(0).value(QStringLiteral("duration")).toDouble(), 0);
    QVERIFY(tracks.setSplitOptions(0, QStringLiteral("time"), 30));
    QVERIFY(tracks.intervals(0).value(QStringLiteral("rows")).toList().isEmpty());

    // Block the settings file, so a failed update must leave the track unchanged.
    const auto ini = QDir(path).filePath(QStringLiteral("selection.ini"));
    const auto movedIni = ini + QStringLiteral(".bak");
    QVERIFY(QFile::rename(ini, movedIni));
    QVERIFY(QDir().mkdir(ini));
    QVERIFY(!tracks.setJoinSegments(0, true));
    QVERIFY(!tracks.error().isEmpty());
    QVERIFY(!tracks.overview(0).value(QStringLiteral("joinSegments")).toBool());
    QVERIFY(tracks.visibleSegments().isEmpty());
    QVERIFY(QDir().rmdir(ini));
    QVERIFY(QFile::rename(movedIni, ini));

    QVERIFY(tracks.setJoinSegments(0, true));
    QCOMPARE(tracks.visibleSegments().size(), 1);
    QCOMPARE(tracks.visibleSegments().first().points, (QList<QPointF>{{0, 0}, {0.001, 0}}));
    QCOMPARE(tracks.overview(0).value(QStringLiteral("duration")).toDouble(), 60);
    QVERIFY(tracks.overview(0).value(QStringLiteral("distance")).toDouble() > 111);
    QCOMPARE(tracks.intervals(0).value(QStringLiteral("rows")).toList().size(), 2);
    QCOMPARE(tracks.chart(0).value(QStringLiteral("elapsed")).toDouble(), 60);
    QCOMPARE(tracks.renameTrack(0, QStringLiteral("Kept")), QStringLiteral("Kept"));
    Tracks reopened(path);
    QCOMPARE(reopened.rowCount(), 1);
    QVERIFY(reopened.overview(0).value(QStringLiteral("joinSegments")).toBool());
    QVERIFY(reopened.setJoinSegments(0, false));
    QVERIFY(Tracks(path).visibleSegments().isEmpty());
    QFile original(QDir(path).filePath(QStringLiteral("Kept.gpx")));
    QVERIFY(original.open(QIODevice::ReadOnly));
    QCOMPARE(original.readAll(), gpx);
}

void MapViewTest::showsImportedTrack()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(directory.filePath(QStringLiteral("rive.gpx")));
    QVERIFY(source.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <metadata><name>River route</name></metadata>
        <extensions><color>#ff30e0</color><width>medium</width></extensions>
        <wpt lat="56.92607" lon="24.159547"><name>Trailhead</name><desc>By the river</desc></wpt>
        <trk><trkseg><trkpt lat="56.92607" lon="24.159547"><ele>4</ele><time>2026-11-30T12:00:00Z</time></trkpt>
        <trkpt lat="56.92615" lon="24.1610"><ele>9</ele><time>2026-11-30T12:00:30Z</time></trkpt></trkseg>
        <trkseg><trkpt lat="56.92632" lon="24.1612"><time>2026-11-30T12:01:00Z</time></trkpt>
        <trkpt lat="56.92665" lon="24.1624"><time>2026-11-30T12:02:15Z</time></trkpt></trkseg></trk>
        <rte><rtept lat="56.925" lon="24.1600"/><rtept lat="56.924" lon="24.1616"/></rte>
        </gpx>)";
    QCOMPARE(source.write(gpx), gpx.size());
    source.close();

    const auto path = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(path);
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
    QCOMPARE(tracks.rowCount(), 1);
    QCOMPARE(tracks.visibleSegments().size(), 2);
    QCOMPARE(tracks.visibleSegments().first().points.first(), QPointF(24.159547, 56.92607));
    QCOMPARE(tracks.visibleSegments().first().color, 0xffff30e0u);
    QCOMPARE(tracks.visibleSegments().first().width, QStringLiteral("medium"));
    QVERIFY(!tracks.setAppearance(0, QStringLiteral("#00842b"), QStringLiteral("25")));
    const QPointF approach(24.150, 56.92607);
    const QGeoPositionInfo approachFix({approach.y(), approach.x()}, QDateTime::currentDateTimeUtc());
    const auto wholeTrack = RouteProvider::followTrack({tracks.document(0)}, {}, QStringLiteral("bicycle"),
                                                       {approachFix, -1, true});
    QVERIFY2(wholeTrack.error.isEmpty(), qPrintable(wholeTrack.error));
    QCOMPARE(wholeTrack.points.size(), 5);
    QCOMPARE(wholeTrack.points.first(), approach);
    QCOMPARE(wholeTrack.points.last(), QPointF(24.1624, 56.92665));
    QCOMPARE(Tracks(path).visibleSegments().size(), 2);
    const auto overview = tracks.overview(0);
    QCOMPARE(overview.value(QStringLiteral("points")).toInt(), 4);
    QCOMPARE(overview.value(QStringLiteral("duration")).toDouble(), 105.0);
    QVERIFY(overview.value(QStringLiteral("hasElevation")).toBool());
    QCOMPARE(overview.value(QStringLiteral("minElevation")).toDouble(), 4.0);
    QCOMPARE(overview.value(QStringLiteral("maxElevation")).toDouble(), 9.0);
    const auto distance = overview.value(QStringLiteral("distance")).toDouble();
    QVERIFY(distance > 165 && distance < 175);
    const auto copy = QUrl::fromLocalFile(directory.filePath(QStringLiteral("exported.gpx")));
    QVERIFY(!tracks.exportGpx(QStringLiteral("../rive.gpx"), copy));
    QVERIFY(!tracks.exportGpx(QStringLiteral("rive.gpx"),
                              QUrl::fromLocalFile(QDir(path).filePath(QStringLiteral("rive.gpx")))));
    QVERIFY(tracks.exportGpx(QStringLiteral("rive.gpx"), copy));
    QFile exported(copy.toLocalFile());
    QVERIFY(exported.open(QIODevice::ReadOnly));
    QCOMPARE(exported.readAll(), gpx);

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZED"))
        window->showMaximized();
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    map->restoreMaps({fixture}, {24.1609, 56.92615}, 16);
    QTRY_COMPARE(map->openedMaps(), QList<QUrl>{fixture});
    QTRY_VERIFY(showsTrack(mapImage(window), 0xffff30e0));
    saveScreenshot(window, QStringLiteral("phone-track.png"));
    QVERIFY(tracks.setAppearance(0, QStringLiteral("#a71de1"), QStringLiteral("12")));
    QTRY_VERIFY(showsTrack(mapImage(window), 0xffa71de1));
    saveScreenshot(window, QStringLiteral("phone-track-purple.png"));
    QVERIFY(tracks.setAppearance(0, {}, {}));
    QTRY_VERIFY(showsTrack(mapImage(window), 0xffff30e0));

    auto *action = window->findChild<QObject *>(QStringLiteral("tracksAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("trackShown")));
    waitForLayers(window);
    const auto *toggle = sceneItem(window->contentItem(), QStringLiteral("trackShown"));
    const auto position = sceneCenter(toggle);
    auto *touch = QTest::createTouchDevice();
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(tracks.visibleSegments().isEmpty());
    QVERIFY(Tracks(path).visibleSegments().isEmpty());

    auto *entry = sceneItem(window->contentItem(), QStringLiteral("trackEntry"));
    QVERIFY(entry);
    const auto entryPosition = entry->mapToScene(QPointF(40, entry->height() / 2)).toPoint();
    QTest::touchEvent(window, touch).press(0, entryPosition, window);
    QTest::touchEvent(window, touch).release(0, entryPosition, window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage")));
    waitForLayers(window);
    auto *join = sceneItem(window->contentItem(), QStringLiteral("joinTrackSegments"));
    QVERIFY(join && join->isVisible());
    QVERIFY(!join->property("checked").toBool());
    const auto joinPosition = sceneCenter(join);
    QTest::touchEvent(window, touch).press(0, joinPosition, window);
    QTest::touchEvent(window, touch).release(0, joinPosition, window);
    QTRY_VERIFY(join->property("checked").toBool());
    const auto joined = tracks.overview(0);
    QVERIFY(joined.value(QStringLiteral("distance")).toDouble() > distance + 20);
    QCOMPARE(joined.value(QStringLiteral("duration")).toDouble(), 135.0);
    QCOMPARE(tracks.chart(0).value(QStringLiteral("elapsed")).toDouble(), 135.0);
    QVERIFY(tracks.visibleSegments().isEmpty());
    tracks.setShown(0, true);
    QCOMPARE(tracks.visibleSegments().size(), 1);
    QCOMPARE(tracks.visibleSegments().first().points.size(), 4);
    tracks.setShown(0, false);
    auto *duration = sceneItem(window->contentItem(), QStringLiteral("trackDuration"));
    QTRY_COMPARE(duration->property("text").toString(), QStringLiteral("2 min 15 s"));
    QTRY_COMPARE(join->property("position").toDouble(), 1.0);
    saveScreenshot(window, QStringLiteral("phone-joined-track.png"));
    QTest::touchEvent(window, touch).press(0, joinPosition, window);
    QTest::touchEvent(window, touch).release(0, joinPosition, window);
    QTRY_VERIFY(!join->property("checked").toBool());
    QTRY_COMPARE(duration->property("text").toString(), QStringLiteral("1 min 45 s"));
    auto *waypoint = sceneItem(window->contentItem(), QStringLiteral("trackWaypoint"));
    QVERIFY(waypoint && waypoint->isVisible());
    QCOMPARE(waypoint->property("text").toString(), QStringLiteral("Trailhead"));
    QTest::touchEvent(window, touch).press(0, sceneCenter(waypoint), window);
    QTest::touchEvent(window, touch).release(0, sceneCenter(waypoint), window);
    QTRY_VERIFY(QLineF(map->center(), QPointF(24.159547, 56.92607)).length() < 0.00001);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("placePanel"))->isVisible());

    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage")));
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("trackEntry")));
    waitForLayers(window);
    auto tap = [&](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    entry = sceneItem(window->contentItem(), QStringLiteral("trackEntry"));
    tap(entry->mapToScene(QPointF(40, entry->height() / 2)).toPoint());
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage")));
    waitForLayers(window);

    auto *appearance = sceneItem(window->contentItem(), QStringLiteral("trackAppearance"));
    QVERIFY(appearance && appearance->isVisible());
    tap(sceneCenter(appearance));
    auto *trackColor = sceneItem(window->contentItem(), QStringLiteral("trackColor"));
    QVERIFY(trackColor);
    QTRY_VERIFY(trackColor->isVisible());
    QCOMPARE(trackColor->property("currentValue").toString(), QString());
    auto *trackWidth = sceneItem(window->contentItem(), QStringLiteral("trackWidth"));
    QVERIFY(trackWidth && trackWidth->isVisible());
    QVERIFY(trackColor->setProperty("currentIndex", 9));
    QVERIFY(trackWidth->setProperty("currentIndex", 4));
    auto *customWidth = sceneItem(window->contentItem(), QStringLiteral("customTrackWidth"));
    QTRY_VERIFY(customWidth && customWidth->isVisible());
    QVERIFY(customWidth->setProperty("value", 12));
    saveScreenshot(window, QStringLiteral("phone-track-appearance.png"));
    auto *applyAppearance = sceneItem(window->contentItem(), QStringLiteral("saveTrackAppearance"));
    QVERIFY(applyAppearance && applyAppearance->isVisible());
    const auto settings = QDir(path).filePath(QStringLiteral("selection.ini"));
    const auto parkedSettings = settings + QStringLiteral(".parked");
    QVERIFY(QFile::rename(settings, parkedSettings));
    QVERIFY(QDir().mkdir(settings));
    tap(sceneCenter(applyAppearance));
    auto *appearanceError = sceneItem(window->contentItem(), QStringLiteral("trackAppearanceError"));
    QTRY_VERIFY(appearanceError && appearanceError->isVisible());
    auto *accessibleAppearanceError = QAccessible::queryAccessibleInterface(appearanceError);
    QVERIFY(accessibleAppearanceError);
    QCOMPARE(accessibleAppearanceError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleAppearanceError->text(QAccessible::Name), tracks.error());
    QVERIFY(trackColor->isVisible());
    QVERIFY(QDir().rmdir(settings));
    QVERIFY(QFile::rename(parkedSettings, settings));
    tap(sceneCenter(applyAppearance));
    QTRY_VERIFY(!trackColor->isVisible());
    const auto stored = Tracks(path).appearance(0);
    QCOMPARE(stored.value(QStringLiteral("color")).toString(), QStringLiteral("#a71de1"));
    QCOMPARE(stored.value(QStringLiteral("width")).toString(), QStringLiteral("12"));

    auto *directions = sceneItem(window->contentItem(), QStringLiteral("trackDirections"));
    QVERIFY(directions && directions->isEnabled());
    tap(sceneCenter(directions));
    const auto selectedSegment = QStringLiteral("trackPathOption-1--1");
    QTRY_VERIFY(sceneItem(window->contentItem(), selectedSegment));
    tap(sceneCenter(sceneItem(window->contentItem(), selectedSegment)));
    auto *planner = map->routePlanner();
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(planner->followingTrack());
    QVERIFY(!planner->canSaveTrack());
    const QList<QPointF> expectedPath{{24.1612, 56.92632}, {24.1624, 56.92665}};
    QCOMPARE(planner->points(), expectedPath);
    // A stale selection through the same map entry point as the track page
    // must not replace the route that is already prepared.
    QVERIFY(!map->followTrack(0, 999, -1));
    QVERIFY(!map->followTrack(999, -1, -1));
    QVERIFY(planner->followingTrack());
    QCOMPARE(planner->state(), RoutePlanner::Ready);
    QCOMPARE(planner->points(), expectedPath);
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage")));
    waitForLayers(window);
    saveScreenshot(window, QStringLiteral("phone-follow-track.png"));

    auto *startMode = sceneItem(window->contentItem(), QStringLiteral("trackStartMode"));
    QVERIFY(startMode && startMode->isVisible());
    QCOMPARE(startMode->property("currentIndex").toInt(), 1);
    tap(sceneCenter(startMode));
    const auto startOption = [&] { return sceneItem(window->contentItem(), QStringLiteral("trackStartOption-0")); };
    QTRY_VERIFY(startOption() && startOption()->isVisible());
    tap(sceneCenter(startOption()));
    QTRY_VERIFY(planner->trackFromBeginning());
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QCOMPARE(planner->points(), expectedPath);
    saveScreenshot(window, QStringLiteral("phone-follow-track-from-start.png"));

    auto *connectionMode = sceneItem(window->contentItem(), QStringLiteral("trackConnectionMode"));
    QVERIFY(connectionMode && connectionMode->isVisible());
    QCOMPARE(connectionMode->property("currentIndex").toInt(), 1);
    tap(sceneCenter(connectionMode));
    const auto straightOption = [&] {
        return sceneItem(window->contentItem(), QStringLiteral("trackConnectionOption-0"));
    };
    QTRY_VERIFY(straightOption() && straightOption()->isVisible());
    tap(sceneCenter(straightOption()));
    QTRY_VERIFY(!planner->trackRouteConnections());
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QCOMPARE(planner->points(), expectedPath);
    saveScreenshot(window, QStringLiteral("phone-track-straight-connection.png"));

    planner->startGuidance();
    QVERIFY(planner->guiding());
    planner->pauseGuidance();
    QVERIFY(planner->guidancePaused());
    QTRY_VERIFY(!startMode->isVisible());
    QTRY_VERIFY(!connectionMode->isVisible());
    saveScreenshot(window, QStringLiteral("phone-track-guidance-paused.png"));
    planner->stopGuidance();
    QTRY_VERIFY(startMode->isVisible());
    QTRY_VERIFY(connectionMode->isVisible());
    saveScreenshot(window, QStringLiteral("phone-track-guidance-stopped.png"));

    auto *reverse = sceneItem(window->contentItem(), QStringLiteral("reverseRoute"));
    QVERIFY(reverse && reverse->isVisible());
    tap(sceneCenter(reverse));
    QTRY_COMPARE(planner->points(), (QList<QPointF>{expectedPath.last(), expectedPath.first()}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    auto *clear = sceneItem(window->contentItem(), QStringLiteral("clearRoute"));
    QVERIFY(clear && clear->isVisible());
    revealControl(clear);
    QVERIFY(!window->grabWindow().isNull());
    tap(sceneCenter(clear));
    QTRY_COMPARE(planner->state(), RoutePlanner::Idle);
    QVERIFY(!planner->followingTrack());

    // A disconnected GPX remains navigable if no offline connector can be
    // calculated, but the map must not imply that the gap was road-routed.
    auto disconnected = std::make_shared<OsmAnd::GpxDocument>();
    auto disconnectedTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    for (const QList<QPointF> points : {QList<QPointF>{{0, 0}, {0.001, 0}},
                                       QList<QPointF>{{0.003, 0}, {0.004, 0}}}) {
        auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
        for (const auto &point : points) {
            auto entry = std::make_shared<OsmAnd::GpxDocument::WptPt>();
            entry->position = {point.y(), point.x()};
            segment->points.append(entry);
        }
        disconnectedTrack->segments.append(segment);
    }
    disconnected->tracks.append(disconnectedTrack);
    planner->setTrackRouteConnections(true);
    QVERIFY(planner->followTrack({disconnected}, {}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    auto *warning = sceneItem(window->contentItem(), QStringLiteral("trackConnectionWarning"));
    QTRY_VERIFY(warning && warning->isVisible());
    QVERIFY(!planner->routeWarning().isEmpty());
    connectionMode = sceneItem(window->contentItem(), QStringLiteral("trackConnectionMode"));
    QVERIFY(connectionMode && connectionMode->isVisible());
    tap(sceneCenter(connectionMode));
    QTRY_VERIFY(straightOption() && straightOption()->isVisible());
    tap(sceneCenter(straightOption()));
    QTRY_VERIFY(!planner->trackRouteConnections());
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QTRY_VERIFY(!warning->isVisible());
    planner->clear();

    // Reverse mode on an attached route can recover from a failed recalculation
    // by selecting the original track, and persists for the next selection.
    auto attached = std::make_shared<OsmAnd::GpxDocument>();
    attached->creator = QStringLiteral("OsmAndRouterV2");
    auto attachedTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto attachedSegment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    for (const QPointF point : {QPointF(0, 0), QPointF(0.001, 0)}) {
        auto entry = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        entry->position = {point.y(), point.x()};
        attachedSegment->points.append(entry);
    }
    auto saved = std::make_shared<OsmAnd::GpxDocument::RouteSegment>();
    saved->startTrackPointIndex = QStringLiteral("0");
    saved->length = QStringLiteral("2");
    attachedSegment->routeSegments.append(saved);
    attachedTrack->segments.append(attachedSegment);
    attached->tracks.append(attachedTrack);
    QVERIFY(planner->followTrack({attached}, {}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    reverse = sceneItem(window->contentItem(), QStringLiteral("reverseRoute"));
    QVERIFY(reverse && reverse->isVisible());
    tap(sceneCenter(reverse));
    QTRY_COMPARE(planner->state(), RoutePlanner::Failed);
    auto *reverseMode = sceneItem(window->contentItem(), QStringLiteral("trackReverseMode"));
    QTRY_VERIFY(reverseMode && reverseMode->isVisible());
    tap(sceneCenter(reverseMode));
    const auto originalOption = [&] { return sceneItem(window->contentItem(), QStringLiteral("trackReverseOption-0")); };
    QTRY_VERIFY(originalOption() && originalOption()->isVisible());
    tap(sceneCenter(originalOption()));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(!planner->trackRecalculateReverse());
    QCOMPARE(planner->points(), (QList<QPointF>{{0.001, 0}, {0, 0}}));
    saveScreenshot(window, QStringLiteral("phone-track-reverse-original.png"));
    planner->clear();
    tracks.setShown(0, false);

    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("trackEntry")));
    waitForLayers(window);
    entry = sceneItem(window->contentItem(), QStringLiteral("trackEntry"));
    tap(entry->mapToScene(QPointF(40, entry->height() / 2)).toPoint());
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage")));
    waitForLayers(window);

    QVERIFY(tracks.renameTrack(0, QStringLiteral("../escape")).isEmpty());
    QFile occupied(QDir(path).filePath(QStringLiteral("Kept.gpx")));
    QVERIFY(occupied.open(QIODevice::WriteOnly));
    occupied.close();
    QVERIFY(tracks.renameTrack(0, QStringLiteral("Kept")).isEmpty());
    QVERIFY(occupied.remove());

    auto *rename = window->findChild<QObject *>(QStringLiteral("renameTrackAction"));
    QVERIFY(rename && QMetaObject::invokeMethod(rename, "trigger"));
    auto *name = sceneItem(window->contentItem(), QStringLiteral("newTrackName"));
    QVERIFY(name);
    QTRY_VERIFY(name->isVisible());
    QCOMPARE(name->property("text").toString(), QStringLiteral("rive"));
    auto *renameButton = sceneItem(window->contentItem(), QStringLiteral("confirmTrackRename"));
    QVERIFY(renameButton);
    QVERIFY(name->setProperty("text", QStringLiteral("../escape")));
    tap(sceneCenter(renameButton));
    auto *renameError = sceneItem(window->contentItem(), QStringLiteral("renameTrackError"));
    QTRY_VERIFY(renameError && renameError->isVisible());
    auto *accessibleRenameError = QAccessible::queryAccessibleInterface(renameError);
    QVERIFY(accessibleRenameError);
    QCOMPARE(accessibleRenameError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleRenameError->text(QAccessible::Name), tracks.error());
    QVERIFY(name->setProperty("text", QStringLiteral("River walk")));
    tap(sceneCenter(renameButton));
    const auto renamedPath = QDir(path).filePath(QStringLiteral("River walk.gpx"));
    QTRY_VERIFY(QFile::exists(renamedPath));
    QTRY_VERIFY(!name->isVisible());
    QVERIFY(!QFile::exists(QDir(path).filePath(QStringLiteral("rive.gpx"))));
    QFile renamed(renamedPath);
    QVERIFY(renamed.open(QIODevice::ReadOnly));
    QCOMPARE(renamed.readAll(), gpx);
    renamed.close();
    QVERIFY(Tracks(path).visibleSegments().isEmpty());
    QCOMPARE(Tracks(path).appearance(0), stored);

    QVERIFY(tracks.createFolder(QString(), QStringLiteral("Trips")));
    auto *changeFolder = window->findChild<QObject *>(QStringLiteral("changeTrackFolderAction"));
    QVERIFY(changeFolder && QMetaObject::invokeMethod(changeFolder, "trigger"));
    auto *destination = sceneItem(window->contentItem(), QStringLiteral("overviewTrackDestination"));
    QVERIFY(destination);
    QTRY_VERIFY(destination->isVisible());
    QCOMPARE(destination->property("currentIndex").toInt(), 0);
    QVERIFY(destination->setProperty("currentIndex", 1));
    auto *moveButton = sceneItem(window->contentItem(), QStringLiteral("confirmOverviewTrackMove"));
    QVERIFY(moveButton);
    const auto parkedMovePath = renamedPath + QStringLiteral(".parked");
    QVERIFY(QFile::rename(renamedPath, parkedMovePath));
    tap(sceneCenter(moveButton));
    auto *moveError = sceneItem(window->contentItem(), QStringLiteral("overviewTrackMoveError"));
    QTRY_VERIFY(moveError && moveError->isVisible());
    auto *accessibleMoveError = QAccessible::queryAccessibleInterface(moveError);
    QVERIFY(accessibleMoveError);
    QCOMPARE(accessibleMoveError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleMoveError->text(QAccessible::Name), tracks.error());
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(QFile::rename(parkedMovePath, renamedPath));
    QFile conflict(QDir(path).filePath(QStringLiteral("Trips/River walk.gpx")));
    QVERIFY(conflict.open(QIODevice::WriteOnly));
    QCOMPARE(conflict.write("existing"), qint64(8));
    conflict.close();
    tap(sceneCenter(moveButton));
    auto *cancelConflict = sceneItem(window->contentItem(), QStringLiteral("cancelOverviewTrackConflict"));
    QTRY_VERIFY(cancelConflict && cancelConflict->isVisible());
    tap(sceneCenter(cancelConflict));
    QTRY_VERIFY(!destination->isVisible());
    QVERIFY(QFile::exists(renamedPath));
    QVERIFY(conflict.open(QIODevice::ReadOnly));
    QCOMPARE(conflict.readAll(), QByteArray("existing"));
    conflict.close();
    QVERIFY(QMetaObject::invokeMethod(changeFolder, "trigger"));
    QTRY_VERIFY(destination->isVisible());
    QVERIFY(destination->setProperty("currentIndex", 1));
    tap(sceneCenter(moveButton));
    auto *keepBoth = sceneItem(window->contentItem(), QStringLiteral("duplicateOverviewTrackMove"));
    QTRY_VERIFY(keepBoth && keepBoth->isVisible());
    saveScreenshot(window, QStringLiteral("phone-overview-track-move-conflict.png"));
    tap(sceneCenter(keepBoth));
    const auto movedPath = QDir(path).filePath(QStringLiteral("Trips/River walk (2).gpx"));
    QTRY_VERIFY(QFile::exists(movedPath));
    QTRY_VERIFY(!destination->isVisible());
    QVERIFY(!QFile::exists(renamedPath));
    QCOMPARE(tracks.fileName(0), QStringLiteral("Trips/River walk (2).gpx"));
    QVERIFY(conflict.open(QIODevice::ReadOnly));
    QCOMPARE(conflict.readAll(), QByteArray("existing"));
    conflict.close();
    QCOMPARE(Tracks(path).appearance(0), stored);

    tracks.setShown(0, true);
    QCOMPARE(tracks.visibleSegments().size(), 2);
    QCOMPARE(tracks.visibleSegments().first().color, 0xffa71de1u);
    QCOMPARE(tracks.visibleSegments().first().width, QStringLiteral("12"));
    auto *remove = window->findChild<QObject *>(QStringLiteral("deleteTrackAction"));
    QVERIFY(remove && QMetaObject::invokeMethod(remove, "trigger"));
    auto *removeButton = sceneItem(window->contentItem(), QStringLiteral("confirmTrackDelete"));
    QVERIFY(removeButton);
    QTRY_VERIFY(removeButton->isVisible());
    QCOMPARE(tracks.rowCount(), 1);
    const auto parkedPath = movedPath + QStringLiteral(".parked");
    QVERIFY(QFile::rename(movedPath, parkedPath));
    tap(sceneCenter(removeButton));
    auto *deleteError = sceneItem(window->contentItem(), QStringLiteral("deleteTrackError"));
    QTRY_VERIFY(deleteError && deleteError->isVisible());
    auto *accessibleDeleteError = QAccessible::queryAccessibleInterface(deleteError);
    QVERIFY(accessibleDeleteError);
    QCOMPARE(accessibleDeleteError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleDeleteError->text(QAccessible::Name), tracks.error());
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(QFile::rename(parkedPath, movedPath));
    tap(sceneCenter(removeButton));
    QTRY_COMPARE(tracks.rowCount(), 0);
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage")));
    QVERIFY(!QFile::exists(movedPath));
    QVERIFY(tracks.visibleSegments().isEmpty());
    QCOMPARE(Tracks(path).rowCount(), 0);
}
