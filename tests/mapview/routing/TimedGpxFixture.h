#pragma once

#include <QByteArray>

namespace TimedGpxFixture {

inline QByteArray withoutMiddlePointHdop()
{
    return QByteArrayLiteral(R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1">
  <trk><trkseg>
    <trkpt lat="56.9000" lon="24.1500"><time>2020-01-01T00:00:00Z</time></trkpt>
    <trkpt lat="56.9010" lon="24.1500"><time>2020-01-01T00:00:01Z</time>)")
        + QByteArrayLiteral(R"(</trkpt>
    <trkpt lat="56.9020" lon="24.1500"><time>2020-01-01T00:00:02Z</time></trkpt>
  </trkseg></trk>
</gpx>
)");
}

inline QByteArray withMiddlePointHdop()
{
    auto xml = withoutMiddlePointHdop();
    const auto middlePoint = xml.indexOf(QByteArrayLiteral("<trkpt lat=\"56.9010\""));
    const auto insertion = xml.indexOf(QByteArrayLiteral("</time>"), middlePoint)
        + qsizetype(sizeof("</time>") - 1);
    xml.insert(insertion, QByteArrayLiteral("<hdop>7</hdop>"));
    return xml;
}

} // namespace TimedGpxFixture
