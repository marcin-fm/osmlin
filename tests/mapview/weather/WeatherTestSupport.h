#pragma once

#include "mapview/TestSupport.h"

#include <QDateTime>
#include <QQuickWindow>
#include <QSettings>
#include <QStringList>

namespace WeatherTestSupport {

inline const auto installedRegionsKey = QStringLiteral("weatherRegions/installed");

inline QVariantMap markWeatherRegionsStale(QSettings &settings, const QStringList &regions)
{
    auto installed = settings.value(installedRegionsKey).toMap();
    for (const auto &region : regions) {
        auto entry = installed.value(region).toMap();
        entry.insert(QStringLiteral("lastRefresh"),
                     QDateTime::currentDateTimeUtc().addDays(-2).toMSecsSinceEpoch());
        installed.insert(region, entry);
    }
    settings.setValue(installedRegionsKey, installed);
    return installed;
}

inline QColor changedMapPixel(QQuickWindow *window, const QColor &plain = {}, const QColor &previous = {})
{
    const auto image = MapViewTestSupport::mapImage(window);
    const auto pixel = image.isNull() ? QColor() : image.pixelColor(image.width() / 2, image.height() / 2);
    return pixel == plain || pixel == previous ? QColor() : pixel;
}

} // namespace WeatherTestSupport
