#include "TrackSegments.h"

#include <QBuffer>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

bool TrackSegments::remove(const QByteArray &source, QByteArray &destination, int selection, int expectedCount)
{
    if (selection < 0 || selection >= expectedCount)
        return false;
    QXmlStreamReader reader(source);
    QBuffer buffer(&destination);
    destination.clear();
    if (!buffer.open(QIODevice::WriteOnly))
        return false;
    QXmlStreamWriter writer(&buffer);
    QString ns;
    int depth = 0;
    int count = 0;
    bool insideTrack = false;
    bool rootFound = false;
    while (!reader.atEnd()) {
        const auto token = reader.readNext();
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::Invalid)
            return false;
        if (token == QXmlStreamReader::StartElement) {
            ++depth;
            if (depth == 1) {
                if (reader.name() != u"gpx")
                    return false;
                ns = reader.namespaceUri().toString();
                rootFound = true;
            } else if (depth == 2) {
                insideTrack = reader.namespaceUri() == ns && reader.name() == u"trk";
            } else if (depth == 3 && insideTrack && reader.namespaceUri() == ns) {
                if (reader.name() == u"trkpt" || reader.name() == u"rpt")
                    return false;
                if (reader.name() == u"trkseg" && count++ == selection) {
                    reader.skipCurrentElement();
                    --depth;
                    continue;
                }
            }
        } else if (token == QXmlStreamReader::EndElement) {
            --depth;
        }
        writer.writeCurrentToken(reader);
    }
    return rootFound && !reader.hasError() && !writer.hasError() && count == expectedCount;
}
