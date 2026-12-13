#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Map/WeatherDataConverter.h>

#include "weather/WeatherContours.h"

namespace {
using Converter = OsmAnd::WeatherDataConverter;
using Band = WeatherForecast::Band;
using Convert = double (*)(double, const QString &, const QString &);

template<typename Quantity>
double convertThreshold(double value, const QString &unit, const QString &internalUnit)
{
    return Quantity(Quantity::unitFromString(unit), value).toUnit(Quantity::unitFromString(internalUnit));
}

struct BandStyle {
    const char *type;
    const char *option;
    Convert convert;
};

BandStyle bandStyle(Band band)
{
    switch (band) {
    case Band::Clouds: return {"cloud", "weatherCloudContours", nullptr};
    case Band::Temperature: return {"temp", "weatherTempContours", convertThreshold<Converter::Temperature>};
    case Band::Pressure: return {"pressure", "weatherPressureContours", convertThreshold<Converter::Pressure>};
    case Band::Wind: return {"wind_speed", "weatherWindSpeedContours", convertThreshold<Converter::Speed>};
    case Band::Precipitation: return {"precip", "weatherPrecipitationContours", convertThreshold<Converter::Precipitation>};
    case Band::Off: return {nullptr, nullptr, nullptr};
    }
    return {nullptr, nullptr, nullptr};
}
}

WeatherContours::Style WeatherContours::style(Band band, const QString &unit)
{
    const auto selected = bandStyle(band);
    if (!selected.type)
        return {};
    auto keyUnit = unit;
    keyUnit.remove(QChar(0x00b0));
    return {QString::fromLatin1(selected.type) + QLatin1Char('_') + keyUnit,
            QString::fromLatin1(selected.option)};
}

QList<double> WeatherContours::thresholds(Band band, const QString &values,
                                           const QString &unit, const QString &internalUnit)
{
    const auto selected = bandStyle(band);
    if (!selected.type)
        return {};
    QList<double> result;
    for (const auto &value : values.split(QLatin1Char(','))) {
        bool ok = false;
        double threshold = value.toDouble(&ok);
        if (!ok)
            continue;
        if (selected.convert && unit != internalUnit)
            threshold = selected.convert(threshold, unit, internalUnit);
        result.append(threshold);
    }
    return result;
}
