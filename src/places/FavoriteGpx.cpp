#include <OsmAndCore/QtExtensions.h>

#include "FavoriteGpx.h"

namespace FavoriteGpx {

bool editableFavorite(const Document::WptPt &point)
{
    const auto declared = point.getValues().value(QStringLiteral("point_type")).toString();
    const auto special = [&](const QString &type) {
        return declared.compare(type, Qt::CaseInsensitive) == 0
            || (declared.isEmpty() && point.type == QStringLiteral("personal")
                && point.name.compare(type, Qt::CaseInsensitive) == 0);
    };
    return !special(QStringLiteral("parking"))
        && !special(QStringLiteral("home"))
        && !special(QStringLiteral("work"));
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
