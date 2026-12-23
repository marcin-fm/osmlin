#include <OsmAndCore/QtExtensions.h>

#include "FavoriteGroups.h"
#include "FavoriteGpx.h"
#include "Favorites.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

#include <algorithm>

namespace {
using namespace FavoriteGpx;
const QColor defaultColor(0xe6, 0xa5, 0x30);
const auto defaultIcon = QStringLiteral("special_star");
const auto defaultBackground = QStringLiteral("circle");
const auto markerGroupJournal = QStringLiteral("osmlin_marker_group_journal");
const auto colorKey = QStringLiteral("color");
const auto iconKey = QStringLiteral("icon");
const auto backgroundKey = QStringLiteral("background");
const QRegularExpression iconName(QStringLiteral("^[a-zA-Z0-9_]{1,128}$"));
const QStringList shapes{defaultBackground, QStringLiteral("square"),
                         QStringLiteral("octagon"), QStringLiteral("comment")};

FavoriteGroups::Change failure(const QString &message)
{
    FavoriteGroups::Change change;
    change.error = message;
    return change;
}
}

QStringList FavoriteGroups::names(const Document &document)
{
    auto names = document.pointsGroups.keys();
    for (const auto &point : document.points) {
        if (!names.contains(point->type))
            names.append(point->type);
    }
    names.sort(Qt::CaseInsensitive);
    return names;
}

QColor FavoriteGroups::color(const Document &document, const QString &group)
{
    const auto entry = document.pointsGroups.value(group);
    return entry != nullptr && entry->color != OsmAnd::ColorARGB()
        ? QColor::fromRgba(entry->color.argb) : defaultColor;
}

QString FavoriteGroups::icon(const Document &document, const QString &group)
{
    const auto entry = document.pointsGroups.value(group);
    return entry != nullptr ? entry->iconName : QString();
}

QString FavoriteGroups::background(const Document &document, const QString &group)
{
    const auto entry = document.pointsGroups.value(group);
    return entry != nullptr && !entry->backgroundType.isEmpty() ? entry->backgroundType : defaultBackground;
}

bool FavoriteGroups::visible(const Document &document, const QString &group)
{
    const auto entry = document.pointsGroups.value(group);
    return entry == nullptr || !entry->hidden;
}

FavoriteGroups::Change FavoriteGroups::edit(const Document &source, const QString &group,
                                            const QString &name, const QString &color,
                                            const QString &icon, const QString &background,
                                            bool visible, bool applyToExisting)
{
    const auto category = name.trimmed();
    const auto groupNames = names(source);
    const QColor appearance = QColor::fromString(color.trimmed());
    const auto symbol = icon.trimmed();
    const auto shape = background.trimmed();
    if (!groupNames.contains(group))
        return failure(Favorites::tr("The favorites group no longer exists."));
    if (category != group && groupNames.contains(category))
        return failure(Favorites::tr("A favorites group with that name already exists."));
    if (!appearance.isValid())
        return failure(Favorites::tr("Enter a color such as #e6a530."));
    if (!symbol.isEmpty() && symbol != FavoriteGroups::icon(source, group) && !iconName.match(symbol).hasMatch())
        return failure(Favorites::tr("Icon names may contain letters, numbers, and underscores."));
    if (shape != FavoriteGroups::background(source, group) && !shapes.contains(shape))
        return failure(Favorites::tr("Choose a supported marker shape."));

    const auto previousColor = FavoriteGroups::color(source, group);
    const auto previousIcon = FavoriteGroups::icon(source, group);
    const auto previousShape = FavoriteGroups::background(source, group);
    const bool visibilityChanged = visible != FavoriteGroups::visible(source, group);
    auto document = copyDocument(source);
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
    return {std::move(document), {}, group, category};
}

int FavoriteGroups::removableCount(const Document &document, const QString &group)
{
    return std::count_if(document.points.cbegin(), document.points.cend(), [&](const auto &point) {
        return point->type == group && editableFavorite(*point);
    });
}

QList<QPair<QString, QString>> FavoriteGroups::changes(const Document &document)
{
    QList<QPair<QString, QString>> result;
    const auto changes = QJsonDocument::fromJson(QByteArray::fromBase64(
        document.getValues().value(markerGroupJournal).toString().toLatin1())).array();
    for (const auto &value : changes) {
        const auto change = value.toArray();
        if (change.size() == 2 && change.at(0).isString()
            && (change.at(1).isString() || change.at(1).isNull()))
            result.append(QPair<QString, QString>{change.at(0).toString(),
                change.at(1).isNull() ? QString() : change.at(1).toString()});
    }
    return result;
}

void FavoriteGroups::recordChange(Document &document, const QString &oldName,
                                  const std::optional<QString> &newName)
{
    auto changes = QJsonDocument::fromJson(QByteArray::fromBase64(
        document.getValues().value(markerGroupJournal).toString().toLatin1())).array();
    changes.append(QJsonArray{oldName, newName ? QJsonValue(*newName) : QJsonValue()});
    document.removeExtension(markerGroupJournal);
    auto extension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
    extension->name = markerGroupJournal;
    extension->value = QString::fromLatin1(QJsonDocument(changes).toJson(QJsonDocument::Compact).toBase64());
    document.addExtension(extension);
}

FavoriteGroups::Change FavoriteGroups::remove(const Document &source, const QString &group)
{
    if (!names(source).contains(group))
        return failure(Favorites::tr("The favorites group no longer exists."));

    auto document = copyDocument(source);
    const auto removed = document->points.removeIf([&](const auto &point) {
        return point->type == group && editableFavorite(*point);
    });
    const bool hasSpecialPoints = std::any_of(document->points.cbegin(), document->points.cend(),
                                              [&](const auto &point) { return point->type == group; });
    if (!hasSpecialPoints)
        document->pointsGroups.remove(group);
    if (removed == 0 && hasSpecialPoints)
        return failure(Favorites::tr("This group only contains special places."));
    if (!hasSpecialPoints)
        recordChange(*document, group, std::nullopt);
    return {std::move(document), {}, {}, {}, !hasSpecialPoints};
}
