#include "TrackExport.h"

#include <QFile>
#include <QMap>
#include <QSaveFile>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

namespace {
QMap<QString, QString> extensionValues(const QVariantMap &appearance, const QVariantMap &split)
{
    QMap<QString, QString> values;
    const auto add = [&](const char *key, const char *name) {
        const auto k = QString::fromLatin1(key);
        if (appearance.contains(k))
            values.insert(QString::fromLatin1(name), appearance.value(k).toString());
    };
    add("color", "color");
    add("width", "width");
    add("lineStyle", "line_style");
    add("linePosition", "line_3d_visualization_position_type");
    add("wallColor", "line_3d_visualization_wall_color_type");
    add("exaggeration", "vertical_exaggeration_scale");
    add("fixedHeight", "elevation_meters");
    add("gradientPalette", "color_palette");
    for (const auto &pair : {qMakePair("showArrows", "show_arrows"),
                             qMakePair("showStartFinish", "show_start_finish")}) {
        const auto key = QString::fromLatin1(pair.first);
        if (appearance.contains(key))
            values.insert(QString::fromLatin1(pair.second), appearance.value(key).toBool()
                          ? QStringLiteral("true") : QStringLiteral("false"));
    }
    if (appearance.contains(QStringLiteral("coloring"))) {
        const auto coloring = appearance.value(QStringLiteral("coloring")).toString();
        values.insert(QStringLiteral("coloring_type"), coloring == QStringLiteral("elevation")
                      ? QStringLiteral("altitude") : coloring.isEmpty() ? QStringLiteral("solid") : coloring);
    }
    if (appearance.contains(QStringLiteral("visualization"))) {
        auto value = appearance.value(QStringLiteral("visualization")).toString();
        const QMap<QString, QString> names{{"speed", "shared_string_speed"},
            {"sensor_speed", "shared_string_speed"}, {"heart_rate", "map_widget_ant_heart_rate"},
            {"cadence", "map_widget_ant_bicycle_cadence"}, {"power", "map_widget_ant_bicycle_power"},
            {"temperature", "shared_string_temperature"}, {"", "none"}};
        values.insert(QStringLiteral("line_3d_visualization_by_type"), names.value(value, value));
    }
    if (!split.isEmpty()) {
        values.insert(QStringLiteral("split_type"), split.value(QStringLiteral("type")).toString());
        values.insert(QStringLiteral("split_interval"), split.value(QStringLiteral("interval")).toString());
    }
    return values;
}

// Rewrite only OsmAnd's root appearance extensions, preserving unrelated XML.
bool rewriteExtensions(QFile &source, QSaveFile &destination, const QMap<QString, QString> &values)
{
    const auto osmandNamespace = QStringLiteral("https://osmand.net/docs/technical/osmand-file-formats/osmand-gpx");
    QXmlStreamReader reader(&source);
    QXmlStreamWriter writer(&destination);
    int depth = 0;
    QString gpxNamespace, rootPrefix;
    bool rootExtensions = false, wroteExtensions = false;
    const auto writeValues = [&] {
        for (auto it = values.cbegin(); it != values.cend(); ++it) {
            writer.writeStartElement(QStringLiteral("osmlin:") + it.key());
            writer.writeNamespace(osmandNamespace, QStringLiteral("osmlin"));
            writer.writeCharacters(it.value());
            writer.writeEndElement();
        }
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
            } else if (depth == 1 && reader.name() == u"extensions" && reader.namespaceUri() == gpxNamespace) {
                if (wroteExtensions)
                    return false;
                wroteExtensions = rootExtensions = true;
            } else if (depth == 2 && rootExtensions && values.contains(reader.name().toString())
                       && (reader.namespaceUri() == osmandNamespace || reader.namespaceUri() == u"https://osmand.net"
                           || reader.namespaceUri() == u"http://osmand.net"
                           || (reader.prefix().isEmpty() && (reader.namespaceUri().isEmpty()
                                                              || reader.namespaceUri() == gpxNamespace)))) {
                reader.skipCurrentElement();
                continue;
            }
            writer.writeStartElement(reader.qualifiedName().toString());
            for (const auto &ns : reader.namespaceDeclarations()) {
                if (ns.prefix().isEmpty())
                    writer.writeDefaultNamespace(ns.namespaceUri().toString());
                else
                    writer.writeNamespace(ns.namespaceUri().toString(), ns.prefix().toString());
            }
            for (const auto &attribute : reader.attributes())
                writer.writeAttribute(attribute.qualifiedName().toString(), attribute.value().toString());
            ++depth;
            continue;
        }
        if (token == QXmlStreamReader::EndElement) {
            if (depth == 2 && rootExtensions) {
                writeValues();
                rootExtensions = false;
            } else if (depth == 1 && !wroteExtensions && !values.isEmpty()) {
                writer.writeStartElement(rootPrefix.isEmpty() ? QStringLiteral("extensions")
                                         : rootPrefix + QStringLiteral(":extensions"));
                writeValues();
                writer.writeEndElement();
            }
            --depth;
        }
        if (token != QXmlStreamReader::Invalid)
            writer.writeCurrentToken(reader);
    }
    return depth == 0 && !reader.hasError() && !writer.hasError() && destination.commit();
}
}

QVariantMap TrackExport::overrides(const QVariantMap &appearance, const QVariantMap &importedAppearance,
                                   bool basicAppearanceInMetadata)
{
    auto overrides = appearance;
    for (auto it = overrides.begin(); it != overrides.end();) {
        const auto imported = importedAppearance.value(it.key());
        const bool unchangedColoring = it.key() == QStringLiteral("coloring")
            && imported.toString() == it.value().toString();
        if (imported == it.value() || unchangedColoring)
            it = overrides.erase(it);
        else
            ++it;
    }
    if (basicAppearanceInMetadata) {
        overrides.remove(QStringLiteral("color"));
        overrides.remove(QStringLiteral("width"));
    }
    return overrides;
}

bool TrackExport::writeStyledGpx(const QString &sourcePath, const QString &destinationPath,
                                 const QVariantMap &appearance, const QVariantMap &split)
{
    QFile source(sourcePath);
    QSaveFile destination(destinationPath);
    if (!source.open(QIODevice::ReadOnly) || !destination.open(QIODevice::WriteOnly))
        return false;
    return rewriteExtensions(source, destination, extensionValues(appearance, split));
}
