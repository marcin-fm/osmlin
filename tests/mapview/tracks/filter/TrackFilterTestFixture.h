#pragma once

#include "tracks/Tracks.h"

#include <QFile>
#include <QTemporaryDir>
#include <QUrl>

namespace TrackFilterTestSupport
{
inline const QByteArray fixture = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1" xmlns:demo="https://example.test/gpx">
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

inline bool importFixture(const QTemporaryDir &directory, Tracks &tracks, const QByteArray &data = fixture)
{
    QFile source(directory.filePath(QStringLiteral("morning.gpx")));
    if (!source.open(QIODevice::WriteOnly) || source.write(data) != data.size())
        return false;
    source.close();
    return tracks.importGpx(QUrl::fromLocalFile(source.fileName()));
}
}
