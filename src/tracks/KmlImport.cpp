#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>

#include "KmlImport.h"
#include "backup/OsfArchive.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QXmlStreamReader>

#include <cmath>

namespace {
using Document = OsmAnd::GpxDocument;
using Point = std::shared_ptr<Document::WptPt>;
using Segment = std::shared_ptr<Document::TrkSegment>;
constexpr qint64 maxKmlBytes = 32 * 1024 * 1024;
const QRegularExpression whitespace(QStringLiteral("\\s+"));
const auto gxNamespace = QStringLiteral("http://www.google.com/kml/ext/2.2");

Point readPoint(const QStringList &fields)
{
    if (fields.size() < 2)
        return {};
    bool lonOk, latOk;
    const auto lon = fields.at(0).toDouble(&lonOk);
    const auto lat = fields.at(1).toDouble(&latOk);
    if (!lonOk || !latOk || !std::isfinite(lon) || !std::isfinite(lat)
        || std::abs(lon) > 180 || std::abs(lat) > 90)
        return {};
    auto point = std::make_shared<Document::WptPt>();
    point->position = {lat, lon};
    bool elevationOk;
    const auto elevation = fields.value(2).toDouble(&elevationOk);
    if (elevationOk && std::isfinite(elevation))
        point->elevation = elevation;
    return point;
}

Segment readGeometry(QXmlStreamReader &xml)
{
    auto segment = std::make_shared<Document::TrkSegment>();
    const bool timed = xml.namespaceUri() == gxNamespace && xml.name() == u"Track";
    QList<QDateTime> times;
    QList<Point> points;
    while (xml.readNextStartElement()) {
        if (timed && xml.name() == u"when") {
            times.append(QDateTime::fromString(xml.readElementText().trimmed(), Qt::ISODateWithMs));
        } else if (timed && xml.name() == u"coord" && xml.namespaceUri() == gxNamespace) {
            // Keep the index even for invalid coordinates so timestamps stay paired.
            points.append(readPoint(xml.readElementText().trimmed().split(whitespace, Qt::SkipEmptyParts)));
        } else if (!timed && xml.name() == u"coordinates") {
            const auto tuples = xml.readElementText().trimmed().split(whitespace, Qt::SkipEmptyParts);
            for (const auto &tuple : tuples)
                points.append(readPoint(tuple.split(u',')));
        } else {
            xml.skipCurrentElement();
        }
    }
    for (qsizetype i = 0; i < points.size(); ++i) {
        const auto &point = points.at(i);
        if (point) {
            point->timestamp = times.value(i);
            segment->points.append(point);
        }
    }
    return segment;
}

void readGeometryList(QXmlStreamReader &xml, QList<Point> &waypoints, Document::Track &track, int depth)
{
    if (depth > 64) {
        xml.raiseError(QStringLiteral("KML geometry is nested too deeply"));
        return;
    }
    if (xml.name() == u"MultiGeometry" || (xml.name() == u"MultiTrack" && xml.namespaceUri() == gxNamespace)) {
        while (xml.readNextStartElement())
            readGeometryList(xml, waypoints, track, depth + 1);
    } else if (xml.name() == u"Point") {
        while (xml.readNextStartElement()) {
            if (xml.name() == u"coordinates") {
                const auto tuple = xml.readElementText().trimmed().section(whitespace, 0, 0);
                if (auto point = readPoint(tuple.split(u',')))
                    waypoints.append(std::move(point));
            } else {
                xml.skipCurrentElement();
            }
        }
    } else if (xml.name() == u"LineString" || (xml.name() == u"Track" && xml.namespaceUri() == gxNamespace)) {
        auto segment = readGeometry(xml);
        if (!segment->points.isEmpty())
            track.segments.append(std::move(segment));
    } else {
        xml.skipCurrentElement();
    }
}

void readPlacemark(QXmlStreamReader &xml, Document &document, const QStringList &folders)
{
    auto track = std::make_shared<Document::Track>();
    QList<Point> waypoints;
    while (xml.readNextStartElement()) {
        if (xml.name() == u"name")
            track->name = xml.readElementText(QXmlStreamReader::IncludeChildElements);
        else if (xml.name() == u"description")
            track->description = xml.readElementText(QXmlStreamReader::IncludeChildElements);
        else
            readGeometryList(xml, waypoints, *track, 0);
    }
    for (const auto &point : waypoints) {
        point->name = track->name;
        point->description = track->description;
        point->type = folders.join(u'/');
        if (point->type.isEmpty() && document.metadata)
            point->type = document.metadata->name;
        document.points.append(point);
    }
    if (!track->segments.isEmpty())
        document.tracks.append(std::move(track));
}

void readContainer(QXmlStreamReader &xml, Document &document, QStringList folders, int depth, bool folder)
{
    if (depth > 64) {
        xml.raiseError(QStringLiteral("KML folders are nested too deeply"));
        return;
    }
    if (folder)
        folders.append(QString());
    while (xml.readNextStartElement()) {
        if (xml.name() == u"Document" || xml.name() == u"Folder") {
            readContainer(xml, document, folders, depth + 1, xml.name() == u"Folder");
        } else if (xml.name() == u"Placemark") {
            QStringList namedFolders = folders;
            namedFolders.removeAll(QString());
            readPlacemark(xml, document, namedFolders);
        } else if (xml.name() == u"name") {
            auto name = xml.readElementText(QXmlStreamReader::IncludeChildElements).trimmed();
            if (folder) {
                folders.last() = name.replace(u'/', u'-');
            } else if (!name.isEmpty() && !document.metadata) {
                document.metadata = std::make_shared<Document::Metadata>();
                document.metadata->name = name;
            }
        } else {
            xml.skipCurrentElement();
        }
    }
}

QByteArray readKmz(const QString &path)
{
    auto archive = OsfArchive::openZip(path);
    if (!archive)
        return {};
    QByteArray firstKml;
    archive_entry *entry;
    int status;
    qsizetype entries = 0;
    while ((status = archive_read_next_header(archive.get(), &entry)) == ARCHIVE_OK) {
        if (++entries > OsfArchive::maxEntries)
            return {};
        const auto name = OsfArchive::zipEntryPath(entry);
        if (name.isEmpty() || !OsfArchive::regularFile(entry)
            || !name.endsWith(u".kml", Qt::CaseInsensitive))
            continue;
        const bool primary = name.compare(QStringLiteral("doc.kml"), Qt::CaseInsensitive) == 0;
        if (!primary && !firstKml.isEmpty())
            continue;
        QBuffer buffer;
        if (!buffer.open(QIODevice::WriteOnly) || !OsfArchive::extract(archive.get(), buffer, maxKmlBytes))
            return {};
        if (primary)
            return buffer.data();
        firstKml = buffer.data();
    }
    return status == ARCHIVE_EOF ? firstKml : QByteArray();
}
}

std::shared_ptr<OsmAnd::GpxDocument> KmlImport::load(const QString &path)
{
    QByteArray bytes;
    if (path.endsWith(u".kmz", Qt::CaseInsensitive)) {
        bytes = readKmz(path);
    } else {
        QFile source(path);
        if (!source.open(QIODevice::ReadOnly) || source.size() > maxKmlBytes)
            return {};
        bytes = source.read(maxKmlBytes + 1);
    }
    if (bytes.isEmpty() || bytes.size() > maxKmlBytes)
        return {};
    QXmlStreamReader xml(bytes);
    // KML does not require a DTD, and the importer never resolves external data.
    while (!xml.atEnd() && !xml.isStartElement()) {
        if (xml.readNext() == QXmlStreamReader::DTD)
            return {};
    }
    if (!xml.isStartElement() || xml.name() != u"kml")
        return {};
    auto document = std::make_shared<Document>();
    document->version = QStringLiteral("1.1");
    readContainer(xml, *document, {}, 0, false);
    while (!xml.atEnd())
        xml.readNext();
    if (xml.hasError() || (document->points.isEmpty() && document->tracks.isEmpty()))
        return {};
    return document;
}
