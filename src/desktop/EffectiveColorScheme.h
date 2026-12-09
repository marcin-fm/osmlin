#pragma once

#include <QGuiApplication>
#include <QStyleHints>

// Unknown means that the platform, rather than PhonePalette, owns the palette.
namespace EffectiveColorScheme {
inline constexpr auto propertyName = "_osmlin_effective_color_scheme";

inline Qt::ColorScheme owned()
{
    const auto value = qApp->property(propertyName);
    return value.isValid() ? Qt::ColorScheme(value.toInt()) : Qt::ColorScheme::Unknown;
}

inline Qt::ColorScheme current()
{
    const auto scheme = owned();
    return scheme == Qt::ColorScheme::Unknown
        ? QGuiApplication::styleHints()->colorScheme() : scheme;
}

inline void publish(Qt::ColorScheme scheme)
{
    if (owned() != scheme)
        qApp->setProperty(propertyName, int(scheme));
}
}
