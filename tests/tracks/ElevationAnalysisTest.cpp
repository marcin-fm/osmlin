#include <OsmAndCore/QtExtensions.h>

#include "tracks/analysis/ElevationAnalysis.h"

#include <OsmAndCore/Utilities.h>
#include <QtTest>

class ElevationAnalysisTest : public QObject
{
    Q_OBJECT

private slots:
    void distanceUsesOsmAndGeographicDistance()
    {
        const QPointF first(24.9384, 60.1699);
        const QPointF second(24.9484, 60.1699);

        QCOMPARE(ElevationAnalysis::distance(first, second),
                 OsmAnd::Utilities::distance(first.x(), first.y(), second.x(), second.y()));
        QVERIFY(ElevationAnalysis::distance(first, second) > 500);
        QVERIFY(ElevationAnalysis::distance(first, second) < 600);
    }
};

QTEST_GUILESS_MAIN(ElevationAnalysisTest)
#include "ElevationAnalysisTest.moc"
