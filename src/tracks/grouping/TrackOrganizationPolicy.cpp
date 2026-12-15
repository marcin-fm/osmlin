#include "../TrackOrganization.h"

#include <QCoreApplication>

#include <cmath>

namespace {
constexpr TrackOrganization::Range ranges[] = {
    {"LENGTH", "distance", QT_TRANSLATE_NOOP("TrackOrganization", "Length"), "km", .001, 50.5},
    {"DURATION", "duration", QT_TRANSLATE_NOOP("TrackOrganization", "Duration"), "min", 1.0 / 60000, 30.5},
    {"MAX_ALTITUDE", "maxElevation", QT_TRANSLATE_NOOP("TrackOrganization", "Maximum altitude"), "m", 1, 500.5},
    {"TIME_IN_MOTION", "movingMillis", QT_TRANSLATE_NOOP("TrackOrganization", "Moving time"), "min", 1.0 / 60000, 30.5},
    {"MAX_SPEED", "maxSpeed", QT_TRANSLATE_NOOP("TrackOrganization", "Maximum speed"), "km/h", 3.6, 25.5},
    {"AVG_SPEED", "avgSpeed", QT_TRANSLATE_NOOP("TrackOrganization", "Average speed"), "km/h", 3.6, 25.5},
    {"AVG_ALTITUDE", "avgElevation", QT_TRANSLATE_NOOP("TrackOrganization", "Average altitude"), "m", 1, 500.5},
    {"UPHILL", "elevationGain", QT_TRANSLATE_NOOP("TrackOrganization", "Uphill"), "m", 1, 500.5},
    {"DOWNHILL", "elevationLoss", QT_TRANSLATE_NOOP("TrackOrganization", "Downhill"), "m", 1, 500.5},
    {"SENSOR_SPEED_MAX", "maxSensorSpeed", QT_TRANSLATE_NOOP("TrackOrganization", "Maximum sensor speed"), "km/h", 3.6, 25.5},
    {"SENSOR_SPEED_AVG", "avgSensorSpeed", QT_TRANSLATE_NOOP("TrackOrganization", "Average sensor speed"), "km/h", 3.6, 25.5},
    {"HEART_RATE_MAX", "maxHeartRate", QT_TRANSLATE_NOOP("TrackOrganization", "Maximum heart rate"), "bpm", 1, 10.5},
    {"HEART_RATE_AVG", "avgHeartRate", QT_TRANSLATE_NOOP("TrackOrganization", "Average heart rate"), "bpm", 1, 10.5},
    {"CADENCE_MAX", "maxCadence", QT_TRANSLATE_NOOP("TrackOrganization", "Maximum cadence"), "rpm", 1, 15},
    {"CADENCE_AVG", "avgCadence", QT_TRANSLATE_NOOP("TrackOrganization", "Average cadence"), "rpm", 1, 15},
    {"POWER_MAX", "maxPower", QT_TRANSLATE_NOOP("TrackOrganization", "Maximum power"), "W", 1, 55},
    {"POWER_AVG", "avgPower", QT_TRANSLATE_NOOP("TrackOrganization", "Average power"), "W", 1, 55},
    {"TEMP_MAX", "maxTemperature", QT_TRANSLATE_NOOP("TrackOrganization", "Maximum temperature"), "°C", 1, 5.5},
    {"TEMP_AVG", "avgTemperature", QT_TRANSLATE_NOOP("TrackOrganization", "Average temperature"), "°C", 1, 5.5},
};

}

const TrackOrganization::Range *TrackOrganization::range(const QString &type)
{
    for (const auto &range : ranges) {
        if (type == QLatin1StringView(range.type))
            return &range;
    }
    return nullptr;
}

QString TrackOrganization::unitLabel(const Range &range)
{
    return QCoreApplication::translate("TrackOrganization", range.unit);
}

QVariantList TrackOrganization::options()
{
    QVariantList result;
    const auto append = [&result](const char *type, const char *label, double scale = 0,
                                  double size = 0, const QString &unit = {}) {
        result.append(QVariantMap{
            {"type", QString::fromLatin1(type)},
            {"label", QCoreApplication::translate("TrackOrganization", label)},
            {"scale", scale}, {"size", size}, {"unit", unit}});
    };
    append("", QT_TRANSLATE_NOOP("TrackOrganization", "None"));
    append("ACTIVITY", QT_TRANSLATE_NOOP("TrackOrganization", "Activity"));
    append("YEAR_OF_CREATION", QT_TRANSLATE_NOOP("TrackOrganization", "Year of creation"));
    append("MONTH_AND_YEAR", QT_TRANSLATE_NOOP("TrackOrganization", "Month and year"));
    append("NEAREST_CITY", QT_TRANSLATE_NOOP("TrackOrganization", "Nearest city"));
    for (const auto &range : ranges)
        append(range.type, range.label, range.displayScale, range.defaultStep, unitLabel(range));
    return result;
}

bool TrackOrganization::isSupported(const QJsonObject &parameters)
{
    const auto type = parameters.value(QStringLiteral("type")).toString();
    if (type == u"ACTIVITY" || type == u"YEAR_OF_CREATION" || type == u"MONTH_AND_YEAR"
        || type == u"NEAREST_CITY")
        return true;
    if (!range(type))
        return false;
    const auto step = parameters.value(QStringLiteral("stepSize")).toDouble();
    return std::isfinite(step) && step > 0;
}
