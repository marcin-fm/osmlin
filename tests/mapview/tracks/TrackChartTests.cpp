#include "MapViewTest.h"
#include "tracks/Tracks.h"

#include <QDateTime>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

namespace {

const QByteArray validTrack = R"(
    <trkseg>
        <trkpt lat="0" lon="0"><ele>10</ele><time>2026-12-01T01:00:00Z</time></trkpt>
        <trkpt lat="0" lon="0.001"><ele>20</ele><time>2026-12-01T01:01:00Z</time></trkpt>
        <trkpt lat="0" lon="0.002"><time>2026-12-01T01:02:00Z</time></trkpt>
    </trkseg>)";

bool importTrack(Tracks &tracks, const QString &directory, const QString &name, const QByteArray &track)
{
    QFile file(directory + QLatin1Char('/') + name + QStringLiteral(".gpx"));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    const auto gpx = QByteArray(R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">)")
        + "<trk>" + track + "</trk></gpx>";
    if (file.write(gpx) != gpx.size())
        return false;
    file.close();
    return tracks.importGpx(QUrl::fromLocalFile(file.fileName()));
}

} // namespace

void MapViewTest::preservesTimedSlopeEndpointAcrossMalformedTail_data()
{
    QTest::addColumn<QByteArray>("tail");
    QTest::newRow("trailing-empty-track-segment") << QByteArray("<trkseg/>");
    QTest::newRow("invalid-final-latitude")
        << QByteArray(R"(<trkseg><trkpt lat="91" lon="0.003"><ele>40</ele><time>2026-12-01T01:03:00Z</time></trkpt></trkseg>)");
}

void MapViewTest::preservesTimedSlopeEndpointAcrossMalformedTail()
{
    QFETCH(QByteArray, tail);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importTrack(tracks, directory.path(), QStringLiteral("control"), validTrack));
    QVERIFY(importTrack(tracks, directory.path(), QStringLiteral("candidate"), validTrack + tail));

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
