#include <OsmAndCore/QtExtensions.h>

#include "PoiConditions.h"

#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/Data/ObfPoiSectionInfo.h>
#include <openingHoursParser.h>

#include <algorithm>
#include <ctime>

bool PoiCondition::matchesAdditional(QStringView name, QStringView decodedValue) const
{
    // Android first checks for the exact decoded additional key.
    if (name == key)
        return true;
    if (!textFallback || name != tag)
        return false;
    const auto values = decodedValue.split(u';');
    return std::any_of(values.cbegin(), values.cend(), [&](QStringView entry) {
        return entry.trimmed().compare(value, Qt::CaseInsensitive) == 0;
    });
}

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
    const auto entries = place.getDecodedValues();
    const auto matchesValue = [&](const PoiCondition &condition) {
        return std::any_of(entries.cbegin(), entries.cend(), [&](const auto &entry) {
            return entry.declaration && condition.matchesAdditional(entry.declaration->name, entry.value);
        });
    };
    return std::all_of(groups.cbegin(), groups.cend(), [&](const QList<PoiCondition> &group) {
        return std::any_of(group.cbegin(), group.cend(), matchesValue);
    });
}
