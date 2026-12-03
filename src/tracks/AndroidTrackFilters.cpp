#include "AndroidTrackFilters.h"
#include "TrackFilters.h"

#include <QDateTime>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace {
const auto filterType = QStringLiteral("filterType");
const auto valueFrom = QStringLiteral("valueFrom");
const auto valueTo = QStringLiteral("valueTo");
const auto minValue = QStringLiteral("minValue");
const auto maxValue = QStringLiteral("maxValue");
const auto selectedItems = QStringLiteral("selectedItems");
const auto selectedParams = QStringLiteral("selectedParams");
const auto name = QStringLiteral("NAME");
const auto date = QStringLiteral("DATE_CREATION");
const auto folder = QStringLiteral("FOLDER");
const auto activity = QStringLiteral("ACTIVITY");
const auto city = QStringLiteral("CITY");
const auto color = QStringLiteral("COLOR");
const auto width = QStringLiteral("WIDTH");
const auto other = QStringLiteral("OTHER");
const auto visible = QStringLiteral("VISIBLE_ON_MAP");
const auto waypoints = QStringLiteral("WITH_WAYPOINTS");

struct Range {
    QString filter;
    QString minimum;
    QString maximum;
    double multiplier;
    double defaultMaximum;
};

const Range ranges[] = {
    {QStringLiteral("LENGTH"), QStringLiteral("minDistance"), QStringLiteral("maxDistance"), 1, 700000},
    {QStringLiteral("DURATION"), QStringLiteral("minDuration"), QStringLiteral("maxDuration"), 1000, 18000000},
    {QStringLiteral("MAX_ALTITUDE"), QStringLiteral("minAltitude"), QStringLiteral("maxAltitude"), 1, 12000},
    {QStringLiteral("TIME_IN_MOTION"), QStringLiteral("minMovingTime"), QStringLiteral("maxMovingTime"), 1000, 18000000},
    {QStringLiteral("AVERAGE_SPEED"), QStringLiteral("minAverageSpeed"), QStringLiteral("maxAverageSpeed"), 1, 100},
    {QStringLiteral("MAX_SPEED"), QStringLiteral("minMaximumSpeed"), QStringLiteral("maxMaximumSpeed"), 1, 100},
    {QStringLiteral("UPHILL"), QStringLiteral("minUphill"), QStringLiteral("maxUphill"), 1, 12000},
    {QStringLiteral("DOWNHILL"), QStringLiteral("minDownhill"), QStringLiteral("maxDownhill"), 1, 12000},
    {QStringLiteral("AVERAGE_ALTITUDE"), QStringLiteral("minAverageAltitude"), QStringLiteral("maxAverageAltitude"), 1, 12000},
    {QStringLiteral("AVERAGE_SENSOR_SPEED"), "minSensorSpeed", "maxSensorSpeed", 1, 83.33333},
    {QStringLiteral("MAX_SENSOR_SPEED"), "minPeakSensorSpeed", "maxPeakSensorSpeed", 1, 83.33333},
    {QStringLiteral("AVERAGE_SENSOR_HEART_RATE"), "minHeartRate", "maxHeartRate", 1, 220},
    {QStringLiteral("MAX_SENSOR_HEART_RATE"), "minPeakHeartRate", "maxPeakHeartRate", 1, 220},
    {QStringLiteral("AVERAGE_SENSOR_CADENCE"), "minCadence", "maxCadence", 1, 300},
    {QStringLiteral("MAX_SENSOR_CADENCE"), "minPeakCadence", "maxPeakCadence", 1, 300},
    {QStringLiteral("AVERAGE_SENSOR_BICYCLE_POWER"), "minPower", "maxPower", 1, 300},
    {QStringLiteral("MAX_SENSOR_BICYCLE_POWER"), "minPeakPower", "maxPeakPower", 1, 300},
    {QStringLiteral("AVERAGE_SENSOR_TEMPERATURE"), "minTemperature", "maxTemperature", 1, 60},
    {QStringLiteral("MAX_SENSOR_TEMPERATURE"), "minPeakTemperature", "maxPeakTemperature", 1, 60},
};

bool readRange(const QJsonObject &filter, const Range &range, QVariantMap &criteria)
{
    const auto minimum = filter.value(minValue);
    const auto maximum = filter.value(maxValue);
    const auto from = filter.value(valueFrom);
    const auto to = filter.value(valueTo);
    if (!minimum.isDouble() || !maximum.isDouble() || !from.isDouble() || !to.isDouble()
        || minimum.toDouble() > from.toDouble() || from.toDouble() > to.toDouble()
        || to.toDouble() > maximum.toDouble())
        return false;
    if (from != minimum)
        criteria.insert(range.minimum, from.toDouble() / range.multiplier);
    if (to != maximum)
        criteria.insert(range.maximum, to.toDouble() / range.multiplier);
    return true;
}

bool readDates(const QJsonObject &filter, QVariantMap &criteria)
{
    if (!filter.value(valueFrom).isDouble() || !filter.value(valueTo).isDouble())
        return false;
    const double fromValue = filter.value(valueFrom).toDouble();
    const double toValue = filter.value(valueTo).toDouble();
    constexpr double limit = double(qint64{1} << 53);
    if (!std::isfinite(fromValue) || !std::isfinite(toValue)
        || std::trunc(fromValue) != fromValue || std::trunc(toValue) != toValue
        || fromValue < -limit || toValue > limit || fromValue > toValue)
        return false;
    const auto from = qint64(fromValue);
    const auto to = qint64(toValue);
    const auto start = QDateTime::fromMSecsSinceEpoch(from);
    const auto end = QDateTime::fromMSecsSinceEpoch(to);
    if (!start.isValid() || !end.isValid())
        return false;
    const auto firstDay = start.date().toString(Qt::ISODate);
    const auto lastDay = end.date().toString(Qt::ISODate);
    if (firstDay.isEmpty() || lastDay.isEmpty())
        return false;
    if (start != start.date().startOfDay())
        criteria.insert(QStringLiteral("fromMillis"), from);
    else if (start.date() != QDate(1, 1, 1))
        criteria.insert(QStringLiteral("from"), firstDay);
    if (end != end.date().endOfDay())
        criteria.insert(QStringLiteral("toMillis"), to);
    else if (end.date() != QDate(9999, 12, 31))
        criteria.insert(QStringLiteral("to"), lastDay);
    return true;
}
}

std::optional<QVariantMap> AndroidTrackFilters::decode(const QJsonArray &filters)
{
    QVariantMap criteria;
    QSet<QString> seen;
    for (const auto &entry : filters) {
        const auto filter = entry.toObject();
        const auto type = filter.value(filterType).toString();
        if (type.isEmpty() || seen.contains(type))
            return std::nullopt;
        seen.insert(type);
        if (type == name) {
            if (!filter.value(QStringLiteral("value")).isString())
                return std::nullopt;
            criteria.insert(QStringLiteral("name"), filter.value(QStringLiteral("value")).toString());
        } else if (type == date) {
            if (!readDates(filter, criteria))
                return std::nullopt;
        } else if (type == folder || type == activity || type == city || type == color || type == width) {
            auto selected = filter.value(selectedItems);
            if (selected.isUndefined()) {
                // Kotlin's ListTrackFilter accepts every historical serial name
                // for every list filter, not just the corresponding type.
                for (const auto &alias : {"selectedFolders", "selectedCities", "selectedColors", "selectedWidths"}) {
                    selected = filter.value(QLatin1String(alias));
                    if (!selected.isUndefined())
                        break;
                }
            }
            if (!selected.isArray())
                return std::nullopt;
            QStringList paths;
            for (const auto &path : selected.toArray()) {
                if (!path.isString())
                    return std::nullopt;
                paths.append(path.toString());
            }
            if (!paths.isEmpty())
                criteria.insert(type == folder ? QStringLiteral("folders") : type == activity ? QStringLiteral("activities")
                                : type == city ? QStringLiteral("cities") : type == color ? QStringLiteral("colors")
                                : QStringLiteral("widths"), paths);
        } else if (type == other) {
            const auto flags = filter.value(selectedParams);
            if (flags.isUndefined() || flags.isNull()) {
                // Older Android exports stored these fields before selectedParams.
                for (const auto &field : {qMakePair("isVisibleOnMap", "visible"),
                                          qMakePair("hasWaypoints", "waypoints"),
                                          qMakePair("hasVM", "vehicleMetrics")}) {
                    const auto value = filter.value(QLatin1String(field.first));
                    if (!value.isUndefined() && !value.isBool())
                        return std::nullopt;
                    if (value.toBool())
                        criteria.insert(QLatin1String(field.second), true);
                }
            } else {
                if (!flags.isArray())
                    return std::nullopt;
                for (const auto &flag : flags.toArray()) {
                    if (flag.toString() == visible)
                        criteria.insert(QStringLiteral("visible"), true);
                    else if (flag.toString() == waypoints)
                        criteria.insert(QStringLiteral("waypoints"), true);
                    else if (flag.toString() == u"HAS_VEHICLE_METRICS")
                        criteria.insert(QStringLiteral("vehicleMetrics"), true);
                    else
                        return std::nullopt;
                }
            }
        } else {
            const auto range = std::find_if(std::begin(ranges), std::end(ranges), [&type](const Range &range) {
                return range.filter == type;
            });
            if (range == std::end(ranges) || !readRange(filter, *range, criteria))
                return std::nullopt;
        }
    }
    return TrackFilters::normalize(criteria);
}

QJsonArray AndroidTrackFilters::encode(const QVariantMap &criteria)
{
    QJsonArray filters;
    const auto text = criteria.value(QStringLiteral("name")).toString();
    if (!text.isEmpty())
        filters.append(QJsonObject{{filterType, name}, {QStringLiteral("value"), text}});
    if (criteria.contains(QStringLiteral("folder")) || criteria.contains(QStringLiteral("folders"))) {
        const auto paths = criteria.contains(QStringLiteral("folder"))
            ? QStringList{criteria.value(QStringLiteral("folder")).toString()}
            : criteria.value(QStringLiteral("folders")).toStringList();
        QJsonArray selected;
        for (const auto &path : paths)
            selected.append(path);
        filters.append(QJsonObject{{filterType, folder},
            {selectedItems, selected},
            {QStringLiteral("isSelectAllItemsSelected"), false}});
    }
    for (const auto &entry : {qMakePair(QStringLiteral("activities"), activity),
                              qMakePair(QStringLiteral("cities"), city), qMakePair(QStringLiteral("colors"), color),
                              qMakePair(QStringLiteral("widths"), width)}) {
        if (!criteria.contains(entry.first))
            continue;
        QJsonArray selected;
        for (const auto &item : criteria.value(entry.first).toStringList())
            selected.append(item);
        filters.append(QJsonObject{{filterType, entry.second}, {selectedItems, selected},
                                   {QStringLiteral("isSelectAllItemsSelected"), false}});
    }
    const auto firstDay = QDate::fromString(criteria.value(QStringLiteral("from")).toString(), Qt::ISODate);
    const auto lastDay = QDate::fromString(criteria.value(QStringLiteral("to")).toString(), Qt::ISODate);
    if (firstDay.isValid() || lastDay.isValid() || criteria.contains(QStringLiteral("fromMillis"))
        || criteria.contains(QStringLiteral("toMillis"))) {
        filters.append(QJsonObject{{filterType, date},
            {valueFrom, criteria.contains(QStringLiteral("fromMillis")) ? criteria.value(QStringLiteral("fromMillis")).toLongLong()
                : (firstDay.isValid() ? firstDay : QDate(1, 1, 1)).startOfDay().toMSecsSinceEpoch()},
            {valueTo, criteria.contains(QStringLiteral("toMillis")) ? criteria.value(QStringLiteral("toMillis")).toLongLong()
                : (lastDay.isValid() ? lastDay : QDate(9999, 12, 31)).endOfDay().toMSecsSinceEpoch()}});
    }
    for (const auto &range : ranges) {
        const bool hasMinimum = criteria.contains(range.minimum);
        const bool hasMaximum = criteria.contains(range.maximum);
        if (!hasMinimum && !hasMaximum)
            continue;
        const auto scaled = [&criteria, &range](const QString &key) {
            const auto value = criteria.value(key).toDouble() * range.multiplier;
            if (range.multiplier == 1)
                return value;
            // Android's duration filter is an integer number of milliseconds.
            constexpr auto limit = double(qint64{1} << 53);
            return std::round(std::min(value, limit));
        };
        const double lower = hasMinimum ? scaled(range.minimum) : 0;
        const double upper = hasMaximum ? scaled(range.maximum) : range.defaultMaximum;
        const double minimum = hasMinimum ? std::min(lower - 1, 0.0) : std::min(upper - 1, 0.0);
        const double maximum = std::max(range.defaultMaximum, std::max(lower, upper) + 1);
        filters.append(QJsonObject{{filterType, range.filter}, {minValue, minimum}, {maxValue, maximum},
            {valueFrom, hasMinimum ? lower : minimum}, {valueTo, hasMaximum ? upper : maximum}});
    }
    QJsonArray flags;
    if (criteria.value(QStringLiteral("visible")).toBool())
        flags.append(visible);
    if (criteria.value(QStringLiteral("waypoints")).toBool())
        flags.append(waypoints);
    if (criteria.value(QStringLiteral("vehicleMetrics")).toBool())
        flags.append(QStringLiteral("HAS_VEHICLE_METRICS"));
    if (!flags.isEmpty())
        filters.append(QJsonObject{{filterType, other}, {selectedParams, flags}});
    return filters;
}
