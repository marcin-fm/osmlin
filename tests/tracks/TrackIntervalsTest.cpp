#include "tracks/analysis/TrackIntervals.h"

#include <QTest>

using TrackIntervals::Sample;

class TrackIntervalsTest : public QObject {
    Q_OBJECT
private slots:
    void exactBoundaryHasNoEmptyTail();
    void distanceBoundaryCarriesElapsedTimeAcrossEdges();
    void rowLimitReportsOnlyActualTruncation();
    void timeBoundaryCarriesDistanceAcrossEdges();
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

QTEST_APPLESS_MAIN(TrackIntervalsTest)
#include "TrackIntervalsTest.moc"
