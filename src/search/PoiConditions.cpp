#include <OsmAndCore/QtExtensions.h>

#include "PoiConditions.h"

#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/Data/ObfPoiSectionInfo.h>
#include <openingHoursParser.h>

#include <algorithm>
#include <ctime>

std::optional<bool> PoiConditions::openingStatus(const QString &hours, const QDateTime &now)
{
    if (!now.isValid())
        return std::nullopt;
    const auto schedule = OpeningHoursParser::parseOpenedHours(hours.toStdString());
    if (!schedule)
        return std::nullopt;

    const auto date = now.date();
    const auto time = now.time();
    std::tm local{};
    local.tm_year = date.year() - 1900;
    local.tm_mon = date.month() - 1;
    local.tm_mday = date.day();
    local.tm_wday = date.dayOfWeek() % 7;
    local.tm_yday = date.dayOfYear() - 1;
    local.tm_hour = time.hour();
    local.tm_min = time.minute();
    local.tm_sec = time.second();
    local.tm_isdst = now.isDaylightTime();
    return schedule->isOpenedForTime(local);
}

bool PoiConditions::matches(const OsmAnd::Amenity &place, const QDateTime &now) const
{
    if (openNow || openAlways) {
        const auto hours = place.getDecodedValue(QStringLiteral("opening_hours"));
        if (openAlways && hours.compare(QLatin1String("24/7"), Qt::CaseInsensitive) != 0
                       && hours.compare(QLatin1String("Mo-Su 00:00-24:00"), Qt::CaseInsensitive) != 0)
            return false;
        if (openNow && !openingStatus(hours, now).value_or(false))
            return false;
    }

    if (groups.isEmpty())
        return true;
    // OBF can store an additional as a type key or as a tag with a semicolon-separated value.
    QMultiHash<QString, QString> tags;
    if (place.decodedValuesOverride.isEmpty()) {
        for (const auto &entry : place.getDecodedValues()) {
            if (entry.declaration)
                tags.insert(entry.declaration->tagName, entry.value);
        }
    } else {
        for (auto entry = place.decodedValuesOverride.cbegin(); entry != place.decodedValuesOverride.cend(); ++entry)
            tags.insert(entry.key(), entry.value());
    }
    const auto matchesValue = [&](const PoiCondition &condition) {
        if (condition.key != condition.tag && tags.contains(condition.key))
            return true;
        const auto entries = tags.values(condition.tag);
        return std::any_of(entries.cbegin(), entries.cend(), [&](const QString &entry) {
            const auto values = QStringView(entry).split(u';');
            return std::any_of(values.cbegin(), values.cend(), [&](QStringView value) {
                return value.trimmed().compare(condition.value, Qt::CaseInsensitive) == 0;
            });
        });
    };
    return std::all_of(groups.cbegin(), groups.cend(), [&](const QList<PoiCondition> &group) {
        return std::any_of(group.cbegin(), group.cend(), matchesValue);
    });
}
