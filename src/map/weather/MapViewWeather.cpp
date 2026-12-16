#include <OsmAndCore/QtExtensions.h>

#include "map/MapView.h"
#include "weather/WeatherForecast.h"

WeatherForecast *MapView::weather() const
{
    return m_weather;
}

void MapView::setWeather(WeatherForecast *weather)
{
    if (m_weather == weather)
        return;
    if (m_weather)
        disconnect(m_weather, nullptr, this, nullptr);
    m_weather = weather;
    if (m_weather) {
        connect(m_weather, &WeatherForecast::selectionChanged, this, [this] { update(); });
        connect(m_weather, &QObject::destroyed, this, [this] {
            update();
            emit weatherChanged();
        });
    }
    update();
    emit weatherChanged();
}
