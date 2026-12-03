#include "SunriseSunset.h"

#include <QTimeZone>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace {

// Port of OsmAnd's SunriseSunset.java (John Tauxe and Jo Marie Green), based on
// Roger Sinnott's SUNUP and the van Flandern/Pulkkinen solar position formulae.
double fractionalPart(double value)
{
    return value - std::floor(value);
}

bool aboveHorizon(const QGeoCoordinate &location, qint64 timeMs)
{
    constexpr double millisecondsPerDay = 86400000.0;
    const double daysSinceJ2000 = timeMs / millisecondsPerDay + 2440587.5 - 2451545.0;
    const double centuriesSince1900 = daysSinceJ2000 / 36525.0 + 1.0;
    const double longitude = fractionalPart(0.779072 + 0.00273790931 * daysSinceJ2000) * 2 * M_PI;
    const double anomaly = fractionalPart(0.993126 + 0.0027377785 * daysSinceJ2000) * 2 * M_PI;
    const double v = 0.39785 * std::sin(longitude) - 0.01000 * std::sin(longitude - anomaly)
        + 0.00333 * std::sin(longitude + anomaly) - 0.00021 * std::sin(longitude) * centuriesSince1900;
    const double u = 1 - 0.03349 * std::cos(anomaly)
        - 0.00014 * std::cos(2 * longitude) + 0.00008 * std::cos(longitude);
    const double w = -0.00010 - 0.04129 * std::sin(2 * longitude)
        + 0.03211 * std::sin(anomaly) - 0.00104 * std::sin(2 * longitude - anomaly)
        - 0.00035 * std::sin(2 * longitude + anomaly) - 0.00008 * std::sin(anomaly) * centuriesSince1900;
    const double rightAscension = longitude + std::asin(w / std::sqrt(u - v * v));
    const double declination = std::asin(v / std::sqrt(u));

    const double utcDay = std::floor(daysSinceJ2000 + 0.5) - 0.5;
    const double siderealTurns = (utcDay * 8640184.813 / 36525.0 + 24110.5) / 86400.0
        + (daysSinceJ2000 - utcDay) * 1.0027379 + location.longitude() / 360.0;
    const double hourAngle = fractionalPart(siderealTurns) * 2 * M_PI - rightAscension;
    const double latitude = qDegreesToRadians(location.latitude());
    const double sineAltitude = std::sin(latitude) * std::sin(declination)
        + std::cos(latitude) * std::cos(declination) * std::cos(hourAngle);
    // Include refraction and the visible radius of the Sun as in Android.
    return sineAltitude >= std::cos(qDegreesToRadians(90.833));
}

}

std::optional<bool> SunriseSunset::isDaytime(const QGeoCoordinate &location, const QDateTime &time)
{
    if (!location.isValid() || !time.isValid())
        return std::nullopt;
    return aboveHorizon(location, time.toMSecsSinceEpoch());
}

SunriseSunset::Times SunriseSunset::onDate(
    const QGeoCoordinate &location, const QDate &date, const QTimeZone &zone)
{
    Times times;
    const auto start = date.startOfDay(zone);
    const auto end = date.endOfDay(zone);
    if (!location.isValid() || !start.isValid() || !end.isValid())
        return times;

    constexpr qint64 sampleInterval = 5 * 60 * 1000;
    const auto endMs = end.toMSecsSinceEpoch();
    auto previous = start.toMSecsSinceEpoch() - 1;
    bool wasAbove = aboveHorizon(location, previous);
    while (previous < endMs && !(times.sunrise.isValid() && times.sunset.isValid())) {
        const auto current = std::min(previous + sampleInterval, endMs);
        const bool isAbove = aboveHorizon(location, current);
        if (isAbove != wasAbove) {
            auto left = previous;
            auto right = current;
            while (right - left > 1) {
                const auto midpoint = left + (right - left) / 2;
                if (aboveHorizon(location, midpoint) == wasAbove)
                    left = midpoint;
                else
                    right = midpoint;
            }
            auto &event = isAbove ? times.sunrise : times.sunset;
            if (!event.isValid())
                event = QDateTime::fromMSecsSinceEpoch(right, zone);
        }
        previous = current;
        wasAbove = isAbove;
    }
    return times;
}

QDateTime SunriseSunset::nextEvent(const QGeoCoordinate &location, const QDateTime &now, Event event)
{
    if (!location.isValid() || !now.isValid())
        return {};
    for (int day = 0; day < 7; ++day) {
        const auto times = onDate(location, now.date().addDays(day), now.timeZone());
        const bool sunrise = event != Event::Sunset && times.sunrise.isValid() && times.sunrise > now;
        const bool sunset = event != Event::Sunrise && times.sunset.isValid() && times.sunset > now;
        if (sunrise && sunset)
            return std::min(times.sunrise, times.sunset);
        if (sunrise)
            return times.sunrise;
        if (sunset)
            return times.sunset;
    }
    return {};
}
