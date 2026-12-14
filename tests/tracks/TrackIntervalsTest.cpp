#include "tracks/analysis/TrackIntervals.h"
#include "tracks/analysis/TrackChart.h"

#include <QDateTime>
#include <QTest>

using TrackIntervals::Sample;

class TrackIntervalsTest : public QObject {
    Q_OBJECT
private slots:
    void exactBoundaryHasNoEmptyTail();
    void distanceBoundaryCarriesElapsedTimeAcrossEdges();
    void rowLimitReportsOnlyActualTruncation();
    void timeBoundaryCarriesDistanceAcrossEdges();
    void changingSlopeUsesTimedAxisAndPreservesZeroValues();
};

void TrackIntervalsTest::exactBoundaryHasNoEmptyTail()
{
    const QList<Sample> section{{{8, 50}, 0, 0, 0, 0}, {{8.00006103515625, 50}, 10, 20, 0, 0, 20}};
    const auto result = TrackIntervals::intervals({section}, 10, true);
    const auto rows = result.value(QStringLiteral("rows")).toList();
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows.first().toMap().value(QStringLiteral("distance")).toDouble(), 10.0);
    QCOMPARE(rows.first().toMap().value(QStringLiteral("time")).toDouble(), 20.0);
    QVERIFY(!result.value(QStringLiteral("truncated")).toBool());
}

void TrackIntervalsTest::distanceBoundaryCarriesElapsedTimeAcrossEdges()
{
    const QList<Sample> section{{{8, 50}, 0, 0, 0, 0},
                                {{8.00006103515625, 50}, 4, 8, 0, 0, 8},
                                {{8.00018310546875, 50}, 12, 12, 0, 0, 4}};
    const auto rows = TrackIntervals::intervals({section}, 6, true).value(QStringLiteral("rows")).toList();
    QCOMPARE(rows.size(), 2);
    QCOMPARE(rows.first().toMap().value(QStringLiteral("end")).toPointF(), QPointF(8.000091552734375, 50));
    QCOMPARE(rows.first().toMap().value(QStringLiteral("time")).toDouble(), 9.0);
    QCOMPARE(rows.last().toMap().value(QStringLiteral("time")).toDouble(), 3.0);
}

void TrackIntervalsTest::rowLimitReportsOnlyActualTruncation()
{
    const QList<Sample> section{{{8, 50}, 0, 0, 0, 0}, {{8.07, 50}, 5000, 0, 0, 0}};
    const auto exact = TrackIntervals::intervals({section}, 1, true);
    QCOMPARE(exact.value(QStringLiteral("rows")).toList().size(), 5000);
    QVERIFY(!exact.value(QStringLiteral("truncated")).toBool());
    const auto excess = TrackIntervals::intervals({section, section}, 1, true);
    QCOMPARE(excess.value(QStringLiteral("rows")).toList().size(), 5000);
    QVERIFY(excess.value(QStringLiteral("truncated")).toBool());
}

void TrackIntervalsTest::timeBoundaryCarriesDistanceAcrossEdges()
{
    const QList<Sample> section{{{8, 50}, 0, 0, 0, 0},
                                {{8.00006103515625, 50}, 4, 4, 0, 0, 4},
                                {{8.00018310546875, 50}, 20, 12, 0, 0, 8}};
    const auto result = TrackIntervals::intervals({section}, 6, false);
    const auto rows = result.value(QStringLiteral("rows")).toList();
    QCOMPARE(rows.size(), 2);
    QCOMPARE(rows.first().toMap().value(QStringLiteral("end")).toPointF(), QPointF(8.000091552734375, 50));
    QCOMPARE(rows.first().toMap().value(QStringLiteral("distance")).toDouble(), 8.0);
    QCOMPARE(rows.first().toMap().value(QStringLiteral("time")).toDouble(), 6.0);
    QCOMPARE(rows.last().toMap().value(QStringLiteral("distance")).toDouble(), 12.0);
    QCOMPARE(rows.last().toMap().value(QStringLiteral("time")).toDouble(), 6.0);
    QVERIFY(!result.value(QStringLiteral("truncated")).toBool());
}

void TrackIntervalsTest::changingSlopeUsesTimedAxisAndPreservesZeroValues()
{
    const auto origin = QDateTime::fromMSecsSinceEpoch(1706933106000LL).toUTC();
    QList<Sample> section;
    const double elevations[]{0, 1, 4, 9, 20};
    for (qsizetype i = 0; i < 5; ++i) {
        const qint64 millis = i * 25000;
        section.append({QPointF(8 + i * 0.00001, 50), i * 5.0, i * 25.0,
                        elevations[i], 0, 25, origin.toMSecsSinceEpoch() + millis, millis});
    }
    const QList<QList<Sample>> sections{section};
    TrackChart chart(sections);
    chart.distance = 20;
    chart.elapsed = 100;
    chart.chartMillis = 100000;
    chart.firstTime = origin;
    chart.lastTime = origin.addSecs(100);
    const auto result = chart.build();

    const auto elevationSections = result.value(QStringLiteral("elevation")).toList();
    const auto slopeSections = result.value(QStringLiteral("slope")).toList();
    QCOMPARE(elevationSections.size(), 1);
    QCOMPARE(slopeSections.size(), 1);
    const auto elevationsOut = elevationSections.first().toList();
    const auto slopesOut = slopeSections.first().toList();
    QCOMPARE(elevationsOut.size(), 5);
    QCOMPARE(slopesOut.size(), 5);
    // Independent 5 m finite differences: 0, 2/5, 5/5, 6/5, 14/5.
    const double expectedSlopes[]{0, 40, 100, 120, 280};
    const qint64 expectedSlopeMillis[]{0, 20000, 40000, 60000, 80000};
    for (qsizetype i = 0; i < 5; ++i) {
        const auto elevation = elevationsOut.at(i).toMap();
        const auto slope = slopesOut.at(i).toMap();
        for (const auto &key : {QStringLiteral("distance"), QStringLiteral("elapsed"),
                                QStringLiteral("timestamp"), QStringLiteral("value")}) {
            QVERIFY(elevation.contains(key));
            QVERIFY(slope.contains(key));
        }
        QCOMPARE(elevation.value(QStringLiteral("value")).toDouble(), elevations[i]);
        QCOMPARE(elevation.value(QStringLiteral("distance")).toDouble(), i * 5.0);
        QCOMPARE(elevation.value(QStringLiteral("elapsed")).toDouble(), i * 25.0);
        QCOMPARE(elevation.value(QStringLiteral("timestamp")).toLongLong(),
                 origin.toMSecsSinceEpoch() + i * 25000);
        QCOMPARE(slope.value(QStringLiteral("distance")).toDouble(), i * 5.0);
        QCOMPARE(slope.value(QStringLiteral("elapsed")).toDouble(), i * 20.0);
        QCOMPARE(slope.value(QStringLiteral("timestamp")).toLongLong(),
                 origin.toMSecsSinceEpoch() + expectedSlopeMillis[i]);
        QCOMPARE(slope.value(QStringLiteral("value")).toDouble(), expectedSlopes[i]);
    }
    QVERIFY(result.contains(QStringLiteral("speed")));
    QCOMPARE(result.value(QStringLiteral("speed")).toList().size(), 0);
    QCOMPARE(result.value(QStringLiteral("startTimestamp")).toLongLong(), origin.toMSecsSinceEpoch());
    QCOMPARE(result.value(QStringLiteral("endTimestamp")).toLongLong(), origin.addSecs(100).toMSecsSinceEpoch());
    QCOMPARE(result.value(QStringLiteral("elapsed")).toDouble(), 100.0);
    QCOMPARE(result.value(QStringLiteral("distance")).toDouble(), 20.0);
    QCOMPARE(result.value(QStringLiteral("slopeTimeSpan")).toDouble(), 100.0);
}

QTEST_APPLESS_MAIN(TrackIntervalsTest)
#include "TrackIntervalsTest.moc"
