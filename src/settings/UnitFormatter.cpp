#include "UnitFormatter.h"

#include <QLocale>

#include <algorithm>
#include <cmath>

namespace {
constexpr double metersPerMile = 1609.344;
constexpr double metersPerNauticalMile = 1852;
constexpr double feetPerMeter = 1 / 0.3048;
constexpr double yardsPerMeter = 1 / 0.9144;

QString number(double value, int decimals = 0)
{
    QLocale locale;
    if (std::abs(value) < 10000)
        locale.setNumberOptions(locale.numberOptions() | QLocale::OmitGroupSeparator);
    return locale.toString(value, 'f', decimals);
}

QString withUnit(const QString &value, const QString &unit)
{
    return UnitFormatter::tr("%1 %2").arg(value, unit);
}

struct SpeedScale {
    double multiplier;
    QString label;
    double decimalBelow;
};

SpeedScale speedScale(UnitFormatter::SpeedUnit unit)
{
    switch (unit) {
    case UnitFormatter::MilesPerHour:
    case UnitFormatter::MinutesPerMile:
        return {3600 / metersPerMile, UnitFormatter::tr("mph"), 20};
    case UnitFormatter::Knots:
        return {3600 / metersPerNauticalMile, UnitFormatter::tr("kn"), 20};
    case UnitFormatter::MetersPerSecond:
        return {1, UnitFormatter::tr("m/s"), 10};
    default:
        return {3.6, UnitFormatter::tr("km/h"), 20};
    }
}
}

// OsmAndFormatter.getFormattedDistanceValue, using the default display precision.
QString UnitFormatter::distance(double meters, DistanceUnit unit)
{
    if (!std::isfinite(meters) || meters < 0)
        return {};
    const bool nautical = unit == NauticalMeters || unit == NauticalFeet;
    const bool miles = unit == MilesFeet || unit == MilesMeters || unit == MilesYards;
    const double largeScale = nautical ? metersPerNauticalMile : miles ? metersPerMile : 1000;
    const auto largeUnit = nautical ? tr("nm") : miles ? tr("mi") : tr("km");
    const double largeValue = meters / largeScale;
    const double threshold = nautical ? 0.99 : miles ? 0.249 : 0.999;
    if (largeValue > threshold) {
        const int precision = largeValue >= 100 ? 0 : largeValue > 9.99 ? 1 : 2;
        return withUnit(number(largeValue, precision), largeUnit);
    }
    if (unit == MilesFeet || unit == NauticalFeet)
        return withUnit(number(meters * feetPerMeter), tr("ft"));
    if (unit == MilesYards)
        return withUnit(number(meters * yardsPerMeter), tr("yd"));
    return withUnit(number(meters), tr("m"));
}

double UnitFormatter::roundedDistance(double meters, DistanceUnit unit)
{
    if (!std::isfinite(meters) || meters < 0)
        return 0;
    const bool nautical = unit == NauticalMeters || unit == NauticalFeet;
    const bool miles = unit == MilesFeet || unit == MilesMeters || unit == MilesYards;
    const double largeScale = nautical ? metersPerNauticalMile : miles ? metersPerMile : 1000;
    const double smallScale = unit == MilesYards ? yardsPerMeter
        : unit == MilesFeet || unit == NauticalFeet ? feetPerMeter : 1;
    // Beyond the ruler's last step, larger inputs cannot change the result.
    constexpr double limit = 1e12;
    meters = std::min(meters, limit * largeScale);
    double scale = smallScale;
    double rounded = 1;
    // Generate 1, 2, 5, 10, ... and restart at one when switching units.
    double step = 1;
    int index = 0;
    while (step < limit && meters * scale >= step) {
        rounded = step / scale;
        step *= index++ % 3 == 1 ? 2.5 : 2;
        if (scale == smallScale && step >= 0.9 * largeScale * smallScale) {
            scale = 1 / largeScale;
            step = 1;
            index = 0;
        }
    }
    if (miles) {
        const int quarter = unit == MilesFeet ? 1000 : 500;
        if (rounded == quarter / smallScale)
            return metersPerMile / 4;
        if (rounded == 2 * quarter / smallScale)
            return metersPerMile / 2;
    }
    return rounded;
}

QList<double> UnitFormatter::trackDistanceIntervals(DistanceUnit unit)
{
    QList<double> intervals;
    // SplitIntervalBottomSheet seeds rounded in the selected units by OsmAndFormatter.
    for (const int seed : {30, 60, 150, 300, 600, 1500, 3000, 6000, 15000})
        intervals.append(roundedDistance(seed, unit));
    return intervals;
}

QString UnitFormatter::altitude(double meters, AltitudeUnit unit)
{
    if (!std::isfinite(meters))
        return {};
    return unit == Feet ? withUnit(number(meters * feetPerMeter), tr("ft"))
                        : withUnit(number(meters), tr("m"));
}

QString UnitFormatter::altitudeRange(double lowMeters, double highMeters, AltitudeUnit unit)
{
    if (!std::isfinite(lowMeters) || !std::isfinite(highMeters) || lowMeters > highMeters)
        return {};
    const double factor = unit == Feet ? feetPerMeter : 1;
    return tr("%1–%2 %3").arg(number(lowMeters * factor), number(highMeters * factor),
                               unit == Feet ? tr("ft") : tr("m"));
}

QString UnitFormatter::digitalDuration(qint64 seconds)
{
    seconds = qMax(qint64{0}, seconds);
    const auto minutes = seconds / 60;
    const auto remainder = seconds % 60;
    if (minutes < 60)
        return QStringLiteral("%1:%2").arg(minutes).arg(remainder, 2, 10, u'0');
    return QStringLiteral("%1:%2:%3").arg(minutes / 60).arg(minutes % 60, 2, 10, u'0')
        .arg(remainder, 2, 10, u'0');
}

QString UnitFormatter::dataSize(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes);
}

// OsmAndFormatter.getFormattedAzimuth uses 6,400 compass mils per circle.
QString UnitFormatter::azimuth(double degrees, AngleUnit unit)
{
    if (!std::isfinite(degrees))
        return {};
    if (degrees > 360 || degrees < -180) {
        degrees = std::fmod(degrees, 360);
        if (degrees < -180)
            degrees += 360;
    }
    if (unit == SignedDegrees)
        return tr("%1°").arg(number(std::floor(degrees + 0.5)));
    if (degrees < 0)
        degrees += 360;
    if (unit == Mils)
        return withUnit(number(std::floor(degrees * (6400.0 / 360) + 0.5)), tr("mil"));
    return tr("%1°").arg(number(qRound(degrees) % 360));
}

// OsmAndFormatter.getFormattedSpeedValue keeps an extra digit for low speeds in slow profiles.
QString UnitFormatter::speed(double metersPerSecond, SpeedUnit unit, bool fastProfile)
{
    if (!std::isfinite(metersPerSecond) || metersPerSecond < 0)
        return {};
    if (unit == MinutesPerKilometer || unit == MinutesPerMile) {
        const auto label = unit == MinutesPerKilometer ? tr("min/km") : tr("min/mi");
        if (metersPerSecond < 1 / 9.0)
            return withUnit(QStringLiteral("–"), label);
        const double seconds = (unit == MinutesPerKilometer ? 1000 : metersPerMile) / metersPerSecond;
        if (seconds >= 600)
            return withUnit(number(seconds / 60), label);
        if (unit == MinutesPerMile)
            return withUnit(number(seconds / 60, 1), label);
        const auto rounded = qRound(seconds);
        return withUnit(QStringLiteral("%1:%2").arg(rounded / 60).arg(rounded % 60, 2, 10, QLatin1Char('0')), label);
    }
    const auto scale = speedScale(unit);
    const auto value = metersPerSecond * scale.multiplier;
    const bool precise = value < scale.decimalBelow && (!fastProfile || unit == MetersPerSecond);
    return withUnit(number(value, precise ? 1 : 0), scale.label);
}

QString UnitFormatter::speedLimit(double metersPerSecond, SpeedUnit unit, bool includeUnit)
{
    const auto scale = speedScale(unit);
    const auto value = number(metersPerSecond * scale.multiplier);
    return includeUnit ? withUnit(value, scale.label) : value;
}
