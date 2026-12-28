#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>

#include "TrackFilterCriteriaTest.h"
#include "TrackFilterTestFixture.h"
#include "tracks/filter/TrackFilter.h"

#include <QtTest>

using namespace TrackFilterTestSupport;

void TrackFilterCriteriaTest::roundsHdopLimitsAndSamples()
{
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
}

void TrackFilterCriteriaTest::clampsHighElevationMinimum()
{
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
}

void TrackFilterCriteriaTest::smoothsWithoutMeasurementCriteria()
{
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
}

void TrackFilterCriteriaTest::comparesSingletonAndPairedSamples()
{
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
}

void TrackFilterCriteriaTest::derivesSpeedAcrossSegmentGaps()
{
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
}

void TrackFilterCriteriaTest::derivesSpeedWithMissingTimes()
{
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
}

void TrackFilterCriteriaTest::derivesSpeedAtMillisecondPrecision()
{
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
}

void TrackFilterCriteriaTest::roundsSingletonSpeed()
{
    TrackFilter::Options slow;
    slow.speed = TrackFilter::Range{0, 1};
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
}

void TrackFilterCriteriaTest::roundsAltitudeWithoutShiftingAttributes()
{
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
}

void TrackFilterCriteriaTest::checksElevationAvailabilityThreshold()
{
    TrackFilter::Options missingOptions;
    missingOptions.speed = TrackFilter::Range{1, 2};
    missingOptions.altitude = TrackFilter::Range{10, 20};
    missingOptions.maximumHdop = 1;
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
}

void TrackFilterCriteriaTest::filtersPartiallyMeasuredTracks()
{
    TrackFilter::Options missingOptions;
    missingOptions.speed = TrackFilter::Range{1, 2};
    missingOptions.altitude = TrackFilter::Range{10, 20};
    missingOptions.maximumHdop = 1;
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
}

void TrackFilterCriteriaTest::ignoresEachUnavailableCriterion()
{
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
