#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>

#include "TrackChartTest.h"
#include "tracks/Tracks.h"
#include "tracks/analysis/TrackAnalysis.h"
#include "tracks/analysis/TrackAnalysisService.h"
#include "tracks/rendering/TrackRenderGeometry.h"

#include <QDateTime>
#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>

namespace {

const QByteArray validTrack = R"(
    <trkseg>
        <trkpt lat="0" lon="0"><ele>10</ele><time>2026-12-01T01:00:00Z</time></trkpt>
        <trkpt lat="0" lon="0.001"><ele>20</ele><time>2026-12-01T01:01:00Z</time></trkpt>
        <trkpt lat="0" lon="0.002"><time>2026-12-01T01:02:00Z</time></trkpt>
    </trkseg>)";

bool importGpx(Tracks &tracks, const QTemporaryDir &directory, const QString &name, const QByteArray &body)
{
    QFile source(directory.filePath(name + QStringLiteral(".gpx")));
    if (!source.open(QIODevice::WriteOnly))
        return false;
    const auto gpx = QByteArray(R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">)")
        + body + "</gpx>";
    if (source.write(gpx) != gpx.size())
        return false;
    source.close();
    return tracks.importGpx(QUrl::fromLocalFile(source.fileName()));
}

} // namespace

void TrackChartTest::routeAnalysisPreservesRetainedCoordinates()
{
    using Gpx = OsmAnd::GpxDocument;
    const auto point = [](double latitude, double longitude, double elevation) {
        auto result = std::make_shared<Gpx::WptPt>();
        result->position = {latitude, longitude};
        result->elevation = elevation;
        return result;
    };
    auto first = std::make_shared<Gpx::TrkSegment>();
    first->points = {point(1, 1, 10), point(1, 1.0000000000005, 20),
                     point(1, 1.01, 30), point(91, 2, 40),
                     point(2, 2, 50), point(2, 2.01, 60)};
    auto second = std::make_shared<Gpx::TrkSegment>();
    second->points = {point(3, 3, 70), point(3, 3.01, 80)};
    QVERIFY(first->points[0]->position.longitude != first->points[1]->position.longitude);
    QVERIFY(QPointF(1, 1) == QPointF(1.0000000000005, 1));

    Gpx document;
    auto track = std::make_shared<Gpx::Track>();
    track->segments = {first, second};
    document.tracks = {track};

    // This is the original route-chart analysis path, including malformed
    // coordinate breaks and a fresh path for each segment.
    TrackAnalysis reference;
    reference.collectSamples = true;
    QList<Tracks::Segment> geometry;
    for (const auto &segment : track->segments)
        TrackRenderGeometry::appendSegments(geometry, reference, segment->points, 0, {});
    auto expected = reference.chart();
    expected.insert(QStringLiteral("speed"), QVariantList{});
    expected.insert(QStringLiteral("elapsed"), 0);
    const auto actual = TrackAnalysisService::routeChart(&document);
    QCOMPARE(actual, expected);
    QVERIFY(actual.value(QStringLiteral("distance")).toDouble()
            == expected.value(QStringLiteral("distance")).toDouble());
    const auto sections = actual.value(QStringLiteral("elevation")).toList();
    QCOMPARE(sections.size(), 3);
    QCOMPARE(sections.first().toList().size(), 3);
    QCOMPARE(sections.at(1).toList().size(), 2);
    QCOMPARE(sections.at(2).toList().size(), 2);

    // Prove the fixture distinguishes advancing to the fuzzy-equal point.
    TrackAnalysis naive;
    naive.collectSamples = true;
    naive.startSection();
    QPointF previous(qQNaN(), qQNaN());
    for (int i = 0; i < 3; ++i) {
        const auto &p = first->points[i];
        naive.add(*p, previous);
        previous = QPointF(p->position.longitude, p->position.latitude);
    }
    TrackAnalysis retained;
    retained.collectSamples = true;
    QList<Tracks::Segment> firstGeometry;
    TrackRenderGeometry::appendSegments(firstGeometry, retained, first->points.mid(0, 3), 0, {});
    QVERIFY(naive.chart().value(QStringLiteral("distance")).toDouble()
            != retained.chart().value(QStringLiteral("distance")).toDouble());
}

void TrackChartTest::segmentAnalysisRejectsStaleAndInvalidChoices()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray source = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"><ele>10</ele></trkpt></trkseg></trk>
        <trk><trkseg><trkpt lat="1" lon="1"><ele>30</ele><time>2026-12-01T00:00:00Z</time></trkpt>
        <trkpt lat="1" lon="1.001"><ele>40</ele><time>2026-12-01T00:01:00Z</time></trkpt>
        </trkseg></trk></gpx>)";
    const auto path = directory.filePath(QStringLiteral("track.gpx"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(source), source.size());
    file.close();
    const auto revision = QCryptographicHash::hash(source, QCryptographicHash::Sha256).toHex();
    const QVariantMap choice{{QStringLiteral("segment"), 1}, {QStringLiteral("revision"), revision}};
    const auto chart = TrackAnalysisService::segmentChart(path, choice);
    QCOMPARE(chart.value(QStringLiteral("elapsed")).toDouble(), 60.0);
    const auto samples = chart.value(QStringLiteral("elevation")).toList().first().toList();
    QCOMPARE(samples.first().toMap().value(QStringLiteral("value")).toDouble(), 30.0);
    QCOMPARE(samples.last().toMap().value(QStringLiteral("value")).toDouble(), 40.0);
    QCOMPARE(TrackAnalysisService::segmentIntervals(path, choice, QStringLiteral("time"), 30)
                 .value(QStringLiteral("rows")).toList().size(), 2);
    QVERIFY(TrackAnalysisService::segmentIntervals(path, choice, QStringLiteral("time"), 0).isEmpty());
    QVERIFY(TrackAnalysisService::segmentIntervals(path, choice, QStringLiteral("no_split"), 0).isEmpty());
    auto invalid = choice;
    invalid.insert(QStringLiteral("segment"), 2);
    QVERIFY(TrackAnalysisService::segmentChart(path, invalid).isEmpty());
    invalid.insert(QStringLiteral("segment"), -1);
    QVERIFY(TrackAnalysisService::segmentChart(path, invalid).isEmpty());
    invalid = choice;
    invalid.remove(QStringLiteral("revision"));
    QVERIFY(TrackAnalysisService::segmentChart(path, invalid).isEmpty());
    QVERIFY(TrackAnalysisService::segmentChart(path + QStringLiteral(".missing"), choice).isEmpty());
    QVERIFY(file.open(QIODevice::Append));
    QCOMPARE(file.write("\n"), qint64(1));
    file.close();
    QVERIFY(TrackAnalysisService::segmentChart(path, choice).isEmpty());
    QVERIFY(TrackAnalysisService::segmentIntervals(path, choice, QStringLiteral("time"), 30).isEmpty());
}

void TrackChartTest::routeElevationChartAndMissingData()
{
    QVERIFY(TrackAnalysisService::routeChart(nullptr).isEmpty());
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
    QVERIFY(TrackAnalysisService::routeChart(&document).isEmpty());
    first->elevation = 10;
    second->elevation = 30;
    const auto chart = TrackAnalysisService::routeChart(&document);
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

    const auto startTime = QDateTime::fromString(QStringLiteral("2026-12-14T10:00:00Z"), Qt::ISODate);
    first->timestamp = startTime;
    second->timestamp = startTime.addSecs(60);
    first->speed = 4.0;
    second->speed = 5.0;
    const auto timedChart = TrackAnalysisService::routeChart(&document);
    QVERIFY(!timedChart.value(QStringLiteral("elevation")).toList().isEmpty());
    QCOMPARE(timedChart.value(QStringLiteral("speed")), QVariant(QVariantList{}));
    QCOMPARE(timedChart.value(QStringLiteral("elapsed")), QVariant(0));
    QCOMPARE(timedChart.value(QStringLiteral("startTimestamp")).toLongLong(),
             startTime.toMSecsSinceEpoch());
}

void TrackChartTest::analyzesTrackSections()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.chart(-1).isEmpty());
    QVERIFY(importGpx(tracks, directory, QStringLiteral("mixed"), R"(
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
}

static void verifyTimedSlopeInterpolation(Tracks &tracks, const QTemporaryDir &directory)
{
    QVERIFY(importGpx(tracks, directory, QStringLiteral("elevation-gap"), R"(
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
}

void TrackChartTest::analyzesTrackElevationGaps()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    verifyTimedSlopeInterpolation(tracks, directory);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(importGpx(tracks, directory, QStringLiteral("leading-elevation-gap"), R"(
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

    QVERIFY(importGpx(tracks, directory, QStringLiteral("trailing-elevation-gap"), R"(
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
}

void TrackChartTest::analyzesTrackJoinedClockCorrection()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importGpx(tracks, directory, QStringLiteral("trailing-segment-correction"), R"(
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
    if (QTest::currentTestFailed())
        return;
    QVERIFY(tracks.setJoinSegments(trailingCorrectionRow, true));
    checkTrailingCorrection(true);
}

static void checkTrailingMissingTime(Tracks &tracks, const QTemporaryDir &directory)
{
    QVERIFY(importGpx(tracks, directory, QStringLiteral("trailing-missing"), R"(
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>1</ele><time>2026-12-01T01:00:00Z</time></trkpt>
            <trkpt lat="0" lon="0.001"><ele>2</ele><time>2026-12-01T01:01:00Z</time></trkpt>
            <trkpt lat="0" lon="0.002"><ele>3</ele></trkpt>
        </trkseg></trk>)"));
    const auto trailing = tracks.chart(tracks.rowForFile(QStringLiteral("trailing-missing.gpx")));
    const auto trailingPointsSections = trailing.value(QStringLiteral("elevation")).toList();
    QVERIFY(!trailingPointsSections.isEmpty());
    const auto trailingPoints = trailingPointsSections.first().toList();
    QCOMPARE(trailingPoints.size(), 3);
    QCOMPARE(trailingPoints.last().toMap().value(QStringLiteral("timestamp")).toLongLong(),
             trailingPoints.at(1).toMap().value(QStringLiteral("timestamp")).toLongLong());
    QCOMPARE(trailing.value(QStringLiteral("endTimestamp")).toLongLong(),
             trailingPoints.last().toMap().value(QStringLiteral("timestamp")).toLongLong());
    const auto trailingSlopeSections = trailing.value(QStringLiteral("slope")).toList();
    QVERIFY(!trailingSlopeSections.isEmpty());
    const auto trailingSlope = trailingSlopeSections.first().toList();
    QVERIFY(!trailingSlope.isEmpty());
    const auto trailingOrigin = trailing.value(QStringLiteral("startTimestamp")).toLongLong();
    for (qsizetype i = 0; i < trailingSlope.size(); ++i) {
        const double offset = 60000.0 * i / trailingSlope.size();
        QCOMPARE(trailingSlope.at(i).toMap().value(QStringLiteral("timestamp")).toLongLong(),
                 trailingOrigin + qint64(offset));
        QCOMPARE(trailingSlope.at(i).toMap().value(QStringLiteral("elapsed")).toDouble(), offset / 1000.0);
    }
}

static void checkResumedTime(Tracks &tracks, const QTemporaryDir &directory)
{
    QVERIFY(importGpx(tracks, directory, QStringLiteral("resumed-time"), R"(
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>1</ele><time>2026-12-01T01:00:00Z</time></trkpt>
            <trkpt lat="0" lon="0.001"><ele>2</ele><time>2026-12-01T01:01:00Z</time></trkpt>
            <trkpt lat="0" lon="0.002"><ele>3</ele></trkpt>
            <trkpt lat="0" lon="0.003"><ele>4</ele><time>2026-12-01T01:10:00Z</time></trkpt>
            <trkpt lat="0" lon="0.004"><ele>5</ele><time>2026-12-01T01:12:00Z</time></trkpt>
        </trkseg></trk>)"));
    const auto resumed = tracks.chart(tracks.rowForFile(QStringLiteral("resumed-time.gpx")));
    const auto resumedPointsSections = resumed.value(QStringLiteral("elevation")).toList();
    QVERIFY(!resumedPointsSections.isEmpty());
    const auto resumedPoints = resumedPointsSections.first().toList();
    const auto resumedOrigin = resumed.value(QStringLiteral("startTimestamp")).toLongLong();
    QCOMPARE(resumedPoints.size(), 5);
    QCOMPARE(resumedPoints.at(1).toMap().value(QStringLiteral("timestamp")).toLongLong(), resumedOrigin + 60000);
    QVERIFY(!resumedPoints.at(2).toMap().contains(QStringLiteral("timestamp")));
    QCOMPARE(resumedPoints.at(3).toMap().value(QStringLiteral("timestamp")).toLongLong(), resumedOrigin + 60000);
    QCOMPARE(resumedPoints.at(4).toMap().value(QStringLiteral("timestamp")).toLongLong(), resumedOrigin + 180000);
    QCOMPARE(resumed.value(QStringLiteral("endTimestamp")).toLongLong(), resumedOrigin + 180000);
    const auto resumedSpeeds = resumed.value(QStringLiteral("speed")).toList();
    QCOMPARE(resumedSpeeds.size(), 2);
    QVERIFY(!resumedSpeeds.last().toList().isEmpty());
    QCOMPARE(resumedSpeeds.last().toList().last().toMap().value(QStringLiteral("timestamp")).toLongLong(),
             resumedOrigin + 180000);
}

static void checkSegmentClocks(Tracks &tracks, const QTemporaryDir &directory)
{
    QVERIFY(importGpx(tracks, directory, QStringLiteral("clock"), R"(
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
    QCOMPARE(firstClock.size(), 3);
    QVERIFY(!firstClock.at(1).toMap().contains(QStringLiteral("timestamp")));
    const auto clockSlope = clock.value(QStringLiteral("slope")).toList();
    QCOMPARE(clockSlope.size(), 1);
    QCOMPARE(firstClock.at(2).toMap().value(QStringLiteral("timestamp")).toLongLong()
                 - firstClock.at(0).toMap().value(QStringLiteral("timestamp")).toLongLong(), 0);
    const auto secondClock = clockSections.last().toList();
    QCOMPARE(secondClock.size(), 2);
    QCOMPARE(secondClock.first().toMap().value(QStringLiteral("timestamp")).toLongLong()
                 - firstClock.last().toMap().value(QStringLiteral("timestamp")).toLongLong(), 3540000);
    QCOMPARE(clock.value(QStringLiteral("endTimestamp")).toLongLong()
                 - clock.value(QStringLiteral("startTimestamp")).toLongLong(), 3600000);
    const auto clockChoices = tracks.overview(clockRow).value(QStringLiteral("segmentChoices")).toList();
    QCOMPARE(clockChoices.size(), 2);
    const auto clockSegment = tracks.segmentChart(clockRow, clockChoices.last().toMap());
    QCOMPARE(clockSegment.value(QStringLiteral("endTimestamp")).toLongLong()
                 - clockSegment.value(QStringLiteral("startTimestamp")).toLongLong(), 60000);
}

void TrackChartTest::analyzesTrackMissingClocks_data()
{
    QTest::addColumn<QString>("track");
    for (const auto &name : {"trailing-missing", "resumed-time", "clock"})
        QTest::newRow(name) << QString::fromLatin1(name);
}

void TrackChartTest::analyzesTrackMissingClocks()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QFETCH(QString, track);
    if (track == QStringLiteral("trailing-missing"))
        checkTrailingMissingTime(tracks, directory);
    else if (track == QStringLiteral("resumed-time"))
        checkResumedTime(tracks, directory);
    else {
        QCOMPARE(track, QStringLiteral("clock"));
        checkSegmentClocks(tracks, directory);
    }
}

void TrackChartTest::analyzesTrackBoundaryClocks()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importGpx(tracks, directory, QStringLiteral("boundary-missing"), R"(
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
    if (QTest::currentTestFailed())
        return;
    QVERIFY(tracks.setJoinSegments(boundaryRow, true));
    checkBoundary(true);
}

static void checkEndpointElevationGaps(Tracks &tracks, const QTemporaryDir &directory)
{
    QVERIFY(importGpx(tracks, directory, QStringLiteral("general-endpoint-gap"), R"(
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
}

static void checkInsufficientSlopeSamples(Tracks &tracks, const QTemporaryDir &directory)
{
    QVERIFY(importGpx(tracks, directory, QStringLiteral("general-insufficient-elevation"), R"(
        <trk><trkseg>
            <trkpt lat="0" lon="0"><time>2026-12-01T01:00:00Z</time></trkpt>
            <trkpt lat="0" lon="0.001"><ele>2</ele><time>2026-12-01T01:01:00Z</time></trkpt>
        </trkseg><trkseg>
            <trkpt lat="1" lon="1"><time>2026-12-01T01:02:00Z</time></trkpt>
            <trkpt lat="1" lon="1.001"><time>2026-12-01T01:03:00Z</time></trkpt>
        </trkseg></trk>)"));
    const auto insufficient = tracks.chart(tracks.rowForFile(QStringLiteral("general-insufficient-elevation.gpx")));
    QVERIFY(insufficient.value(QStringLiteral("slope")).toList().isEmpty());
}

void TrackChartTest::analyzesTrackGeneralSlopes()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importGpx(tracks, directory, QStringLiteral("timed-segments"), R"(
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
    checkEndpointElevationGaps(tracks, directory);
    if (QTest::currentTestFailed())
        return;
    checkInsufficientSlopeSamples(tracks, directory);
    if (QTest::currentTestFailed())
        return;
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
}

void TrackChartTest::analyzesTrackClockCorrection()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importGpx(tracks, directory, QStringLiteral("clock-correction"), R"(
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
}

void TrackChartTest::analyzesTrackSparseCharts()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importGpx(tracks, directory, QStringLiteral("untimed"), R"(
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

    QVERIFY(importGpx(tracks, directory, QStringLiteral("single-time"), R"(
        <trk><trkseg>
            <trkpt lat="0" lon="0"><ele>1</ele></trkpt>
            <trkpt lat="0" lon="0.001"><ele>2</ele><time>2026-12-01T01:00:00Z</time></trkpt>
        </trkseg></trk>)"));
    const auto singleTime = tracks.chart(tracks.rowForFile(QStringLiteral("single-time.gpx")));
    QCOMPARE(singleTime.value(QStringLiteral("startTimestamp")).toLongLong(),
             singleTime.value(QStringLiteral("endTimestamp")).toLongLong());
    QVERIFY(singleTime.value(QStringLiteral("startTimestamp")).toLongLong() > 0);

    QVERIFY(importGpx(tracks, directory, QStringLiteral("waypoint"), R"(<wpt lat="1" lon="2"><ele>6</ele></wpt>)"));
    const int waypointRow = tracks.rowForFile(QStringLiteral("waypoint.gpx"));
    QVERIFY(!tracks.overview(waypointRow).value(QStringLiteral("hasCharts")).toBool());
    QVERIFY(tracks.chart(waypointRow).value(QStringLiteral("elevation")).toList().isEmpty());
}

void TrackChartTest::preservesTimedSlopeEndpointAcrossMalformedTail_data()
{
    QTest::addColumn<QByteArray>("tail");
    QTest::newRow("trailing-empty-track-segment") << QByteArray("<trkseg/>");
    QTest::newRow("invalid-final-latitude")
        << QByteArray(R"(<trkseg><trkpt lat="91" lon="0.003"><ele>40</ele><time>2026-12-01T01:03:00Z</time></trkpt></trkseg>)");
}

void TrackChartTest::preservesTimedSlopeEndpointAcrossMalformedTail()
{
    QFETCH(QByteArray, tail);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importGpx(tracks, directory, QStringLiteral("control"), "<trk>" + validTrack + "</trk>"));
    QVERIFY(importGpx(tracks, directory, QStringLiteral("candidate"), "<trk>" + validTrack + tail + "</trk>"));

    const auto control = tracks.chart(tracks.rowForFile(QStringLiteral("control.gpx")));
    const auto candidate = tracks.chart(tracks.rowForFile(QStringLiteral("candidate.gpx")));
    QVERIFY(!control.isEmpty());
    QVERIFY(!candidate.isEmpty());
    const auto slopes = candidate.value(QStringLiteral("slope")).toList();
    QCOMPARE(slopes.size(), 1);
    const auto samples = slopes.first().toList();
    QVERIFY(samples.size() > 5);
    QCOMPARE(samples.last().toMap().value(QStringLiteral("distance")).toDouble(), 220.0);
    QCOMPARE(samples.last().toMap().value(QStringLiteral("location")).toPointF(), QPointF(0.002, 0));
    const auto origin = QDateTime::fromString(QStringLiteral("2026-12-01T01:00:00Z"), Qt::ISODate)
                            .toMSecsSinceEpoch();
    QCOMPARE(candidate.value(QStringLiteral("startTimestamp")).toLongLong(), origin);
    QCOMPARE(candidate.value(QStringLiteral("endTimestamp")).toLongLong(), origin + 120000);
    QCOMPARE(candidate.value(QStringLiteral("distance")).toDouble(), control.value(QStringLiteral("distance")).toDouble());
    QCOMPARE(candidate.value(QStringLiteral("slope")), control.value(QStringLiteral("slope")));
    QCOMPARE(candidate.value(QStringLiteral("elevation")), control.value(QStringLiteral("elevation")));
}
