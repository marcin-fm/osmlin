#pragma once

#include <QDateTime>
#include <QGeoCoordinate>

#include <optional>

namespace SunriseSunset {

enum class Event { Sunrise, Sunset, Next };

struct Times {
    QDateTime sunrise;
    QDateTime sunset;
};

std::optional<bool> isDaytime(const QGeoCoordinate &location, const QDateTime &time);
Times onDate(const QGeoCoordinate &location, const QDate &date, const QTimeZone &zone);
QDateTime nextEvent(const QGeoCoordinate &location, const QDateTime &now, Event event);

}
