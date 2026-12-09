#pragma once

#include <QDateTime>
#include <QHash>
#include <QStringList>

#include <optional>

namespace OsmAnd { class Amenity; }

struct PoiCondition {
    QString key;
    QString tag;
    QString value;
    bool textFallback = false;

    bool matchesAdditional(QStringView name, QStringView decodedValue) const;
};

struct PoiConditions {
    bool openNow = false;
    bool openAlways = false;
    QHash<QString, QList<PoiCondition>> groups;

    bool matches(const OsmAnd::Amenity &place, const QDateTime &now) const;
    static std::optional<bool> openingStatus(const QString &hours, const QDateTime &now);
};
