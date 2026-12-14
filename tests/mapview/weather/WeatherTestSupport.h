#pragma once

#include "mapview/TestSupport.h"

#include <QQuickWindow>

namespace WeatherTestSupport {

inline QColor changedMapPixel(QQuickWindow *window, const QColor &plain = {}, const QColor &previous = {})
{
    const auto image = MapViewTestSupport::mapImage(window);
    const auto pixel = image.isNull() ? QColor() : image.pixelColor(image.width() / 2, image.height() / 2);
    return pixel == plain || pixel == previous ? QColor() : pixel;
}

} // namespace WeatherTestSupport
