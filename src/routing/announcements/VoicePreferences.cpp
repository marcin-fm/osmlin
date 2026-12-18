#include "routing/announcements/VoicePreferences.h"
#include "routing/RoutePlanner.h"
#include "routing/options/SettingsProfileFlags.h"

#include <QSettings>

#include <algorithm>
#include <iterator>

namespace {
constexpr int routeEventWarnings = RoutePlanner::RouteRecalculation | RoutePlanner::RouteDeviation;
constexpr int defaultSpokenWarnings = RoutePlanner::TrafficWarnings | routeEventWarnings;
constexpr int keepInformingIntervals[] = {0, 1, 2, 3, 5, 7, 10, 15, 20, 25, 30};

bool isKeepInformingInterval(int minutes)
{
    return std::find(std::begin(keepInformingIntervals), std::end(keepInformingIntervals), minutes)
        != std::end(keepInformingIntervals);
}

template<typename T>
T voiceValue(const QHash<QString, T> &values, const QString &followProfile,
             const QString &profile, const T &fallback)
{
    return values.value(followProfile, values.value(profile, fallback));
}

int defaultSpokenWarningsForProfile(const QString &profile)
{
    return defaultSpokenWarnings | (profile == QStringLiteral("car") ? RoutePlanner::Pedestrians : 0);
}
}

void RoutePlanner::loadVoicePreferences(QSettings &settings)
{
    RouteSettings::readProfileFlags(settings, QStringLiteral("navigation/voiceMute"), m_voiceMuted);
    m_voiceProviders.clear();
    settings.beginGroup(QStringLiteral("navigation/voiceProvider"));
    for (const auto &profile : settings.childKeys()) {
        const auto provider = settings.value(profile).toString();
        if (!provider.isEmpty())
            m_voiceProviders.insert(profile, provider);
    }
    settings.endGroup();
    RouteSettings::readProfileFlags(settings, QStringLiteral("navigation/speakStreetNames"), m_speakStreetNames);
    RouteSettings::readProfileFlags(settings, QStringLiteral("navigation/speakExitNumbers"), m_speakExitNumbers);
    RouteSettings::readProfileFlags(settings, QStringLiteral("navigation/turnByTurnDirections"), m_turnByTurnDirections);
    m_keepInforming.clear();
    settings.beginGroup(QStringLiteral("navigation/keepInforming"));
    for (const auto &profile : settings.childKeys()) {
        const int minutes = settings.value(profile).toInt();
        if (isKeepInformingInterval(minutes))
            m_keepInforming.insert(profile, minutes);
    }
    settings.endGroup();
}

bool RoutePlanner::voiceMuted() const
{
    return voiceValue(m_voiceMuted, autoFollowProfile(), m_profile, false);
}

QString RoutePlanner::voiceProvider() const
{
    return voiceValue(m_voiceProviders, autoFollowProfile(), m_profile, QStringLiteral("auto"));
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

bool RoutePlanner::speakStreetNames() const
{
    return voiceValue(m_speakStreetNames, autoFollowProfile(), m_profile, true);
}

bool RoutePlanner::speakExitNumbers() const
{
    return voiceValue(m_speakExitNumbers, autoFollowProfile(), m_profile, true);
}

bool RoutePlanner::turnByTurnDirections() const
{
    return voiceValue(m_turnByTurnDirections, autoFollowProfile(), m_profile, true);
}

bool RoutePlanner::speakGpsStatus() const
{
    return voiceValue(m_speakGpsStatus, autoFollowProfile(), m_profile, true);
}

int RoutePlanner::keepInforming() const
{
    return voiceValue(m_keepInforming, autoFollowProfile(), m_profile, 0);
}

void RoutePlanner::setKeepInforming(int minutes)
{
    if (!isKeepInformingInterval(minutes) || minutes == keepInforming())
        return;
    m_keepInforming.insert(autoFollowProfile(), minutes);
    if (m_settings)
        m_settings->setValue(QStringLiteral("navigation/keepInforming/") + autoFollowProfile(), minutes);
    emit keepInformingChanged();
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
