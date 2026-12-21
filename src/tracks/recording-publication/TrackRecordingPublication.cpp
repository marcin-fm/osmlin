#include <OsmAndCore/QtExtensions.h>

#include "TrackRecordingPublication.h"
#include "tracks/library/GpxTrackLoader.h"

#include <OsmAndCore/GpxDocument.h>
#include <QBuffer>
#include <QDir>
#include <QSaveFile>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

namespace {
using Gpx = OsmAnd::GpxDocument;

bool writeGpx(const Gpx &document, const QString &directory, const QString &path)
{
    if (!QDir().mkpath(directory))
        return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && document.saveTo(file, path, QStringLiteral("osmlin"))
        && file.commit();
}

bool writeRecordingWithRawLinks(const Gpx &document, const QString &directory, const QString &path,
                                const QList<QPair<QString, QString>> &rawLinks)
{
    QByteArray xml;
    QBuffer buffer(&xml);
    if (!buffer.open(QIODevice::WriteOnly)
        || !document.saveTo(buffer, path, QStringLiteral("osmlin")))
        return false;
    buffer.close();

    for (const auto &[marker, raw] : rawLinks) {
        QString escaped;
        QXmlStreamWriter writer(&escaped);
        writer.writeStartElement(QStringLiteral("x"));
        writer.writeAttribute(QStringLiteral("href"), raw);
        writer.writeEndElement();
        const auto first = escaped.indexOf(u'"');
        const auto last = escaped.lastIndexOf(u'"');
        const auto key = QByteArray(" href=\"") + marker.toUtf8() + '"';
        const auto offset = xml.indexOf(key);
        if (writer.hasError() || first < 0 || last <= first || offset < 0
            || xml.indexOf(key, offset + key.size()) >= 0)
            return false;
        auto attribute = escaped.mid(first + 1, last - first - 1);
        // XML parsers normalize literal attribute whitespace; character
        // references retain the original waypoint name.
        attribute.replace(u'\t', QStringLiteral("&#9;"));
        attribute.replace(u'\n', QStringLiteral("&#10;"));
        attribute.replace(u'\r', QStringLiteral("&#13;"));
        xml.replace(offset, key.size(), QByteArray(" href=\"") + attribute.toUtf8() + '"');
    }

    QXmlStreamReader reader(xml);
    while (!reader.atEnd())
        reader.readNext();
    if (reader.hasError() || !QDir().mkpath(directory))
        return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(xml) == xml.size() && file.commit();
}
}

TrackRecordingPublication::Result TrackRecordingPublication::publish(
    const OsmAnd::GpxDocument &document, const QString &fileName, const QString &directory,
    bool joinSegments, const QList<QPair<QString, QString>> &rawLinks)
{
    Result result;
    const auto path = QDir(directory).filePath(fileName);
    if (!QDir().mkpath(directory)) {
        result.error = QStringLiteral("directory");
        return result;
    }
    const bool saved = rawLinks.isEmpty()
        ? writeGpx(document, directory, path)
        : writeRecordingWithRawLinks(document, directory, path, rawLinks);
    if (!saved) {
        result.error = QStringLiteral("write");
        return result;
    }
    result.track = GpxTrackLoader::load(path, nullptr, nullptr, nullptr, joinSegments);
    if (result.track.overview.value(QStringLiteral("hasGpsTrack")).toBool() == false
        && !result.track.canJoinSegments && result.track.segments.isEmpty()
        && result.track.waypoints.isEmpty())
        result.error = QStringLiteral("reload");
    return result;
}
