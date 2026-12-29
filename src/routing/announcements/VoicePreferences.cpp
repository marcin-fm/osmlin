#include "routing/announcements/VoicePreferences.h"
#include "routing/RoutePlanner.h"
#include "routing/options/SettingsProfileFlags.h"

#include <QCoreApplication>
#include <QSettings>

#include <algorithm>
#include <iterator>
#include <utility>

namespace {
// Qt's mock plugin simulates speech events without playing audio.
const auto silentEngine = QStringLiteral("mock");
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

void VoicePreferences::load(QSettings &settings)
{
    RouteSettings::readProfileFlags(settings, QStringLiteral("navigation/voiceMute"), m_muted);
    m_providers.clear();
    settings.beginGroup(QStringLiteral("navigation/voiceProvider"));
    for (const auto &profile : settings.childKeys()) {
        auto provider = settings.value(profile).toString();
        if (provider == silentEngine) {
            // Keep an explicit override for profiles that inherit another voice.
            provider = QStringLiteral("auto");
            settings.setValue(profile, provider);
        }
        if (!provider.isEmpty())
            m_providers.insert(profile, provider);
    }
    settings.endGroup();
    RouteSettings::readProfileFlags(settings, QStringLiteral("navigation/speakStreetNames"), m_streetNames);
    RouteSettings::readProfileFlags(settings, QStringLiteral("navigation/speakExitNumbers"), m_exitNumbers);
    RouteSettings::readProfileFlags(settings, QStringLiteral("navigation/turnByTurnDirections"), m_directions);
    RouteSettings::readProfileFlags(settings, QStringLiteral("navigation/speakGpsStatus"), m_gpsStatus);
    m_keepInforming.clear();
    settings.beginGroup(QStringLiteral("navigation/keepInforming"));
    for (const auto &profile : settings.childKeys()) {
        const int minutes = settings.value(profile).toInt();
        if (isKeepInformingInterval(minutes))
            m_keepInforming.insert(profile, minutes);
    }
    settings.endGroup();
    m_warnings.clear();
    settings.beginGroup(QStringLiteral("navigation/spokenWarnings"));
    for (const auto &profile : settings.childKeys())
        m_warnings.insert(profile, settings.value(profile).toInt() | routeEventWarnings);
    settings.endGroup();
    settings.beginGroup(QStringLiteral("navigation/spokenRouteEvents"));
    for (const auto &profile : settings.childKeys()) {
        const int roadWarnings = m_warnings.value(profile, defaultSpokenWarningsForProfile(profile))
            & ~routeEventWarnings;
        m_warnings.insert(profile, roadWarnings | (settings.value(profile).toInt() & routeEventWarnings));
    }
    settings.endGroup();
}

const QHash<QString, bool> &VoicePreferences::flags(Flag flag) const
{
    switch (flag) {
    case Muted: return m_muted;
    case StreetNames: return m_streetNames;
    case ExitNumbers: return m_exitNumbers;
    case Directions: return m_directions;
    case GpsStatus: return m_gpsStatus;
    }
    Q_UNREACHABLE();
}

QHash<QString, bool> &VoicePreferences::flags(Flag flag)
{
    return const_cast<QHash<QString, bool> &>(std::as_const(*this).flags(flag));
}

bool VoicePreferences::flag(Flag key, const QString &profile, const QString &follow) const
{
    return voiceValue(flags(key), follow, profile, key != Muted);
}

bool VoicePreferences::setFlag(Flag key, const QString &profile, const QString &follow, bool value, QSettings *settings)
{
    if (flag(key, profile, follow) == value)
        return false;
    flags(key).insert(follow, value);
    static const char *const names[] = {"voiceMute", "speakStreetNames", "speakExitNumbers",
                                        "turnByTurnDirections", "speakGpsStatus"};
    if (settings)
        settings->setValue(QStringLiteral("navigation/") + QLatin1String(names[key]) + QLatin1Char('/') + follow, value);
    return true;
}

QString VoicePreferences::provider(const QString &profile, const QString &follow) const
{
    return voiceValue(m_providers, follow, profile, QStringLiteral("auto"));
}

bool VoicePreferences::setAvailableEngines(const QStringList &engines)
{
    auto available = engines;
    available.removeAll(silentEngine);
    if (m_engines == available)
        return false;
    m_engines = std::move(available);
    return true;
}

QVariantList VoicePreferences::providers(const QString &profile, const QString &follow) const
{
    QVariantList result = {
        QVariantMap{{QStringLiteral("value"), QStringLiteral("auto")},
                    {QStringLiteral("label"), QCoreApplication::translate("RoutePlanner", "Automatic")}},
        QVariantMap{{QStringLiteral("value"), QStringLiteral("disabled")},
                    {QStringLiteral("label"), QCoreApplication::translate("RoutePlanner", "Do not use")}}
    };
    for (const auto &name : m_engines)
        result.append(QVariantMap{{QStringLiteral("value"), name}, {QStringLiteral("label"), name}});
    const auto selected = provider(profile, follow);
    if (selected != QStringLiteral("auto") && selected != QStringLiteral("disabled")
        && !m_engines.contains(selected))
        result.append(QVariantMap{{QStringLiteral("value"), selected},
                                  {QStringLiteral("label"), QCoreApplication::translate(
                                       "RoutePlanner", "%1 (unavailable)").arg(selected)}});
    return result;
}

bool VoicePreferences::acceptsProvider(const QString &value, const QString &profile, const QString &follow) const
{
    return (value == QStringLiteral("auto") || value == QStringLiteral("disabled") || m_engines.contains(value))
        && value != provider(profile, follow);
}

void VoicePreferences::setProvider(const QString &follow, const QString &value, QSettings *settings)
{
    m_providers.insert(follow, value);
    if (settings)
        settings->setValue(QStringLiteral("navigation/voiceProvider/") + follow, value);
}

int VoicePreferences::keepInforming(const QString &profile, const QString &follow) const
{
    return voiceValue(m_keepInforming, follow, profile, 0);
}

bool VoicePreferences::setKeepInforming(const QString &profile, const QString &follow, int minutes, QSettings *settings)
{
    if (!isKeepInformingInterval(minutes) || minutes == keepInforming(profile, follow))
        return false;
    m_keepInforming.insert(follow, minutes);
    if (settings)
        settings->setValue(QStringLiteral("navigation/keepInforming/") + follow, minutes);
    return true;
}

int VoicePreferences::spokenWarnings(const QString &profile, const QString &follow, QSettings *settings) const
{
    const int fallback = m_warnings.value(profile, defaultSpokenWarningsForProfile(profile));
    if (follow == profile)
        return fallback;
    const int saved = m_warnings.value(follow, fallback);
    const int road = (!settings || settings->contains(QStringLiteral("navigation/spokenWarnings/") + follow))
        ? saved : fallback;
    const int events = (!settings || settings->contains(QStringLiteral("navigation/spokenRouteEvents/") + follow))
        ? saved : fallback;
    return (road & ~routeEventWarnings) | (events & routeEventWarnings);
}

bool VoicePreferences::setSpokenWarning(const QString &profile, const QString &follow, int warning, bool enabled, QSettings *settings)
{
    switch (warning) {
    case RoutePlanner::TrafficWarnings: case RoutePlanner::Cameras: case RoutePlanner::Pedestrians:
    case RoutePlanner::Tunnels: case RoutePlanner::SpeedLimit: case RoutePlanner::RouteRecalculation:
    case RoutePlanner::RouteDeviation: break;
    default: return false;
    }
    const int current = spokenWarnings(profile, follow, settings);
    const int next = enabled ? current | warning : current & ~warning;
    if (next == current)
        return false;
    m_warnings.insert(follow, next);
    if (settings) {
        if (warning & routeEventWarnings)
            settings->setValue(QStringLiteral("navigation/spokenRouteEvents/") + follow, next & routeEventWarnings);
        else
            settings->setValue(QStringLiteral("navigation/spokenWarnings/") + follow, next & ~routeEventWarnings);
    }
    return true;
}

QString RoutePlanner::voiceProvider() const
{
    return m_voicePreferences.provider(m_profileTransaction.router(), autoFollowProfile());
}

bool RoutePlanner::voiceMuted() const
{
    return m_voicePreferences.flag(VoicePreferences::Muted, m_profileTransaction.router(), autoFollowProfile());
}

bool RoutePlanner::speakStreetNames() const
{
    return m_voicePreferences.flag(VoicePreferences::StreetNames, m_profileTransaction.router(), autoFollowProfile());
}

void RoutePlanner::setSpeakStreetNames(bool enabled)
{
    if (m_voicePreferences.setFlag(VoicePreferences::StreetNames, m_profileTransaction.router(), autoFollowProfile(), enabled, m_settings))
        emit speakStreetNamesChanged();
}

bool RoutePlanner::speakExitNumbers() const
{
    return m_voicePreferences.flag(VoicePreferences::ExitNumbers, m_profileTransaction.router(), autoFollowProfile());
}

void RoutePlanner::setSpeakExitNumbers(bool enabled)
{
    if (m_voicePreferences.setFlag(VoicePreferences::ExitNumbers, m_profileTransaction.router(), autoFollowProfile(), enabled, m_settings))
        emit speakExitNumbersChanged();
}

bool RoutePlanner::turnByTurnDirections() const
{
    return m_voicePreferences.flag(VoicePreferences::Directions, m_profileTransaction.router(), autoFollowProfile());
}

void RoutePlanner::setTurnByTurnDirections(bool enabled)
{
    if (m_voicePreferences.setFlag(VoicePreferences::Directions, m_profileTransaction.router(), autoFollowProfile(), enabled, m_settings))
        emit turnByTurnDirectionsChanged();
}

bool RoutePlanner::speakGpsStatus() const
{
    return m_voicePreferences.flag(VoicePreferences::GpsStatus, m_profileTransaction.router(), autoFollowProfile());
}

void RoutePlanner::setSpeakGpsStatus(bool enabled)
{
    if (m_voicePreferences.setFlag(VoicePreferences::GpsStatus, m_profileTransaction.router(), autoFollowProfile(), enabled, m_settings))
        emit speakGpsStatusChanged();
}

int RoutePlanner::keepInforming() const
{
    return m_voicePreferences.keepInforming(m_profileTransaction.router(), autoFollowProfile());
}

void RoutePlanner::setKeepInforming(int minutes)
{
    if (m_voicePreferences.setKeepInforming(m_profileTransaction.router(), autoFollowProfile(), minutes, m_settings))
        emit keepInformingChanged();
}

int RoutePlanner::spokenWarnings() const
{
    return m_voicePreferences.spokenWarnings(m_profileTransaction.router(), autoFollowProfile(), m_settings);
}

void RoutePlanner::setSpokenWarning(SpokenWarning warning, bool enabled)
{
    if (!m_voicePreferences.setSpokenWarning(m_profileTransaction.router(), autoFollowProfile(), warning, enabled, m_settings))
        return;
    if (warning == RouteDeviation)
        m_deviationAnnouncements.reset();
    if (warning == SpeedLimit)
        m_announcements.resetSpeedWarning();
    emit spokenWarningsChanged();
}
