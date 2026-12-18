#include "routing/announcements/VoicePreferences.h"
#include "routing/RoutePlanner.h"

#include <QSettings>

namespace {
constexpr int routeEventWarnings = RoutePlanner::RouteRecalculation | RoutePlanner::RouteDeviation;
constexpr int defaultSpokenWarnings = RoutePlanner::TrafficWarnings | routeEventWarnings;

int defaultSpokenWarningsForProfile(const QString &profile)
{
    return defaultSpokenWarnings | (profile == QStringLiteral("car") ? RoutePlanner::Pedestrians : 0);
}
}

void VoicePreferences::loadSpokenWarnings(QSettings &settings, QHash<QString, int> &spokenWarnings)
{
    settings.beginGroup(QStringLiteral("navigation/spokenWarnings"));
    for (const auto &profile : settings.childKeys())
        spokenWarnings.insert(profile, settings.value(profile).toInt() | routeEventWarnings);
    settings.endGroup();
    settings.beginGroup(QStringLiteral("navigation/spokenRouteEvents"));
    for (const auto &profile : settings.childKeys()) {
        const int roadWarnings = spokenWarnings.value(profile, defaultSpokenWarningsForProfile(profile))
            & ~routeEventWarnings;
        spokenWarnings.insert(profile,
            roadWarnings | (settings.value(profile).toInt() & routeEventWarnings));
    }
    settings.endGroup();
}

int RoutePlanner::spokenWarnings() const
{
    const int fallback = m_spokenWarnings.value(m_profile, defaultSpokenWarningsForProfile(m_profile));
    if (autoFollowProfile() == m_profile)
        return fallback;
    const int saved = m_spokenWarnings.value(autoFollowProfile(), fallback);
    const int road = (!m_settings || m_settings->contains(QStringLiteral("navigation/spokenWarnings/") + autoFollowProfile()))
        ? saved : fallback;
    const int events = (!m_settings || m_settings->contains(QStringLiteral("navigation/spokenRouteEvents/") + autoFollowProfile()))
        ? saved : fallback;
    return (road & ~routeEventWarnings) | (events & routeEventWarnings);
}

void RoutePlanner::setSpokenWarning(SpokenWarning warning, bool enabled)
{
    switch (warning) {
    case TrafficWarnings:
    case Cameras:
    case Pedestrians:
    case Tunnels:
    case SpeedLimit:
    case RouteRecalculation:
    case RouteDeviation:
        break;
    default:
        return;
    }

    const int current = spokenWarnings();
    const int next = enabled ? current | warning : current & ~warning;
    if (next == current)
        return;
    m_spokenWarnings.insert(autoFollowProfile(), next);
    if (m_settings) {
        if (warning & routeEventWarnings)
            m_settings->setValue(QStringLiteral("navigation/spokenRouteEvents/") + autoFollowProfile(),
                                 next & routeEventWarnings);
        else
            m_settings->setValue(QStringLiteral("navigation/spokenWarnings/") + autoFollowProfile(),
                                 next & ~routeEventWarnings);
    }
    if (warning == RouteDeviation)
        m_deviationRepeatAfter = 0;
    if (warning == SpeedLimit)
        m_announcements.resetSpeedWarning();
    emit spokenWarningsChanged();
}
