#include "TrackActivity.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

namespace {
const auto activityNamespace = QStringLiteral("https://osmand.net/docs/technical/osmand-file-formats/osmand-gpx");

bool isActivity(const QXmlStreamReader &reader, const QString &gpxNamespace)
{
    const auto uri = reader.namespaceUri();
    return reader.name() == u"activity" && (uri == activityNamespace || uri == u"https://osmand.net"
        || uri == u"http://osmand.net" || (reader.prefix().isEmpty() && (uri.isEmpty() || uri == gpxNamespace)));
}

QString qualifiedName(const QString &prefix, const QString &name)
{
    return prefix.isEmpty() ? name : prefix + u':' + name;
}

void writeActivity(QXmlStreamWriter &writer, const QString &id)
{
    writer.writeStartElement(QStringLiteral("osmand:activity"));
    writer.writeNamespace(activityNamespace, QStringLiteral("osmand"));
    writer.writeCharacters(id);
    writer.writeEndElement();
}

void copyStart(QXmlStreamWriter &writer, const QXmlStreamReader &reader)
{
    writer.writeStartElement(reader.qualifiedName().toString());
    for (const auto &declaration : reader.namespaceDeclarations()) {
        const auto uri = declaration.namespaceUri().toString();
        const auto prefix = declaration.prefix().toString();
        if (prefix.isEmpty())
            writer.writeDefaultNamespace(uri);
        else
            writer.writeNamespace(uri, prefix);
    }
    for (const auto &attribute : reader.attributes())
        writer.writeAttribute(attribute.qualifiedName().toString(), attribute.value().toString());
}
}

QVariantList TrackActivity::options()
{
    static const auto catalog = [] {
        QVariantList result;
        QFile input(QStringLiteral(":/tracks/activities.json"));
        if (!input.open(QIODevice::ReadOnly))
            return result;
        const auto groups = QJsonDocument::fromJson(input.readAll()).object().value("groups").toArray();
        for (const auto &group : groups) {
            const auto groupData = group.toObject();
            const auto activities = groupData.value("activities").toArray();
            for (const auto &entry : activities) {
                const auto data = entry.toObject();
                result.append(QVariantMap{{QStringLiteral("id"), data.value("id").toString()},
                    {QStringLiteral("label"), data.value("label").toString()},
                    {QStringLiteral("group"), groupData.value("label").toString()}});
            }
        }
        return result;
    }();
    return catalog;
}

QString TrackActivity::label(const QString &id)
{
    if (id.isEmpty())
        return {};
    for (const auto &entry : options()) {
        const auto activity = entry.toMap();
        if (activity.value(QStringLiteral("id")) == id)
            return activity.value(QStringLiteral("label")).toString();
    }
    return {};
}

QString TrackActivity::read(const QString &path)
{
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly))
        return {};
    QXmlStreamReader reader(&input);
    if (!reader.readNextStartElement() || reader.name() != u"gpx")
        return {};
    const auto uri = reader.namespaceUri().toString();
    while (reader.readNextStartElement()) {
        if (reader.name() == u"metadata" && reader.namespaceUri() == uri)
            break;
        reader.skipCurrentElement();
    }
    if (!reader.isStartElement())
        return {};
    while (reader.readNextStartElement()) {
        if (reader.name() == u"extensions" && reader.namespaceUri() == uri) {
            while (reader.readNextStartElement()) {
                if (isActivity(reader, uri))
                    return reader.readElementText().trimmed();
                reader.skipCurrentElement();
            }
            return {};
        }
        reader.skipCurrentElement();
    }
    return {};
}

bool TrackActivity::write(const QString &path, const QString &id)
{
    QFile input(path);
    QSaveFile output(path);
    if (!input.open(QIODevice::ReadOnly))
        return false;

    // Locate metadata before writing: Android accepts it even after other root
    // children, so inserting eagerly would create a duplicate in such files.
    QXmlStreamReader scan(&input);
    if (!scan.readNextStartElement() || scan.name() != u"gpx")
        return false;
    const auto scanNamespace = scan.namespaceUri().toString();
    bool hasMetadata = false;
    while (scan.readNextStartElement()) {
        if (scan.name() == u"metadata" && scan.namespaceUri() == scanNamespace) {
            if (hasMetadata)
                return false;
            hasMetadata = true;
        }
        scan.skipCurrentElement();
    }
    if (scan.hasError() || !input.seek(0) || !output.open(QIODevice::WriteOnly))
        return false;

    QXmlStreamReader reader(&input);
    QXmlStreamWriter writer(&output);
    int depth = 0;
    QString gpxNamespace;
    QString rootPrefix;
    QString metadataPrefix;
    bool inMetadata = false;
    bool inExtensions = false;
    bool wroteMetadata = false;
    bool wroteExtensions = false;
    const auto addExtensions = [&](const QString &prefix) {
        writer.writeStartElement(qualifiedName(prefix, QStringLiteral("extensions")));
        writeActivity(writer, id);
        writer.writeEndElement();
    };
    const auto addMetadata = [&] {
        writer.writeStartElement(qualifiedName(rootPrefix, QStringLiteral("metadata")));
        addExtensions(rootPrefix);
        writer.writeEndElement();
        wroteMetadata = true;
    };
    while (!reader.atEnd()) {
        const auto token = reader.readNext();
        if (token == QXmlStreamReader::DTD)
            return false;
        if (token == QXmlStreamReader::StartElement) {
            if (depth == 0) {
                if (reader.name() != u"gpx")
                    return false;
                gpxNamespace = reader.namespaceUri().toString();
                rootPrefix = reader.prefix().toString();
            } else if (depth == 1) {
                inMetadata = reader.name() == u"metadata" && reader.namespaceUri() == gpxNamespace;
                if (inMetadata) {
                    if (wroteMetadata)
                        return false;
                    wroteMetadata = true;
                    metadataPrefix = reader.prefix().toString();
                } else if (!hasMetadata && !wroteMetadata && !id.isEmpty()) {
                    addMetadata();
                }
            } else if (depth == 2 && inMetadata) {
                inExtensions = reader.name() == u"extensions" && reader.namespaceUri() == gpxNamespace;
                if (inExtensions) {
                    if (wroteExtensions)
                        return false;
                    wroteExtensions = true;
                }
            } else if (depth == 3 && inExtensions && isActivity(reader, gpxNamespace)) {
                reader.skipCurrentElement();
                continue;
            }
            copyStart(writer, reader);
            ++depth;
            continue;
        }
        if (token == QXmlStreamReader::EndElement) {
            if (depth == 3 && inExtensions) {
                if (!id.isEmpty())
                    writeActivity(writer, id);
                inExtensions = false;
            } else if (depth == 2 && inMetadata) {
                if (!id.isEmpty() && !wroteExtensions)
                    addExtensions(metadataPrefix);
                inMetadata = false;
            } else if (depth == 1 && !wroteMetadata && !id.isEmpty()) {
                addMetadata();
            }
            --depth;
        }
        if (token != QXmlStreamReader::Invalid)
            writer.writeCurrentToken(reader);
    }
    return !reader.hasError() && !writer.hasError() && output.commit();
}
