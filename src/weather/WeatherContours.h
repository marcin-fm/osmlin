#pragma once

#include "weather/WeatherForecast.h"

#include <QList>
#include <QString>

namespace WeatherContours {
struct Style {
    QString key;
    QString option;
};

Style style(WeatherForecast::Band band, const QString &unit);
QList<double> thresholds(WeatherForecast::Band band, const QString &values,
                         const QString &unit, const QString &internalUnit);
}
