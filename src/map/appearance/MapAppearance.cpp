#include "MapAppearance.h"

#include "map/MapStyles.h"

#include <cmath>

bool AmbientLightPolicy::read(double lux, Clock::time_point now)
{
    if (!std::isfinite(lux) || lux < 0)
        return false;
    const bool night = lux <= 100;
    if (night == m_night
        || (m_changed && std::chrono::duration_cast<std::chrono::milliseconds>(now - *m_changed).count() <= 10000))
        return false;
    m_night = night;
    m_changed = now;
    return true;
}

bool MapAppearance::operator==(const MapAppearance &other) const
{
    return style == other.style && magnifier == other.magnifier && textScale == other.textScale;
}

namespace {
bool valid(const MapStyles &styles, const QString &style, int magnifier, int textScale)
{
    return magnifier >= 25 && magnifier <= 400 && textScale >= 33 && textScale <= 300
        && styles.contains(style);
}
}

MapAppearancePreferences::Result MapAppearancePreferences::set(
    const MapStyles &styles, const QString &style, int magnifier, int textScale)
{
    if (!valid(styles, style, magnifier, textScale))
        return Result::Invalid;
    const MapAppearance appearance{style, magnifier, textScale};
    if (m_committed == appearance)
        return Result::Unchanged;
    m_committed = appearance;
    return Result::Changed;
}

bool MapAppearancePreferences::preview(
    const MapStyles &styles, const QString &style, int magnifier, int textScale)
{
    if (!valid(styles, style, magnifier, textScale))
        return false;
    m_preview = {style, magnifier, textScale};
    m_previewing = true;
    return true;
}

bool MapAppearancePreferences::endPreview()
{
    if (!m_previewing)
        return false;
    m_previewing = false;
    return true;
}
