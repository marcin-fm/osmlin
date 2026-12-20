#include "TrackWaypoints.h"

#include <QDateTime>
#include <QColor>
#include <QFile>
#include <QGeoCoordinate>
#include <QStringList>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>

namespace {
const QString osmandNamespace = QStringLiteral("https://osmand.net/docs/technical/osmand-file-formats/osmand-gpx");

void writeGroupAttributes(QXmlStreamWriter &writer, const QVariantMap &appearance)
{
    for (auto it = appearance.cbegin(); it != appearance.cend(); ++it)
        if (!it.value().toString().isEmpty())
            writer.writeAttribute(it.key(), it.value().toString());
}

void writeGroup(QXmlStreamWriter &writer, const QString &name, const QVariantMap &attributes)
{
    writer.writeStartElement(QStringLiteral("osmand:group"));
    writer.writeNamespace(osmandNamespace, QStringLiteral("osmand"));
    writer.writeAttribute(QStringLiteral("name"), name);
    writeGroupAttributes(writer, attributes);
    writer.writeEndElement();
}

void writeGroups(QXmlStreamWriter &writer, const QString &name, const QVariantMap &attributes)
{
    writer.writeStartElement(QStringLiteral("osmand:points_groups"));
    writer.writeNamespace(osmandNamespace, QStringLiteral("osmand"));
    writeGroup(writer, name, attributes);
    writer.writeEndElement();
}

void writeAppearance(QXmlStreamWriter &writer, const TrackWaypoints::Point &point)
{
    const auto write = [&](const QString &name, const QString &value) {
        if (!value.isEmpty()) {
            writer.writeStartElement(QStringLiteral("osmand:") + name);
            writer.writeNamespace(osmandNamespace, QStringLiteral("osmand"));
            writer.writeCharacters(value);
            writer.writeEndElement();
        }
    };
    write(QStringLiteral("color"), point.color);
    write(QStringLiteral("icon"), point.icon);
    write(QStringLiteral("background"), point.background);
    write(QStringLiteral("address"), point.address);
}

QString fieldName(const QString &prefix, const QString &name)
{
    return prefix.isEmpty() ? name : prefix + u':' + name;
}

void writeField(QXmlStreamWriter &writer, const QString &prefix,
                const QString &name, const QString &value)
{
    if (!value.isEmpty())
        writer.writeTextElement(fieldName(prefix, name), value);
}

void writePoint(QXmlStreamWriter &writer, const QString &prefix, const TrackWaypoints::Point &point)
{
    writer.writeStartElement(fieldName(prefix, QStringLiteral("wpt")));
    writer.writeAttribute(QStringLiteral("lat"), QString::number(point.location.y(), 'f', 7));
    writer.writeAttribute(QStringLiteral("lon"), QString::number(point.location.x(), 'f', 7));
    writer.writeTextElement(fieldName(prefix, QStringLiteral("time")),
                            QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    writeField(writer, prefix, QStringLiteral("name"), point.name);
    writeField(writer, prefix, QStringLiteral("desc"), point.description);
    writeField(writer, prefix, QStringLiteral("type"), point.category);
    if (!point.color.isEmpty() || !point.icon.isEmpty() || !point.background.isEmpty() || !point.address.isEmpty()) {
        writer.writeStartElement(fieldName(prefix, QStringLiteral("extensions")));
        writeAppearance(writer, point);
        writer.writeEndElement();
    }
    writer.writeEndElement();
}

// GPX orders these children. Insert a new field before the next known
// successor while keeping existing children, namespaces and extensions intact.
int fieldOrder(QStringView name)
{
    static const QStringList order{QStringLiteral("ele"), QStringLiteral("time"),
        QStringLiteral("magvar"), QStringLiteral("geoidheight"), QStringLiteral("name"),
        QStringLiteral("cmt"), QStringLiteral("desc"), QStringLiteral("src"),
        QStringLiteral("link"), QStringLiteral("url"), QStringLiteral("urlname"),
        QStringLiteral("sym"), QStringLiteral("type"),
        QStringLiteral("fix"), QStringLiteral("sat"), QStringLiteral("hdop"),
        QStringLiteral("vdop"), QStringLiteral("pdop"), QStringLiteral("ageofdgpsdata"),
        QStringLiteral("dgpsid"), QStringLiteral("extensions")};
    const auto index = order.indexOf(name);
    return index < 0 ? 0 : int(index);
}

TrackWaypoints::Result editPoint(QXmlStreamReader &reader, QXmlStreamWriter &writer,
                                const TrackWaypoints::Point &original,
                                const TrackWaypoints::Point *replacement)
{
    using TrackWaypoints::Result;
    bool latValid = false;
    bool lonValid = false;
    const auto attributes = reader.attributes();
    const auto lat = attributes.value(u"lat").toDouble(&latValid);
    const auto lon = attributes.value(u"lon").toDouble(&lonValid);
    constexpr double tolerance = 0.00000005 + 1e-12;
    if (!latValid || !lonValid || !std::isfinite(lat) || !std::isfinite(lon)
        || std::abs(lat - original.location.y()) > tolerance
        || std::abs(lon - original.location.x()) > tolerance)
        return Result::Changed;

    struct Field {
        QString name;
        const QString &previous;
        const QString &value;
        bool seen = false;
        bool written = false;
    };
    const QString empty;
    Field fields[] = {
        {QStringLiteral("name"), original.name, replacement ? replacement->name : empty},
        {QStringLiteral("desc"), original.description, replacement ? replacement->description : empty},
        {QStringLiteral("type"), original.category, replacement ? replacement->category : empty}
    };
    const auto ns = reader.namespaceUri().toString();
    const auto prefix = reader.prefix().toString();
    bool extensionsSeen = false;
    bool inExtensions = false;
    bool appearanceSeen[4] = {false, false, false, false};
    const QString names[] = {QStringLiteral("color"), QStringLiteral("icon"), QStringLiteral("background"), QStringLiteral("address")};
    const QString before[] = {original.color, original.icon, original.background, original.address};
    const QString after[] = {replacement ? replacement->color : QString(),
                             replacement ? replacement->icon : QString(),
                             replacement ? replacement->background : QString(),
                             replacement ? replacement->address : QString()};
    const auto same = [](const QString &a, const QString &b, bool color) {
        if (a == b) return true;
        const QColor ca(a), cb(b);
        return color && ca.isValid() && cb.isValid() && ca.rgba() == cb.rgba();
    };
    const auto writeMissing = [&] {
        if (!replacement) return;
        TrackWaypoints::Point missing;
        if (!appearanceSeen[0]) missing.color = after[0];
        if (!appearanceSeen[1]) missing.icon = after[1];
        if (!appearanceSeen[2]) missing.background = after[2];
        if (!appearanceSeen[3]) missing.address = after[3];
        writeAppearance(writer, missing);
    };
    const auto writeBefore = [&](int order) {
        for (auto &field : fields) {
            if (!field.written && fieldOrder(field.name) < order) {
                if (replacement)
                    writeField(writer, prefix, field.name, field.value);
                field.written = true;
            }
        }
    };
    if (replacement)
        writer.writeCurrentToken(reader);
    int depth = 1;
    while (!reader.atEnd()) {
        const auto token = reader.readNext();
        if (token == QXmlStreamReader::StartElement) {
            if (depth == 2 && inExtensions
                && (reader.namespaceUri().isEmpty() || reader.namespaceUri() == ns
                    || reader.namespaceUri().contains(u"osmand.net"))) {
                for (int i = 0; i < 4; ++i) {
                    if (reader.name() != names[i]) continue;
                    // Preserve attributes and namespace declarations on known fields.
                    if (replacement && !after[i].isEmpty())
                        writer.writeCurrentToken(reader);
                    const auto value = reader.readElementText();
                    if (reader.hasError()) return Result::Failed;
                    if (appearanceSeen[i] || !same(value, before[i], i == 0)) return Result::Changed;
                    appearanceSeen[i] = true;
                    if (replacement && !after[i].isEmpty()) {
                        writer.writeCharacters(after[i]);
                        writer.writeEndElement();
                    }
                    goto nextToken;
                }
            }
            if (depth == 1 && reader.namespaceUri() == ns) {
                if (reader.name() == u"extensions") {
                    extensionsSeen = true;
                    inExtensions = true;
                }
                writeBefore(fieldOrder(reader.name()));
                const auto field = std::find_if(std::begin(fields), std::end(fields), [&](const Field &item) {
                    return item.name == reader.name();
                });
                if (field != std::end(fields)) {
                    const auto value = reader.readElementText();
                    if (reader.hasError())
                        return Result::Failed;
                    if (field->seen || value != field->previous)
                        return Result::Changed;
                    field->seen = true;
                    if (replacement && !field->written)
                        writeField(writer, prefix, field->name, field->value);
                    field->written = true;
                    continue;
                }
            }
            ++depth;
        } else if (token == QXmlStreamReader::EndElement && --depth == 0) {
            for (const auto &field : fields) {
                if (!field.seen && !field.previous.isEmpty())
                    return Result::Changed;
            }
            writeBefore(std::numeric_limits<int>::max());
            for (int i = 0; i < 4; ++i)
                if (!appearanceSeen[i] && !before[i].isEmpty()) return Result::Changed;
            if (!extensionsSeen && replacement
                && (!after[0].isEmpty() || !after[1].isEmpty() || !after[2].isEmpty() || !after[3].isEmpty())) {
                writer.writeStartElement(fieldName(prefix, QStringLiteral("extensions")));
                writeMissing();
                writer.writeEndElement();
            }
            if (replacement)
                writer.writeCurrentToken(reader);
            return Result::Saved;
        } else if (token == QXmlStreamReader::EndElement && depth == 1 && extensionsSeen
                   && reader.namespaceUri() == ns && reader.name() == u"extensions") {
            writeMissing();
            inExtensions = false;
        }
        if (replacement && token != QXmlStreamReader::Invalid)
            writer.writeCurrentToken(reader);
    nextToken:;
    }
    return Result::Failed;
}

bool groupElement(const QXmlStreamReader &reader, QStringView name, const QString &ns)
{
    const auto uri = reader.namespaceUri();
    return reader.name() == name && (uri.isEmpty() || uri == ns || uri.contains(u"osmand.net"));
}

void startGroup(const QXmlStreamReader &reader, QXmlStreamWriter &writer,
                const QVariantMap &attributes, const QString *newName = nullptr)
{
    writer.writeStartElement(reader.qualifiedName().toString());
    for (const auto &decl : reader.namespaceDeclarations())
        writer.writeNamespace(decl.namespaceUri().toString(), decl.prefix().toString());
    for (const auto &attr : reader.attributes()) {
        if (newName && attr.namespaceUri().isEmpty() && attr.name() == u"name")
            writer.writeAttribute(QStringLiteral("name"), *newName);
        else if (!attr.namespaceUri().isEmpty() || !attributes.contains(attr.name().toString()))
            writer.writeAttribute(attr.qualifiedName().toString(), attr.value().toString());
    }
    writeGroupAttributes(writer, attributes);
}

bool readSource(const QString &path, QByteArray &bytes)
{
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly))
        return false;
    bytes = input.readAll();
    return input.error() == QFileDevice::NoError;
}

}

TrackWaypoints::EditResult TrackWaypoints::edit(const QString &path, const QVariantMap &original,
                                               const QVariantMap &replacement, bool lastGeometry)
{
    const auto point = [](const QVariantMap &data) {
        return Point{data.value(QStringLiteral("location")).toPointF(),
            data.value(QStringLiteral("name")).toString(), data.value(QStringLiteral("category")).toString(),
            data.value(QStringLiteral("description")).toString(),
            data.value(QStringLiteral("color")).toString(), data.value(QStringLiteral("icon")).toString(),
            data.value(QStringLiteral("background")).toString(), data.value(QStringLiteral("address")).toString()};
    };
    const auto previous = point(original);
    auto next = point(replacement);
    bool indexValid = false;
    const int index = original.value(QStringLiteral("index")).toInt(&indexValid);
    if (!original.isEmpty() && (!indexValid || index < 0
        || !original.value(QStringLiteral("location")).canConvert<QPointF>()))
        return EditResult::Changed;
    if (replacement.isEmpty() && lastGeometry)
        return EditResult::LastGeometry;
    if (!replacement.isEmpty()) {
        next.name = next.name.trimmed();
        next.category = next.category.trimmed();
        if (!next.color.isEmpty() && !QColor::fromString(next.color).isValid())
            return EditResult::InvalidColor;
        if (!replacement.value(QStringLiteral("location")).canConvert<QPointF>()
            || !QGeoCoordinate(next.location.y(), next.location.x()).isValid())
            return EditResult::InvalidLocation;
    }
    switch (write(path, index, original.isEmpty() ? nullptr : &previous,
                  replacement.isEmpty() ? nullptr : &next)) {
    case Result::Saved: return EditResult::Saved;
    case Result::Changed: return EditResult::Changed;
    case Result::Failed: return EditResult::Failed;
    }
    return EditResult::Failed;
}

TrackWaypoints::Result TrackWaypoints::write(const QString &path, int index, const Point *original,
                                           const Point *replacement)
{
    if ((!original && !replacement) || (original && index < 0))
        return Result::Failed;

    QByteArray source;
    if (!readSource(path, source))
        return Result::Failed;

    QByteArray result;
    QXmlStreamReader reader(source);
    QXmlStreamWriter writer(&result);
    QString ns;
    QString prefix;
    int depth = 0;
    int waypoint = 0;
    bool changed = false;
    while (!reader.atEnd()) {
        const auto token = reader.readNext();
        if (token == QXmlStreamReader::DTD)
            return Result::Failed;
        if (token == QXmlStreamReader::StartElement) {
            if (depth == 0) {
                if (reader.name() != u"gpx")
                    return Result::Failed;
                ns = reader.namespaceUri().toString();
                prefix = reader.prefix().toString();
            } else if (depth == 1 && reader.namespaceUri() == ns) {
                if (!original && !changed
                    && (reader.name() == u"rte" || reader.name() == u"trk" || reader.name() == u"extensions")) {
                    writePoint(writer, prefix, *replacement);
                    changed = true;
                }
                if (original && reader.name() == u"wpt" && waypoint++ == index) {
                    const auto result = editPoint(reader, writer, *original, replacement);
                    if (result != Result::Saved)
                        return result;
                    changed = true;
                    continue;
                }
            }
            ++depth;
        } else if (token == QXmlStreamReader::EndElement && --depth == 0 && !original && !changed) {
            writePoint(writer, prefix, *replacement);
            changed = true;
        }
        if (token != QXmlStreamReader::Invalid)
            writer.writeCurrentToken(reader);
    }
    if (reader.hasError() || writer.hasError())
        return Result::Failed;
    if (!changed)
        return Result::Changed;
    return GpxEdit::replace(path, source, result);
}

TrackWaypoints::Result TrackWaypoints::writeGroupEdit(const QString &path, const GroupEdit &edit)
{
    if (edit.points.isEmpty() || edit.points.firstKey() < 0)
        return Result::Failed;
    const auto &oldGroup = edit.originalName;
    const auto &newGroup = edit.name;
    const auto &groupAppearance = edit.appearance;
    const bool renameGroup = oldGroup != newGroup;
    QByteArray source;
    if (!readSource(path, source)) return Result::Failed;
    QByteArray result;
    QXmlStreamReader reader(source);
    QXmlStreamWriter writer(&result);
    QString ns, prefix;
    int depth = 0, index = 0, changed = 0;
    bool extensions = false, groups = false, oldFound = false, newFound = false;
    bool rootExtensions = false, groupsSeen = false;
    while (!reader.atEnd()) {
        const auto token = reader.readNext();
        if (token == QXmlStreamReader::DTD) return Result::Failed;
        if (token == QXmlStreamReader::StartElement) {
            if (depth == 0) {
                if (reader.name() != u"gpx") return Result::Failed;
                ns = reader.namespaceUri().toString();
                prefix = reader.prefix().toString();
            } else if (depth == 1 && reader.namespaceUri() == ns && reader.name() == u"extensions") {
                if (rootExtensions) return Result::Failed;
                rootExtensions = extensions = true;
            } else if (depth == 2 && extensions && groupElement(reader, u"points_groups", ns)) {
                if (groupsSeen) return Result::Failed;
                groupsSeen = groups = true;
            } else if (depth == 3 && groups && groupElement(reader, u"group", ns)) {
                const auto name = reader.attributes().value(u"name");
                if (renameGroup && name == newGroup) newFound = true;
                if (name == oldGroup) {
                    if (oldFound) return Result::Failed;
                    oldFound = true;
                    startGroup(reader, writer, groupAppearance, &newGroup);
                    ++depth;
                    continue;
                }
            } else if (depth == 1 && reader.namespaceUri() == ns && reader.name() == u"wpt") {
                const int current = index++;
                const auto point = edit.points.constFind(current);
                if (point != edit.points.cend()) {
                    const auto status = editPoint(reader, writer, point->original, &point->replacement);
                    if (status != Result::Saved) return status;
                    ++changed;
                    continue;
                }
            }
            ++depth;
        } else if (token == QXmlStreamReader::EndElement) {
            if (depth == 3 && groups) {
                if (!oldFound && !groupAppearance.isEmpty())
                    writeGroup(writer, newGroup, groupAppearance);
                groups = false;
            }
            if (depth == 2 && extensions) {
                if (!groupsSeen && !groupAppearance.isEmpty())
                    writeGroups(writer, newGroup, groupAppearance);
                extensions = false;
            }
            if (depth == 1 && !rootExtensions && !groupAppearance.isEmpty()) {
                writer.writeStartElement(fieldName(prefix, QStringLiteral("extensions")));
                writeGroups(writer, newGroup, groupAppearance);
                writer.writeEndElement();
            }
            --depth;
        }
        if (token != QXmlStreamReader::Invalid) writer.writeCurrentToken(reader);
    }
    if (reader.hasError() || writer.hasError()) return Result::Failed;
    if (changed != edit.points.size()) return Result::Changed;
    if (renameGroup && newFound) return Result::Failed;
    return GpxEdit::replace(path, source, result);
}

TrackWaypoints::Result TrackWaypoints::setGroupHidden(const QString &path, const QString &group, bool hidden)
{
    QByteArray source;
    if (!readSource(path, source)) return Result::Failed;
    QByteArray result;
    QXmlStreamReader reader(source);
    QXmlStreamWriter writer(&result);
    QString ns, prefix;
    int depth = 0;
    bool extensions = false, groups = false, found = false, rootExtensions = false, groupsSeen = false;
    const QVariantMap attributes{{QStringLiteral("hidden"), hidden ? QStringLiteral("true") : QString()}};
    while (!reader.atEnd()) {
        const auto token = reader.readNext();
        if (token == QXmlStreamReader::DTD) return Result::Failed;
        if (token == QXmlStreamReader::StartElement) {
            if (depth == 0) {
                if (reader.name() != u"gpx") return Result::Failed;
                ns = reader.namespaceUri().toString();
                prefix = reader.prefix().toString();
            } else if (depth == 1 && reader.namespaceUri() == ns && reader.name() == u"extensions") {
                if (rootExtensions) return Result::Failed;
                rootExtensions = extensions = true;
            } else if (depth == 2 && extensions && groupElement(reader, u"points_groups", ns)) {
                if (groupsSeen) return Result::Failed;
                groupsSeen = groups = true;
            } else if (depth == 3 && groups && groupElement(reader, u"group", ns)
                       && reader.attributes().value(u"name") == group) {
                if (found) return Result::Failed;
                found = true;
                startGroup(reader, writer, attributes);
                ++depth;
                continue;
            }
            ++depth;
        } else if (token == QXmlStreamReader::EndElement) {
            if (depth == 3 && groups) {
                if (!found)
                    writeGroup(writer, group, attributes);
                groups = false;
            } else if (depth == 2 && extensions) {
                if (!groupsSeen)
                    writeGroups(writer, group, attributes);
                extensions = false;
            } else if (depth == 1 && !rootExtensions) {
                writer.writeStartElement(fieldName(prefix, QStringLiteral("extensions")));
                writeGroups(writer, group, attributes);
                writer.writeEndElement();
            }
            --depth;
        }
        if (token != QXmlStreamReader::Invalid) writer.writeCurrentToken(reader);
    }
    if (reader.hasError() || writer.hasError()) return Result::Failed;
    return GpxEdit::replace(path, source, result);
}

namespace {
TrackWaypoints::Point waypointPoint(const QVariantMap &data)
{
    return {data.value(QStringLiteral("location")).toPointF(),
            data.value(QStringLiteral("name")).toString(), data.value(QStringLiteral("category")).toString(),
            data.value(QStringLiteral("description")).toString(),
            data.value(QStringLiteral("color")).toString(), data.value(QStringLiteral("icon")).toString(),
            data.value(QStringLiteral("background")).toString(), data.value(QStringLiteral("address")).toString()};
}

}

TrackWaypoints::GroupPlanResult TrackWaypoints::planGroupEdit(
    const QString &group, const QVariantMap &changes, const QStringList &categories,
    const QVariantList &items, GroupEdit &edit)
{
    const auto newGroup = changes.contains(QStringLiteral("category"))
        ? changes.value(QStringLiteral("category")).toString().trimmed() : group;
    const bool updatePointsAppearance = changes.value(QStringLiteral("updatePointsAppearance"), true).toBool();
    if (newGroup != group && categories.contains(newGroup))
        return GroupPlanResult::DuplicateName;
    edit = GroupEdit{group, newGroup, {}, {}};
    for (const auto &key : {QStringLiteral("color"), QStringLiteral("icon"), QStringLiteral("background")}) {
        if (changes.contains(key))
            edit.appearance.insert(key, changes.value(key));
    }
    const auto color = edit.appearance.value(QStringLiteral("color")).toString();
    if (!color.isEmpty() && !QColor::fromString(color).isValid())
        return GroupPlanResult::InvalidColor;
    for (const auto &item : items) {
        const auto data = item.toMap();
        if (data.value(QStringLiteral("category")).toString() != group) continue;
        const int pointIndex = data.value(QStringLiteral("index")).toInt();
        const auto original = waypointPoint(data);
        auto point = original;
        point.category = newGroup;
        if (updatePointsAppearance) {
            point.color = edit.appearance.value(QStringLiteral("color"), point.color).toString();
            point.icon = edit.appearance.value(QStringLiteral("icon"), point.icon).toString();
            point.background = edit.appearance.value(QStringLiteral("background"), point.background).toString();
        }
        if (!point.color.isEmpty() && !QColor::fromString(point.color).isValid())
            return GroupPlanResult::InvalidColor;
        edit.points.insert(pointIndex, PointEdit{original, std::move(point)});
    }
    return GroupPlanResult::Ready;
}
