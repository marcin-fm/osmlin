#pragma once

#include <QCoreApplication>
#include <QString>

// Category names from Android OsmAnd res/values*/phrases.xml (poi_<key>).
// This registry is deliberately separate from the top-visible filter catalog.
inline QString historyPoiCategoryTitle(QString key)
{
    struct Name { const char *key; const char *source; };
    static constexpr Name names[] = {
        {"shop", "Store"}, {"emergency", "Emergency"}, {"transportation", "Transportation"},
        {"man_made", "Man made"}, {"education", "Education"}, {"administrative", "Administrative"},
        {"healthcare", "Healthcare"}, {"office", "Office"}, {"sport", "Sport"},
        {"tourism", "Tourism"}, {"entertainment", "Leisure"}, {"sustenance", "Food"},
        {"service", "Service"}, {"finance", "Finance"}, {"natural", "Natural"},
        {"hazard", "Hazard"}, {"seamark", "Nautical"}, {"military", "Military"},
        {"osmwiki", "Popular places (Wikipedia)"}, {"user_defined_other", "User defined"},
        {"xmas", "Christmas"}
    };
    for (const auto &name : names) {
        if (key == QLatin1String(name.key))
            return QCoreApplication::translate("HistoryPoiCategory", name.source);
    }
    // MapPoiTypes.getBasePoiName: strip Android prefixes and humanize unknown keys.
    for (const auto prefix : {QStringLiteral("osmand_"), QStringLiteral("amenity_")})
        if (key.startsWith(prefix))
            key.remove(0, prefix.size());
    key.replace(QLatin1Char('_'), QLatin1Char(' '));
    if (key.size() > 1) {
        key = key.toLower();
        key.front() = key.front().toUpper();
    }
    return key;
}
