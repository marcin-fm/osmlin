#include "TrackFilters.h"

#include <QDateTime>
#include <cmath>
#include <initializer_list>

namespace {
const auto nameKey = QStringLiteral("name");
const auto folderKey = QStringLiteral("folder");
const auto foldersKey = QStringLiteral("folders");
const auto visibleKey = QStringLiteral("visible");
const auto waypointsKey = QStringLiteral("waypoints");
const auto fromKey = QStringLiteral("from");
const auto toKey = QStringLiteral("to");
const auto fromMillisKey = QStringLiteral("fromMillis");
const auto toMillisKey = QStringLiteral("toMillis");

struct Range {
    QString minimum;
    QString maximum;
    bool signedValues = false;
};

const Range distance{QStringLiteral("minDistance"), QStringLiteral("maxDistance")};
const Range duration{QStringLiteral("minDuration"), QStringLiteral("maxDuration")};
const Range altitude{QStringLiteral("minAltitude"), QStringLiteral("maxAltitude"), true};
const Range movingTime{QStringLiteral("minMovingTime"), QStringLiteral("maxMovingTime")};
const Range averageSpeed{QStringLiteral("minAverageSpeed"), QStringLiteral("maxAverageSpeed")};
const Range maximumSpeed{QStringLiteral("minMaximumSpeed"), QStringLiteral("maxMaximumSpeed")};
const Range uphill{QStringLiteral("minUphill"), QStringLiteral("maxUphill")};
const Range downhill{QStringLiteral("minDownhill"), QStringLiteral("maxDownhill")};
const Range averageAltitude{QStringLiteral("minAverageAltitude"), QStringLiteral("maxAverageAltitude"), true};
const Range avgSensorSpeed{"minSensorSpeed", "maxSensorSpeed"};
const Range peakSensorSpeed{"minPeakSensorSpeed", "maxPeakSensorSpeed"};
const Range avgHeartRate{"minHeartRate", "maxHeartRate"};
const Range peakHeartRate{"minPeakHeartRate", "maxPeakHeartRate"};
const Range avgCadence{"minCadence", "maxCadence"};
const Range peakCadence{"minPeakCadence", "maxPeakCadence"};
const Range avgPower{"minPower", "maxPower"};
const Range peakPower{"minPeakPower", "maxPeakPower"};
const Range avgTemperature{"minTemperature", "maxTemperature", true};
const Range peakTemperature{"minPeakTemperature", "maxPeakTemperature", true};

struct Metric { const Range *range; const char *key; double missing = 0; };
const Metric metrics[] = {
    {&movingTime, "movingTime"}, {&averageSpeed, "averageSpeed", -1},
    {&maximumSpeed, "maximumSpeed"}, {&uphill, "uphill"}, {&downhill, "downhill"},
    {&averageAltitude, "averageAltitude"},
    {&avgSensorSpeed, "avgSensorSpeed", -1}, {&peakSensorSpeed, "maxSensorSpeed"},
    {&avgHeartRate, "avgHeartRate", -1}, {&peakHeartRate, "maxHeartRate"},
    {&avgCadence, "avgCadence", -1}, {&peakCadence, "maxCadence"},
    {&avgPower, "avgPower", -1}, {&peakPower, "maxPower"},
    {&avgTemperature, "avgTemperature", -1}, {&peakTemperature, "maxTemperature"}
};

bool validFolder(const QString &folder)
{
    if (folder.isEmpty())
        return true;
    for (const auto &part : folder.split(u'/')) {
        if (part.isEmpty() || part.startsWith(u'.') || part.contains(u'\\') || part.contains(u'\0'))
            return false;
    }
    return true;
}

bool storeRange(const QVariantMap &input, QVariantMap &output, const Range &range)
{
    for (const auto &key : {range.minimum, range.maximum}) {
        const auto value = input.value(key);
        if (!value.isValid() || value.isNull() || value.toString().trimmed().isEmpty())
            continue;
        bool converted = false;
        const double number = value.toDouble(&converted);
        if (!converted || !std::isfinite(number) || (!range.signedValues && number < 0))
            return false;
        output.insert(key, number);
    }
    return !output.contains(range.minimum) || !output.contains(range.maximum)
        || output.value(range.minimum).toDouble() <= output.value(range.maximum).toDouble();
}

bool inRange(const QVariantMap &criteria, double value, const Range &range)
{
    const auto minimum = criteria.value(range.minimum);
    const auto maximum = criteria.value(range.maximum);
    if (!minimum.isValid() && !maximum.isValid())
        return true;
    return std::isfinite(value)
        && (!minimum.isValid() || value >= minimum.toDouble())
        && (!maximum.isValid() || value <= maximum.toDouble());
}

QDate readDate(const QVariantMap &criteria, const QString &key)
{
    return QDate::fromString(criteria.value(key).toString(), Qt::ISODate);
}
}

std::optional<QVariantMap> TrackFilters::normalize(const QVariantMap &criteria)
{
    QVariantMap normalized;
    const auto name = criteria.value(nameKey).toString().trimmed();
    if (!name.isEmpty())
        normalized.insert(nameKey, name);

    if (criteria.contains(folderKey)) {
        const auto folder = criteria.value(folderKey).toString();
        if (!validFolder(folder))
            return std::nullopt;
        normalized.insert(folderKey, folder);
    }
    if (criteria.contains(foldersKey)) {
        if (criteria.contains(folderKey))
            return std::nullopt;
        const auto values = criteria.value(foldersKey).toStringList();
        if (values.isEmpty())
            return std::nullopt;
        QStringList folders;
        for (const auto &folder : values) {
            if (!validFolder(folder))
                return std::nullopt;
            if (!folders.contains(folder))
                folders.append(folder);
        }
        if (folders.size() == 1)
            normalized.insert(folderKey, folders.first());
        else
            normalized.insert(foldersKey, folders);
    }
    for (const auto &listKey : {QStringLiteral("activities"), QStringLiteral("cities"),
                                QStringLiteral("colors"), QStringLiteral("widths")}) {
        if (!criteria.contains(listKey))
            continue;
        const auto activities = criteria.value(listKey).toStringList();
        if (activities.isEmpty())
            return std::nullopt;
        QStringList unique;
        for (const auto &activity : activities) {
            if (activity.contains(u';') || activity.contains(u'\0'))
                return std::nullopt;
            if (!unique.contains(activity))
                unique.append(activity);
        }
        normalized.insert(listKey, unique);
    }
    for (const auto &key : {visibleKey, waypointsKey, QStringLiteral("vehicleMetrics")}) {
        if (criteria.value(key).toBool())
            normalized.insert(key, true);
    }

    for (const auto &key : {fromKey, toKey}) {
        const auto text = criteria.value(key).toString().trimmed();
        if (text.isEmpty())
            continue;
        const auto date = QDate::fromString(text, Qt::ISODate);
        if (!date.isValid() || date.toString(Qt::ISODate) != text)
            return std::nullopt;
        normalized.insert(key, text);
    }
    for (const auto &pair : {qMakePair(fromMillisKey, fromKey), qMakePair(toMillisKey, toKey)}) {
        if (!criteria.contains(pair.first))
            continue;
        if (normalized.contains(pair.second))
            return std::nullopt;
        bool ok = false;
        const double value = criteria.value(pair.first).toDouble(&ok);
        constexpr double limit = double(qint64{1} << 53);
        if (!ok || !std::isfinite(value) || std::trunc(value) != value || value < -limit || value > limit)
            return std::nullopt;
        normalized.insert(pair.first, qint64(value));
    }
    const auto from = readDate(normalized, fromKey);
    const auto to = readDate(normalized, toKey);
    if ((from.isValid() && to.isValid() && from > to)
        || (normalized.contains(fromMillisKey) && normalized.contains(toMillisKey)
            && normalized.value(fromMillisKey).toLongLong() > normalized.value(toMillisKey).toLongLong())
        || (from.isValid() && normalized.contains(toMillisKey)
            && from.startOfDay().toMSecsSinceEpoch() > normalized.value(toMillisKey).toLongLong())
        || (to.isValid() && normalized.contains(fromMillisKey)
            && to.endOfDay().toMSecsSinceEpoch() < normalized.value(fromMillisKey).toLongLong())
        || !storeRange(criteria, normalized, distance)
        || !storeRange(criteria, normalized, duration)
        || !storeRange(criteria, normalized, altitude)) {
        return std::nullopt;
    }
    for (const auto &metric : metrics)
        if (!storeRange(criteria, normalized, *metric.range))
            return std::nullopt;
    return normalized;
}

bool TrackFilters::matches(const QVariantMap &criteria, const Track &track)
{
    if ((criteria.value(visibleKey).toBool() && !track.visible)
        || (criteria.value(waypointsKey).toBool() && !track.hasWaypoints)
        || !track.name.contains(criteria.value(nameKey).toString(), Qt::CaseInsensitive)) {
        return false;
    }
    if (criteria.contains(QStringLiteral("activities"))
        && !criteria.value(QStringLiteral("activities")).toStringList().contains(track.activity))
        return false;
    for (const auto &entry : {qMakePair(QStringLiteral("cities"), track.city),
                              qMakePair(QStringLiteral("colors"), track.color),
                              qMakePair(QStringLiteral("widths"), track.width)}) {
        if (criteria.contains(entry.first)
            && ((entry.first == QStringLiteral("cities") && !track.cityKnown)
                || !criteria.value(entry.first).toStringList().contains(entry.second)))
            return false;
    }
    if (criteria.value(QStringLiteral("vehicleMetrics")).toBool() && !track.hasVehicleMetrics)
        return false;
    if (criteria.contains(folderKey) || criteria.contains(foldersKey)) {
        const auto folders = criteria.contains(folderKey)
            ? QStringList{criteria.value(folderKey).toString()} : criteria.value(foldersKey).toStringList();
        const auto directory = track.fileName.contains(u'/')
            ? track.fileName.left(track.fileName.lastIndexOf(u'/')) : QString();
        bool accepted = false;
        for (const auto &folder : folders)
            accepted |= folder.isEmpty() || directory.startsWith(folder);
        if (!accepted)
            return false;
    }
    const auto from = readDate(criteria, fromKey);
    const auto to = readDate(criteria, toKey);
    if ((from.isValid() && (!track.date.isValid() || track.date < from))
        || (to.isValid() && (!track.date.isValid() || track.date > to))) {
        return false;
    }
    if ((criteria.contains(fromMillisKey) || criteria.contains(toMillisKey))
        && (!track.hasCreationTime
            || (criteria.contains(fromMillisKey) && track.creationTime < criteria.value(fromMillisKey).toLongLong())
            || (criteria.contains(toMillisKey) && track.creationTime > criteria.value(toMillisKey).toLongLong())))
        return false;
    for (const auto &metric : metrics) {
        const auto value = track.metrics.value(QLatin1String(metric.key));
        // GpxTrackAnalysis uses -1 for an unavailable average speed/sensor
        // reading, while its absent maxima and other aggregates default to 0.
        if (!inRange(criteria, value.isValid() ? value.toDouble() : metric.missing, *metric.range)) {
            return false;
        }
    }
    return inRange(criteria, track.distance, distance)
        && inRange(criteria, track.duration, duration)
        && inRange(criteria, track.hasMaximumAltitude ? track.maximumAltitude : -100.0, altitude);
}
