#include <OsmAndCore/QtExtensions.h>

#include "Favorites.h"
#include "ParkingGpxCodec.h"

#include <OsmAndCore/FavoriteLocationsCollection.h>
#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/IFavoriteLocation.h>

#include <QCryptographicHash>
#include <QDir>
#include <QDateTime>
#include <QFileInfo>
#include <QGeoCoordinate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QTimeZone>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
using Document = OsmAnd::GpxDocument;
const QColor defaultColor(0xe6, 0xa5, 0x30);
const auto visitedDate = QStringLiteral("visited_date");
const auto markerId = QStringLiteral("osmlin_marker_id");
const auto markerGroupJournal = QStringLiteral("osmlin_marker_group_journal");
const auto pickupDate = QStringLiteral("pickup_date");
const auto pointType = QStringLiteral("point_type");
const auto addressKey = QStringLiteral("address");
const auto personal = QStringLiteral("personal");
const auto parkingType = QStringLiteral("parking");
const auto iconKey = QStringLiteral("icon");
const auto backgroundKey = QStringLiteral("background");
const auto colorKey = QStringLiteral("color");
const auto defaultIcon = QStringLiteral("special_star");
const auto defaultBackground = QStringLiteral("circle");

QPointF coordinates(const Document::WptPt &point)
{
    return {point.position.longitude, point.position.latitude};
}

bool validLocation(const QPointF &location)
{
    return std::abs(location.x()) <= 180 && std::abs(location.y()) <= 90;
}

bool isSpecialPoint(const Document::WptPt &point, const QString &type)
{
    const auto declared = point.getValues().value(pointType).toString();
    return declared.compare(type, Qt::CaseInsensitive) == 0
        || (declared.isEmpty() && point.type == personal
            && point.name.compare(type, Qt::CaseInsensitive) == 0);
}

bool editableFavorite(const Document::WptPt &point)
{
    return !isSpecialPoint(point, parkingType)
        && !isSpecialPoint(point, QStringLiteral("home"))
        && !isSpecialPoint(point, QStringLiteral("work"));
}

bool contains(const Document &document, const QString &name, const QString &group)
{
    return std::any_of(document.points.cbegin(), document.points.cend(), [&](const auto &point) {
        return point->name == name && point->type == group;
    });
}

bool writeGpx(const Document &document, const QString &path)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    QXmlStreamWriter writer(&file);
    writer.setAutoFormatting(true);
    return document.saveTo(writer, QFileInfo(path).fileName(), QStringLiteral("osmlin"))
        && !writer.hasError() && file.commit();
}

std::shared_ptr<Document> copyDocument(const Document &source)
{
    auto copy = std::make_shared<Document>();
    copy->version = source.version;
    copy->creator = source.creator;
    copy->metadata = source.metadata;
    copy->points = source.points;
    copy->pointsGroups = source.pointsGroups;
    copy->extensions = source.extensions;
    copy->attributes = source.attributes;
    return copy;
}

std::shared_ptr<Document::WptPt> copyPoint(const Document::WptPt &source)
{
    auto point = std::make_shared<Document::WptPt>();
    point->position = source.position;
    point->name = source.name;
    point->description = source.description;
    point->elevation = source.elevation;
    point->timestamp = source.timestamp;
    point->comment = source.comment;
    point->type = source.type;
    point->links = source.links;
    point->horizontalDilutionOfPrecision = source.horizontalDilutionOfPrecision;
    point->verticalDilutionOfPrecision = source.verticalDilutionOfPrecision;
    point->speed = source.speed;
    point->heading = source.heading;
    point->value = source.value;
    point->attributes = source.attributes;
    point->extensions = source.extensions;
    return point;
}

void setExtension(Document::WptPt &point, const QString &name, const QString &value)
{
    if (value.isEmpty()) {
        point.removeExtension(name);
        return;
    }
    auto extension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
    extension->name = name;
    extension->value = value;
    point.addExtension(extension);
}
}

Favorites::Favorites(const QString &path, QObject *parent)
    : QAbstractListModel(parent), m_path(path), m_document(std::make_shared<Document>())
{
    m_grouped.setSourceModel(this);
    m_grouped.setSortRole(Group);
    m_grouped.sort(0);
    if (!QFileInfo::exists(path))
        return;
    const auto loaded = Document::loadFrom(path);
    if (!loaded || !loaded->tracks.isEmpty() || !loaded->routes.isEmpty()) {
        m_loadFailed = true;
        fail(tr("Could not read the saved favorites."));
        return;
    }
    beginResetModel();
    m_document = loaded;
    endResetModel();
}

int Favorites::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_document->points.size();
}

QVariant Favorites::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::DoNotUseParent))
        return {};
    const auto &point = *m_document->points.at(index.row());
    switch (role) {
    case Name: return isSpecialPoint(point, parkingType) ? tr("Parking position") : point.name;
    case Group: return point.type;
    case Location: return coordinates(point);
    case SourceRow: return index.row();
    case GroupSection: return u'/' + point.type;
    case Editable: return editableFavorite(point);
    case Search: return point.name + u' ' + point.type;
    default: return {};
    }
}

QHash<int, QByteArray> Favorites::roleNames() const
{
    return {{Name, "name"}, {Group, "group"}, {Location, "location"},
            {SourceRow, "sourceRow"}, {GroupSection, "groupSection"}, {Editable, "editable"},
            {Search, "search"}};
}

QString Favorites::error() const
{
    return m_error;
}

QStringList Favorites::groups() const
{
    auto names = m_document->pointsGroups.keys();
    for (const auto &point : m_document->points) {
        if (!names.contains(point->type))
            names.append(point->type);
    }
    names.sort(Qt::CaseInsensitive);
    return names;
}

QAbstractItemModel *Favorites::grouped()
{
    return &m_grouped;
}

void Favorites::setSearchText(const QString &text)
{
    m_grouped.setFilterRole(Search);
    m_grouped.setFilterCaseSensitivity(Qt::CaseInsensitive);
    m_grouped.setFilterFixedString(text.trimmed());
}

QColor Favorites::groupColor(const QString &group) const
{
    const auto entry = m_document->pointsGroups.value(group);
    return entry != nullptr && entry->color != OsmAnd::ColorARGB()
        ? QColor::fromRgba(entry->color.argb) : defaultColor;
}

QString Favorites::groupIcon(const QString &group) const
{
    const auto entry = m_document->pointsGroups.value(group);
    return entry != nullptr ? entry->iconName : QString();
}

QString Favorites::groupBackground(const QString &group) const
{
    const auto entry = m_document->pointsGroups.value(group);
    return entry != nullptr && !entry->backgroundType.isEmpty() ? entry->backgroundType : defaultBackground;
}

bool Favorites::groupVisible(const QString &group) const
{
    const auto entry = m_document->pointsGroups.value(group);
    return entry == nullptr || !entry->hidden;
}

QVariant Favorites::specialLocation(const QString &type) const
{
    for (const auto &point : m_document->points) {
        const auto location = coordinates(*point);
        if (validLocation(location) && isSpecialPoint(*point, type))
            return location;
    }
    return {};
}

QVariantMap Favorites::parking() const
{
    for (const auto &point : m_document->points) {
        const auto location = coordinates(*point);
        if (validLocation(location) && isSpecialPoint(*point, parkingType)) {
            const auto extensions = point->getValues();
            return {{QStringLiteral("location"), location},
                    {QStringLiteral("started"), point->timestamp},
                    {QStringLiteral("pickup"), ParkingGpxCodec::pickup(extensions)},
                    {QStringLiteral("calendarEvent"), ParkingGpxCodec::calendarEvent(extensions)}};
        }
    }
    return {};
}

bool Favorites::setParking(const QPointF &location, int durationMinutes)
{
    if (!validLocation(location) || durationMinutes < 0 || durationMinutes > 23 * 60 + 55
        || durationMinutes % 5 != 0)
        return fail(tr("Enter a valid parking location and time limit."));

    auto document = copyDocument(*m_document);
    document->points.removeIf([](const auto &point) { return isSpecialPoint(*point, parkingType); });
    auto point = std::make_shared<Document::WptPt>();
    point->name = parkingType;
    point->type = personal;
    point->position = {location.y(), location.x()};
    point->timestamp = QDateTime::currentDateTimeUtc();
    setExtension(*point, pointType, parkingType);
    setExtension(*point, QStringLiteral("color"), QStringLiteral("#ff244dbd"));
    setExtension(*point, QStringLiteral("icon"), durationMinutes > 0
        ? QStringLiteral("special_parking_time_limited") : QStringLiteral("parking"));
    if (durationMinutes > 0) {
        const auto pickup = point->timestamp.addSecs(durationMinutes * 60);
        setExtension(*point, pickupDate, pickup.toString(Qt::ISODateWithMs));
    }
    document->points.append(point);
    return save(std::move(document));
}

bool Favorites::exportParkingReminder(const QUrl &file)
{
    const auto position = parking();
    const auto started = position.value(QStringLiteral("started")).toDateTime();
    const auto pickup = position.value(QStringLiteral("pickup")).toDateTime();
    if (!pickup.isValid())
        return fail(tr("Set a time limit before exporting a parking reminder."));
    const auto path = file.toLocalFile();
    if (path.isEmpty() || QFileInfo(path).suffix().compare(QStringLiteral("ics"), Qt::CaseInsensitive) != 0)
        return fail(tr("Choose a local calendar file with the .ics extension."));

    const auto toCalendarTime = [](const QDateTime &date) {
        return date.toUTC().toString(QStringLiteral("yyyyMMdd'T'HHmmss'Z'")).toLatin1();
    };
    const auto location = position.value(QStringLiteral("location")).toPointF();
    const auto coordinates = QByteArray::number(location.y(), 'f', 7) + ';'
        + QByteArray::number(location.x(), 'f', 7);
    const auto uid = QCryptographicHash::hash(
        QByteArray::number(started.toMSecsSinceEpoch()) + ':' + toCalendarTime(pickup) + ':' + coordinates,
        QCryptographicHash::Sha256).toHex().left(32) + "@osmlin";
    auto summary = tr("Pick up the car").toUtf8();
    summary.replace("\\", "\\\\").replace(",", "\\,").replace(";", "\\;")
        .replace("\r\n", "\\n").replace("\r", "\\n").replace("\n", "\\n");
    const QByteArray event = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//osmlin//Parking//EN\r\n"
        "BEGIN:VEVENT\r\nUID:" + uid + "\r\nDTSTAMP:" + toCalendarTime(QDateTime::currentDateTimeUtc())
        + "\r\nDTSTART:" + toCalendarTime(pickup)
        + "\r\nDTEND:" + toCalendarTime(pickup.addSecs(3600))
        + "\r\nGEO:" + coordinates + "\r\nSUMMARY:" + summary
        + "\r\nBEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER:PT0S\r\nDESCRIPTION:" + summary
        + "\r\nEND:VALARM\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";

    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly) || output.write(event) != event.size() || !output.commit())
        return fail(tr("Could not save the parking reminder."));
    clearError();
    return true;
}

bool Favorites::removeParking()
{
    auto document = copyDocument(*m_document);
    if (!document->points.removeIf([](const auto &point) { return isSpecialPoint(*point, parkingType); }))
        return fail(tr("No parking position is saved."));
    return save(std::move(document));
}

QVariantList Favorites::nearby(const QPointF &reference, int limit) const
{
    if (limit <= 0)
        return {};
    QList<std::pair<double, const Document::WptPt *>> sorted;
    const QGeoCoordinate origin(reference.y(), reference.x());
    for (const auto &point : m_document->points) {
        const QGeoCoordinate coordinate(point->position.latitude, point->position.longitude);
        if (coordinate.isValid())
            sorted.append({origin.isValid() ? origin.distanceTo(coordinate) : 0.0, point.get()});
    }
    const auto count = std::min<qsizetype>(limit, sorted.size());
    std::partial_sort(sorted.begin(), sorted.begin() + count, sorted.end(),
                      [](const auto &a, const auto &b) { return a.first < b.first; });
    QVariantList result;
    for (qsizetype i = 0; i < count; ++i) {
        const auto &point = *sorted.at(i).second;
        result.append(QVariantMap{{QStringLiteral("name"),
                                   isSpecialPoint(point, parkingType) ? tr("Parking position") : point.name},
                                  {QStringLiteral("group"), point.type},
                                  {QStringLiteral("location"), coordinates(point)}});
    }
    return result;
}

QList<Favorites::MarkerPoint> Favorites::markerPoints(const QString &group) const
{
    QList<MarkerPoint> points;
    for (const auto &point : m_document->points) {
        if (point->type != group || !validLocation(coordinates(*point)))
            continue;
        const auto values = point->getValues();
        const auto visited = QDateTime::fromString(values.value(visitedDate).toString(), Qt::ISODate);
        points.append({point->name, coordinates(*point), visited.isValid(),
                       point->timestamp.isValid() ? point->timestamp.toMSecsSinceEpoch() : 0,
                       visited.isValid() ? visited.toMSecsSinceEpoch() : 0,
                       values.value(markerId).toString()});
    }
    return points;
}

bool Favorites::ensureMarkerIds()
{
    auto document = copyDocument(*m_document);
    QSet<QString> ids;
    bool changed = false;
    for (auto &point : document->points) {
        auto id = point->getValues().value(markerId).toString();
        if (id.isEmpty() || ids.contains(id)) {
            auto edited = copyPoint(*point);
            id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            setExtension(*edited, markerId, id);
            point = std::move(edited);
            changed = true;
        }
        ids.insert(id);
    }
    return !changed || save(std::move(document));
}

bool Favorites::setMarkerVisitedAtById(const QString &id, qint64 visitedAt)
{
    if (id.isEmpty())
        return false;
    auto document = copyDocument(*m_document);
    for (auto &point : document->points) {
        if (point->getValues().value(markerId).toString() == id) {
            auto edited = copyPoint(*point);
            setExtension(*edited, visitedDate, visitedAt
                ? QDateTime::fromMSecsSinceEpoch(visitedAt, QTimeZone::UTC).toString(Qt::ISODateWithMs)
                : QString());
            point = std::move(edited);
            return save(std::move(document));
        }
    }
    return fail(tr("The favorite no longer exists."));
}

bool Favorites::setMarkerVisitedAt(const QString &group, const QString &name, const QPointF &location, qint64 visitedAt)
{
    auto document = copyDocument(*m_document);
    for (auto &point : document->points) {
        if (point->type == group && point->name == name && coordinates(*point) == location) {
            auto edited = copyPoint(*point);
            setExtension(*edited, visitedDate, visitedAt
                ? QDateTime::fromMSecsSinceEpoch(visitedAt, QTimeZone::UTC).toString(Qt::ISODateWithMs)
                : QString());
            point = std::move(edited);
            return save(std::move(document));
        }
    }
    return fail(tr("The favorite no longer exists."));
}

std::shared_ptr<const OsmAnd::IFavoriteLocationsCollection> Favorites::mapLocations(bool showParking, bool showFavorites) const
{
    auto locations = std::make_shared<OsmAnd::FavoriteLocationsCollection>();
    QList<std::shared_ptr<OsmAnd::IFavoriteLocation>> markers;
    for (const auto &point : m_document->points) {
        if (!validLocation(coordinates(*point)))
            continue;
        const bool parking = isSpecialPoint(*point, parkingType);
        if (parking && !showParking)
            continue;
        if (!parking && !showFavorites)
            continue;
        const auto values = point->getValues();
        bool colorOk = false;
        auto color = values.value(colorKey).toString();
        if (color.startsWith(QLatin1Char('#')))
            color.remove(0, 1);
        auto argb = color.toUInt(&colorOk, 16);
        if (colorOk && color.size() == 6)
            argb |= 0xff000000;
        const auto fallback = OsmAnd::ColorARGB(groupColor(point->type).rgba());
        const auto title = parking ? tr("Parking position") : point->name;
        const auto icon = values.value(iconKey).toString();
        const auto background = values.value(backgroundKey).toString();
        const auto marker = locations->createFavoriteLocation(point->position, {}, {}, {}, title,
            point->description, values.value(addressKey).toString(), point->type,
            icon.isEmpty() ? groupIcon(point->type) : icon,
            background.isEmpty() ? groupBackground(point->type) : background,
            colorOk ? OsmAnd::ColorARGB(argb) : fallback);
        marker->setIsHidden(!groupVisible(point->type)
            || values.value(QStringLiteral("hidden")).toString() == QStringLiteral("true"));
        markers.append(marker);
    }
    locations->addFavoriteLocations(markers);
    return locations;
}

QList<Favorites::SearchPoint> Favorites::searchPoints() const
{
    QList<SearchPoint> result;
    for (const auto &point : m_document->points) {
        const auto location = coordinates(*point);
        const auto values = point->getValues();
        if (!validLocation(location) || !groupVisible(point->type)
            || values.value(QStringLiteral("hidden")).toString() == QStringLiteral("true"))
            continue;
        const auto name = isSpecialPoint(*point, parkingType) ? tr("Parking position") : point->name;
        if (!name.isEmpty())
            result.append({name, point->type, location, values.value(addressKey).toString()});
    }
    return result;
}

bool Favorites::add(const QString &name, const QString &group, const QPointF &location)
{
    return addFavorite(name, group, location, {}, {}, {});
}

bool Favorites::addFavorite(const QString &name, const QString &group, const QPointF &location,
                            const QString &description, const QString &address, const QVariantMap &appearance)
{
    const auto title = name.trimmed();
    const auto category = group.trimmed();
    if (title.isEmpty() || !validLocation(location))
        return fail(tr("Enter a name and a valid location."));
    if (contains(*m_document, title, category))
        return fail(tr("This group already contains a favorite with that name."));

    static const QRegularExpression iconName(QStringLiteral("^[a-zA-Z0-9_]{1,128}$"));
    static const QStringList shapes{defaultBackground, QStringLiteral("square"),
                                    QStringLiteral("octagon"), QStringLiteral("comment")};
    const auto icon = appearance.value(iconKey).toString().trimmed();
    const auto background = appearance.value(backgroundKey).toString().trimmed();
    const auto color = appearance.value(colorKey).toString().trimmed();
    if (appearance.contains(iconKey) && !iconName.match(icon).hasMatch())
        return fail(tr("Icon names may contain letters, numbers, and underscores."));
    if (appearance.contains(backgroundKey) && !shapes.contains(background))
        return fail(tr("Choose a supported marker shape."));
    if (appearance.contains(colorKey) && !QColor::fromString(color).isValid())
        return fail(tr("Enter a color such as #e6a530."));

    auto document = copyDocument(*m_document);
    auto point = std::make_shared<Document::WptPt>();
    point->name = title;
    point->type = category;
    point->position = {location.y(), location.x()};
    point->timestamp = QDateTime::currentDateTimeUtc();
    point->description = description.trimmed();
    setExtension(*point, addressKey, address.trimmed());
    if (appearance.contains(iconKey))
        setExtension(*point, iconKey, icon);
    if (appearance.contains(backgroundKey))
        setExtension(*point, backgroundKey, background);
    if (appearance.contains(colorKey))
        setExtension(*point, colorKey, QColor::fromString(color).name(QColor::HexArgb));
    if (!groupVisible(category))
        setExtension(*point, QStringLiteral("hidden"), QStringLiteral("true"));
    document->points.append(point);
    return save(std::move(document));
}

bool Favorites::remove(int row)
{
    if (row < 0 || row >= rowCount())
        return false;
    auto document = copyDocument(*m_document);
    document->points.removeAt(row);
    return save(std::move(document));
}

bool Favorites::importGpx(const QUrl &file)
{
    if (!file.isLocalFile())
        return fail(tr("Select a local GPX file."));
    const auto imported = Document::loadFrom(file.toLocalFile());
    if (!imported || imported->points.isEmpty())
        return fail(tr("The GPX file contains no waypoints."));

    auto document = copyDocument(*m_document);
    for (const auto &point : imported->points) {
        const bool duplicateParking = isSpecialPoint(*point, parkingType)
            && std::any_of(document->points.cbegin(), document->points.cend(),
                           [](const auto &saved) { return isSpecialPoint(*saved, parkingType); });
        if (!duplicateParking && !point->name.isEmpty() && validLocation(coordinates(*point))
            && !contains(*document, point->name, point->type))
            document->points.append(point);
    }
    if (document->points.size() == m_document->points.size())
        return fail(tr("No new named waypoints to import."));

    for (auto it = imported->pointsGroups.cbegin(); it != imported->pointsGroups.cend(); ++it) {
        if (!document->pointsGroups.contains(it.key()))
            document->pointsGroups.insert(it.key(), it.value());
    }
    return save(std::move(document));
}

bool Favorites::exportGpx(const QUrl &file)
{
    if (m_loadFailed)
        return fail(tr("Could not read the saved favorites."));
    if (!file.isLocalFile() || !writeGpx(*m_document, file.toLocalFile()))
        return fail(tr("Could not export favorites to the selected GPX file."));
    clearError();
    return true;
}

bool Favorites::exportGroupGpx(const QString &group, const QString &path)
{
    if (m_loadFailed || !groups().contains(group))
        return fail(tr("Could not read the selected favorite group."));
    // Use the persisted native reload representation on both sides of a
    // restart, including the group defaults derived by the GPX reader.
    auto document = Document::loadFrom(m_path);
    if (!document)
        return fail(tr("Could not read the saved favorites."));
    document->points.removeIf([&group](const auto &point) { return point->type != group; });
    const auto properties = document->pointsGroups.constFind(group);
    if (properties == document->pointsGroups.cend()) {
        document->pointsGroups.clear();
    } else {
        const auto value = properties.value();
        document->pointsGroups = {{group, value}};
    }
    if (!writeGpx(*document, path))
        return fail(tr("Could not export the favorite group."));
    clearError();
    return true;
}

qint64 Favorites::modifiedTime() const
{
    return QFileInfo(m_path).lastModified().toMSecsSinceEpoch();
}

bool Favorites::importBackup(const QList<std::shared_ptr<const Document>> &documents)
{
    auto document = copyDocument(*m_document);
    const auto existing = groups();
    QSet<QString> occupied(existing.cbegin(), existing.cend());
    QSet<QString> incomingGroups;
    for (const auto &incoming : documents) {
        for (auto it = incoming->pointsGroups.cbegin(); it != incoming->pointsGroups.cend(); ++it)
            incomingGroups.insert(it.key());
        for (const auto &point : incoming->points)
            incomingGroups.insert(point->type);
    }

    QMap<QString, QString> groupNames;
    // Reserve all original names before resolving conflicts, including names
    // from other GPX files in a per-group archive.
    for (const auto &group : std::as_const(incomingGroups)) {
        if (!occupied.contains(group) || group == personal)
            groupNames.insert(group, group);
        occupied.insert(group);
    }
    auto orderedGroups = incomingGroups.values();
    orderedGroups.sort();
    for (const auto &group : std::as_const(orderedGroups)) {
        if (!groupNames.contains(group)) {
            QString name;
            for (int copy = 1; name.isEmpty() || occupied.contains(name); ++copy)
                name = QStringLiteral("%1 (%2)").arg(group).arg(copy);
            groupNames.insert(group, name);
            occupied.insert(name);
        }
    }
    if (incomingGroups.contains(personal)) {
        document->points.removeIf([](const auto &point) { return point->type == personal; });
        document->pointsGroups.remove(personal);
    }
    for (const auto &incoming : documents) {
        for (auto it = incoming->pointsGroups.cbegin(); it != incoming->pointsGroups.cend(); ++it) {
            const auto group = it.key();
            const auto name = groupNames.value(group);
            if (document->pointsGroups.contains(name))
                continue;
            auto metadata = std::make_shared<Document::PointsGroup>(*it.value());
            metadata->name = name;
            metadata->points.clear();
            document->pointsGroups.insert(name, std::move(metadata));
        }
        for (const auto &source : incoming->points) {
            const auto name = groupNames.value(source->type, source->type);
            if (source->name.isEmpty() || !validLocation(coordinates(*source))
                || contains(*document, source->name, name))
                continue;
            if (isSpecialPoint(*source, parkingType)
                && std::any_of(document->points.cbegin(), document->points.cend(),
                               [](const auto &point) { return isSpecialPoint(*point, parkingType); }))
                continue;
            auto point = copyPoint(*source);
            point->type = name;
            document->points.append(std::move(point));
        }
    }
    return save(std::move(document));
}

bool Favorites::replaceCloudGroup(const std::shared_ptr<const Document> &incoming, const QString &group)
{
    if (!incoming || (incoming->points.isEmpty() && incoming->pointsGroups.isEmpty()))
        return fail(tr("The cloud file contains no valid favorites."));
    for (const auto &point : incoming->points) {
        if (point->type != group || point->name.isEmpty() || !validLocation(coordinates(*point)))
            return fail(tr("The cloud file does not match the selected favorites group."));
    }
    for (auto it = incoming->pointsGroups.cbegin(); it != incoming->pointsGroups.cend(); ++it) {
        if (it.key() != group)
            return fail(tr("The cloud file does not match the selected favorites group."));
    }
    auto document = copyDocument(*m_document);
    const auto occupied = groups();
    QString copy;
    for (int n = 1; copy.isEmpty() || occupied.contains(copy); ++n)
        copy = tr("%1 (local copy %2)").arg(group.isEmpty() ? tr("Favorites") : group).arg(n);
    for (auto &point : document->points) {
        if (point->type == group) {
            point = copyPoint(*point);
            point->type = copy;
        }
    }
    if (document->pointsGroups.contains(group)) {
        auto metadata = std::make_shared<Document::PointsGroup>(*document->pointsGroups.take(group));
        metadata->name = copy;
        document->pointsGroups.insert(copy, std::move(metadata));
    }
    for (const auto &point : incoming->points)
        document->points.append(copyPoint(*point));
    if (incoming->pointsGroups.contains(group))
        document->pointsGroups.insert(group, std::make_shared<Document::PointsGroup>(*incoming->pointsGroups.value(group)));
    return save(std::move(document));
}

bool Favorites::move(int row, const QString &group)
{
    if (row < 0 || row >= rowCount())
        return false;
    const auto category = group.trimmed();
    const auto &source = *m_document->points.at(row);
    if (!editableFavorite(source))
        return fail(tr("This favorite cannot be moved."));
    if (source.type == category)
        return true;
    if (contains(*m_document, source.name, category))
        return fail(tr("This group already contains a favorite with that name."));

    auto document = copyDocument(*m_document);
    auto point = copyPoint(source);
    point->type = category;
    setExtension(*point, QStringLiteral("hidden"), groupVisible(category) ? QString() : QStringLiteral("true"));
    document->points[row] = std::move(point);
    return save(std::move(document));
}

bool Favorites::moveIfUnchanged(int row, const QVariantMap &original, const QString &group)
{
    const auto current = favoriteDetails(row);
    if (current.isEmpty() || current != original || !current.value(QStringLiteral("editable")).toBool())
        return fail(tr("This favorite is no longer available for editing."));
    return move(row, group);
}

QVariantMap Favorites::favoriteDetails(int row) const
{
    if (row < 0 || row >= rowCount())
        return {};
    const auto &point = *m_document->points.at(row);
    const auto values = point.getValues();
    return {
        {QStringLiteral("name"), point.name},
        {QStringLiteral("group"), point.type},
        {QStringLiteral("description"), point.description},
        {QStringLiteral("address"), values.value(addressKey).toString()},
        {iconKey, values.value(iconKey).toString()},
        {backgroundKey, values.value(backgroundKey).toString()},
        {colorKey, values.value(colorKey).toString()},
        {QStringLiteral("defaultIcon"), groupIcon(point.type).isEmpty() ? defaultIcon : groupIcon(point.type)},
        {QStringLiteral("defaultBackground"), groupBackground(point.type)},
        {QStringLiteral("defaultColor"), groupColor(point.type).name(QColor::HexArgb)},
        {QStringLiteral("location"), coordinates(point)},
        {QStringLiteral("id"), values.value(markerId).toString()},
        {QStringLiteral("editable"), editableFavorite(point)}
    };
}

QVariantList Favorites::mediaAttachmentTargets() const
{
    QVariantList targets;
    for (int row = 0; row < rowCount(); ++row) {
        const auto details = favoriteDetails(row);
        if (details.value(QStringLiteral("editable")).toBool()) {
            auto target = details;
            target.insert(QStringLiteral("row"), row);
            targets.append(target);
        }
    }
    return targets;
}

QVariantMap Favorites::mediaAttachmentSummaries() const
{
    QVariantMap summaries;
    for (const auto &point : m_document->points) {
        QSet<QString> seen;
        for (const auto &link : point->links) {
            if (!link || link->url.scheme() != QLatin1String("osmand")
                || link->url.host() != QLatin1String("media"))
                continue;
            const auto key = link->url.toString();
            if (seen.contains(key))
                continue;
            seen.insert(key);
            auto summary = summaries.value(key).toMap();
            summary.insert(QStringLiteral("name"), point->name);
            summary.insert(QStringLiteral("count"), summary.value(QStringLiteral("count")).toInt() + 1);
            summaries.insert(key, summary);
        }
    }
    return summaries;
}

QVariantList Favorites::favoritesWithMedia(const QUrl &href) const
{
    QVariantList favorites;
    for (const auto &point : m_document->points) {
        const auto attached = std::any_of(point->links.cbegin(), point->links.cend(),
            [&href](const auto &link) { return link && link->url == href; });
        if (attached) {
            favorites.append(QVariantMap{
                {QStringLiteral("id"), point->getValues().value(markerId).toString()},
                {QStringLiteral("name"), point->name},
                {QStringLiteral("group"), point->type},
                {QStringLiteral("location"), coordinates(*point)}
            });
        }
    }
    return favorites;
}

bool Favorites::hasMediaLink(const QUrl &href) const
{
    for (const auto &point : m_document->points)
        for (const auto &link : point->links)
            if (link && link->url == href)
                return true;
    return false;
}

bool Favorites::attachMedia(int row, const QVariantMap &original, const QUrl &href, const QString &title)
{
    const auto current = favoriteDetails(row);
    if (current.isEmpty() || !current.value(QStringLiteral("editable")).toBool() || current != original)
        return fail(tr("This favorite is no longer available for editing."));
    const auto &source = *m_document->points.at(row);
    for (const auto &link : source.links)
        if (link && link->url == href)
            return true;
    auto point = copyPoint(source);
    auto link = std::make_shared<Document::Link>();
    link->url = href;
    link->text = title;
    point->links.append(link);
    auto document = copyDocument(*m_document);
    document->points[row] = std::move(point);
    return save(std::move(document));
}

bool Favorites::detachMedia(const QString &favoriteId, const QUrl &href)
{
    for (int row = 0; row < rowCount(); ++row) {
        const auto &source = *m_document->points.at(row);
        if (source.getValues().value(markerId).toString() != favoriteId || !editableFavorite(source))
            continue;
        auto point = copyPoint(source);
        if (!point->links.removeIf([&href](const auto &link) { return link && link->url == href; }))
            break;
        auto document = copyDocument(*m_document);
        document->points[row] = std::move(point);
        return save(std::move(document));
    }
    return fail(tr("This media attachment is no longer available for editing."));
}

bool Favorites::replaceMediaLink(const QUrl &oldUrl, const QUrl &newUrl, const QString &title)
{
    auto document = copyDocument(*m_document);
    for (auto &point : document->points) {
        std::shared_ptr<Document::WptPt> edited;
        for (qsizetype i = 0; i < point->links.size(); ++i) {
            const auto &link = point->links.at(i);
            if (!link || link->url != oldUrl)
                continue;
            if (!edited)
                edited = copyPoint(*point);
            if (newUrl.isEmpty())
                continue;
            auto replacement = std::make_shared<Document::Link>();
            replacement->value = link->value;
            replacement->attributes = link->attributes;
            replacement->extensions = link->extensions;
            replacement->url = newUrl;
            replacement->text = title;
            edited->links[i] = std::move(replacement);
        }
        if (edited && newUrl.isEmpty())
            edited->links.removeIf([&oldUrl](const auto &link) { return link && link->url == oldUrl; });
        if (edited)
            point = std::move(edited);
    }
    return save(std::move(document));
}

bool Favorites::editFavorite(int row, const QVariantMap &original, const QString &name,
                             const QString &group, const QString &description,
                             const QString &address)
{
    return editFavoriteAppearance(row, original, name, group, description, address, {});
}

bool Favorites::editFavoriteAppearance(int row, const QVariantMap &original, const QString &name,
                                       const QString &group, const QString &description,
                                       const QString &address, const QVariantMap &appearance)
{
    const auto current = favoriteDetails(row);
    if (!current.value(QStringLiteral("editable")).toBool() || original != current)
        return fail(tr("This favorite is no longer available for editing."));

    const auto title = name.trimmed();
    const auto category = group.trimmed();
    if (title.isEmpty())
        return fail(tr("Enter a name for the favorite."));

    const auto &source = *m_document->points.at(row);
    if ((title != source.name || category != source.type) && contains(*m_document, title, category))
        return fail(tr("This group already contains a favorite with that name."));

    static const QRegularExpression iconName(QStringLiteral("^[a-zA-Z0-9_]{1,128}$"));
    static const QStringList shapes{defaultBackground, QStringLiteral("square"),
                                    QStringLiteral("octagon"), QStringLiteral("comment")};
    const auto icon = appearance.value(iconKey).toString().trimmed();
    const auto background = appearance.value(backgroundKey).toString().trimmed();
    const auto color = appearance.value(colorKey).toString().trimmed();
    if (appearance.contains(iconKey) && !iconName.match(icon).hasMatch())
        return fail(tr("Icon names may contain letters, numbers, and underscores."));
    if (appearance.contains(backgroundKey) && !shapes.contains(background))
        return fail(tr("Choose a supported marker shape."));
    if (appearance.contains(colorKey) && !QColor::fromString(color).isValid())
        return fail(tr("Enter a color such as #e6a530."));

    auto point = copyPoint(source);
    point->name = title;
    point->type = category;
    point->description = description.trimmed();
    setExtension(*point, addressKey, address.trimmed());
    if (appearance.contains(iconKey))
        setExtension(*point, iconKey, icon);
    if (appearance.contains(backgroundKey))
        setExtension(*point, backgroundKey, background);
    if (appearance.contains(colorKey))
        setExtension(*point, colorKey, QColor::fromString(color).name(QColor::HexArgb));
    if (category != source.type) {
        const auto values = source.getValues();
        if (!appearance.contains(iconKey) && values.value(iconKey).toString().isEmpty())
            setExtension(*point, iconKey, current.value(QStringLiteral("defaultIcon")).toString());
        if (!appearance.contains(backgroundKey) && values.value(backgroundKey).toString().isEmpty())
            setExtension(*point, backgroundKey, current.value(QStringLiteral("defaultBackground")).toString());
        if (!appearance.contains(colorKey) && values.value(colorKey).toString().isEmpty())
            setExtension(*point, colorKey, current.value(QStringLiteral("defaultColor")).toString());
        setExtension(*point, QStringLiteral("hidden"), groupVisible(category) ? QString()
                                                                            : QStringLiteral("true"));
    }

    auto document = copyDocument(*m_document);
    document->points[row] = std::move(point);
    return save(std::move(document));
}

bool Favorites::editGroup(const QString &group, const QString &name, const QString &color,
                           bool visible, bool recolorFavorites)
{
    return editGroupAppearance(group, name, color, groupIcon(group), groupBackground(group),
                               visible, recolorFavorites);
}

bool Favorites::editGroupAppearance(const QString &group, const QString &name, const QString &color,
                                     const QString &icon, const QString &background,
                                     bool visible, bool applyToExisting)
{
    const auto category = name.trimmed();
    const auto names = groups();
    const QColor appearance = QColor::fromString(color.trimmed());
    const auto symbol = icon.trimmed();
    const auto shape = background.trimmed();
    static const QRegularExpression iconName(QStringLiteral("^[a-zA-Z0-9_]{1,128}$"));
    static const QStringList shapes{defaultBackground, QStringLiteral("square"),
                                   QStringLiteral("octagon"), QStringLiteral("comment")};
    if (!names.contains(group))
        return fail(tr("The favorites group no longer exists."));
    if (category != group && names.contains(category))
        return fail(tr("A favorites group with that name already exists."));
    if (!appearance.isValid())
        return fail(tr("Enter a color such as #e6a530."));
    if (!symbol.isEmpty() && symbol != groupIcon(group) && !iconName.match(symbol).hasMatch())
        return fail(tr("Icon names may contain letters, numbers, and underscores."));
    if (shape != groupBackground(group) && !shapes.contains(shape))
        return fail(tr("Choose a supported marker shape."));

    const auto previousColor = groupColor(group);
    const auto previousIcon = groupIcon(group);
    const auto previousShape = groupBackground(group);
    const bool visibilityChanged = visible != groupVisible(group);
    auto document = copyDocument(*m_document);
    const auto original = document->pointsGroups.take(group);
    auto updated = original != nullptr ? std::make_shared<Document::PointsGroup>(*original)
                                       : std::make_shared<Document::PointsGroup>();
    updated->name = category;
    updated->color = OsmAnd::ColorARGB(appearance.rgba());
    updated->iconName = symbol;
    updated->backgroundType = shape;
    updated->hidden = !visible;
    updated->points.clear();
    document->pointsGroups.insert(category, updated);

    for (auto &point : document->points) {
        if (point->type != group)
            continue;
        auto edited = copyPoint(*point);
        edited->type = category;
        if (visibilityChanged)
            setExtension(*edited, QStringLiteral("hidden"), visible ? QString() : QStringLiteral("true"));
        const auto values = point->getValues();
        if (applyToExisting)
            setExtension(*edited, colorKey, appearance.name(QColor::HexArgb));
        else if (appearance != previousColor && values.value(colorKey).toString().isEmpty())
            setExtension(*edited, colorKey, previousColor.name(QColor::HexArgb));
        if (applyToExisting && !symbol.isEmpty())
            setExtension(*edited, iconKey, symbol);
        else if (symbol != previousIcon && values.value(iconKey).toString().isEmpty())
            setExtension(*edited, iconKey, previousIcon.isEmpty() ? defaultIcon : previousIcon);
        if (applyToExisting)
            setExtension(*edited, backgroundKey, shape);
        else if (shape != previousShape && values.value(backgroundKey).toString().isEmpty())
            setExtension(*edited, backgroundKey, previousShape);
        point = std::move(edited);
    }
    return category != group ? save(std::move(document), group, category) : save(std::move(document));
}

int Favorites::removableGroupCount(const QString &group) const
{
    return std::count_if(m_document->points.cbegin(), m_document->points.cend(), [&](const auto &point) {
        return point->type == group && editableFavorite(*point);
    });
}

bool Favorites::removeGroup(const QString &group)
{
    if (!groups().contains(group))
        return fail(tr("The favorites group no longer exists."));

    auto document = copyDocument(*m_document);
    const auto removed = document->points.removeIf([&](const auto &point) {
        return point->type == group && editableFavorite(*point);
    });
    const bool hasSpecialPoints = std::any_of(document->points.cbegin(), document->points.cend(),
                                              [&](const auto &point) { return point->type == group; });
    if (!hasSpecialPoints)
        document->pointsGroups.remove(group);
    if (removed == 0 && hasSpecialPoints)
        return fail(tr("This group only contains special places."));
    if (!hasSpecialPoints) {
        auto changes = QJsonDocument::fromJson(QByteArray::fromBase64(
            document->getValues().value(markerGroupJournal).toString().toLatin1())).array();
        changes.append(QJsonArray{group, QJsonValue()});
        document->removeExtension(markerGroupJournal);
        auto extension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
        extension->name = markerGroupJournal;
        extension->value = QString::fromLatin1(QJsonDocument(changes).toJson(QJsonDocument::Compact).toBase64());
        document->addExtension(extension);
    }
    if (!save(std::move(document)))
        return false;
    if (!hasSpecialPoints)
        emit groupRemoved(group);
    return true;
}

bool Favorites::save(std::shared_ptr<Document> document, const QString &renamedGroup, const QString &newGroup)
{
    if (m_loadFailed)
        return fail(tr("Could not read the saved favorites."));
    if (renamedGroup != newGroup) {
        auto changes = QJsonDocument::fromJson(QByteArray::fromBase64(
            document->getValues().value(markerGroupJournal).toString().toLatin1())).array();
        changes.append(QJsonArray{renamedGroup, newGroup});
        document->removeExtension(markerGroupJournal);
        auto extension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
        extension->name = markerGroupJournal;
        extension->value = QString::fromLatin1(QJsonDocument(changes).toJson(QJsonDocument::Compact).toBase64());
        document->addExtension(extension);
    }
    QSet<QString> ids;
    for (auto &point : document->points) {
        auto id = point->getValues().value(markerId).toString();
        if (id.isEmpty() || ids.contains(id)) {
            auto edited = copyPoint(*point);
            id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            setExtension(*edited, markerId, id);
            point = std::move(edited);
        }
        ids.insert(id);
    }
    const QFileInfo target(m_path);
    if (!QDir().mkpath(target.absolutePath()))
        return fail(tr("Could not create the favorites directory."));

    if (!writeGpx(*document, m_path))
        return fail(tr("Could not save favorites."));

    beginResetModel();
    m_document = std::move(document);
    endResetModel();
    clearError();
    if (renamedGroup != newGroup)
        emit groupRenamed(renamedGroup, newGroup);
    emit locationsChanged();
    return true;
}

QList<QPair<QString, QString>> Favorites::markerGroupChanges() const
{
    QList<QPair<QString, QString>> result;
    const auto changes = QJsonDocument::fromJson(QByteArray::fromBase64(
        m_document->getValues().value(markerGroupJournal).toString().toLatin1())).array();
    for (const auto &value : changes) {
        const auto change = value.toArray();
        if (change.size() == 2 && change.at(0).isString()
            && (change.at(1).isString() || change.at(1).isNull()))
            result.append({change.at(0).toString(), change.at(1).isNull() ? QString() : change.at(1).toString()});
    }
    return result;
}

bool Favorites::fail(const QString &message)
{
    if (m_error != message) {
        m_error = message;
        emit errorChanged();
    }
    return false;
}

void Favorites::clearError()
{
    if (m_error.isEmpty())
        return;
    m_error.clear();
    emit errorChanged();
}
