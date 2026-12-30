#include "routing/RoutePlanner.h"
#include "routing/options/NavigationDisplayPreferences.h"
#include "routing/announcements/VoicePreferences.h"

#include <algorithm>

bool RoutePlanner::showArrivalTime() const
{
    return m_displayPreferences->showArrivalTime(m_profileTransaction.router());
}

RoutePlanner::ArrivalDistance RoutePlanner::arrivalDistance() const
{
    return ArrivalDistance(m_displayPreferences->arrivalDistance(m_profileTransaction.router(), autoFollowProfile()));
}

void RoutePlanner::setArrivalDistance(ArrivalDistance choice)
{
    if (m_displayPreferences->setArrivalDistance(m_profileTransaction.router(), autoFollowProfile(), int(choice), m_settings))
        emit arrivalDistanceChanged();
}


void RoutePlanner::setShowArrivalTime(bool show)
{
    if (m_displayPreferences->setShowArrivalTime(m_profileTransaction.router(), show, m_settings))
        emit showArrivalTimeChanged();
}

bool RoutePlanner::showIntermediateArrivalTime() const
{
    return m_displayPreferences->showIntermediateArrivalTime(m_profileTransaction.router());
}

void RoutePlanner::setShowIntermediateArrivalTime(bool show)
{
    if (m_displayPreferences->setShowIntermediateArrivalTime(m_profileTransaction.router(), show, m_settings))
        emit showIntermediateArrivalTimeChanged();
}

void RoutePlanner::setVoiceProvider(const QString &provider)
{
    if (!m_voicePreferences.acceptsProvider(provider, m_profileTransaction.router(), autoFollowProfile()))
        return;
    m_announcements.clearPendingSpeedWarning();
    m_voicePreferences.setProvider(autoFollowProfile(), provider, m_settings);
    emit stopSpeaking();
    emit voiceProviderChanged();
    emit voiceProvidersChanged();
}

void RoutePlanner::setAvailableVoiceEngines(const QStringList &engines)
{
    if (m_voicePreferences.setAvailableEngines(engines))
        emit voiceProvidersChanged();
}

QVariantList RoutePlanner::voiceProviders() const
{
    return m_voicePreferences.providers(m_profileTransaction.router(), autoFollowProfile());
}

double RoutePlanner::speedLimitTolerance() const
{
    return m_displayPreferences->speedLimitTolerance(m_profileTransaction.router(), autoFollowProfile());
}

double RoutePlanner::minimumSpeedLimitTolerance() const
{
    return std::max(-10.0, -RouteProvider::profileSpeed(m_profileTransaction.router()) * 1.8);
}

double RoutePlanner::maximumSpeedLimitTolerance() const
{
    return std::min(20.0, RouteProvider::profileSpeed(m_profileTransaction.router()) * 3.6);
}

void RoutePlanner::setSpeedLimitTolerance(double value)
{
    if (m_displayPreferences->setSpeedLimitTolerance(m_profileTransaction.router(), autoFollowProfile(), value,
            minimumSpeedLimitTolerance(), maximumSpeedLimitTolerance(), m_settings,
            [this] { m_announcements.clearPendingSpeedWarning(); }))
        emit speedLimitToleranceChanged();
}

bool RoutePlanner::alwaysShowSpeedLimit() const
{
    return m_displayPreferences->alwaysShowSpeedLimit(m_profileTransaction.router(), autoFollowProfile());
}

void RoutePlanner::setAlwaysShowSpeedLimit(bool always)
{
    if (m_displayPreferences->setAlwaysShowSpeedLimit(m_profileTransaction.router(), autoFollowProfile(), always, m_settings))
        emit alwaysShowSpeedLimitChanged();
}

RoutePlanner::AutoZoomScale RoutePlanner::autoZoomScale() const
{
    return AutoZoomScale(m_displayPreferences->autoZoomScale(m_profileTransaction.router()));
}

int RoutePlanner::autoFollowDelay() const
{
    return m_displayPreferences->autoFollowDelay(m_profileTransaction.router(), autoFollowProfile());
}

QString RoutePlanner::autoFollowProfile() const
{
    return m_autoFollowProfile.isEmpty() ? m_profileTransaction.router() : m_autoFollowProfile;
}

void RoutePlanner::setAutoFollowProfile(const QString &profile)
{
    if (m_autoFollowProfile == profile)
        return;
    m_autoFollowProfile = profile;
    emit stopSpeaking();
    m_announcements.resetSpeedWarning();
    emit autoFollowDelayChanged();
    emit voiceMutedChanged();
    emit voiceProviderChanged();
    emit voiceProvidersChanged();
    emit speakStreetNamesChanged();
    emit speakExitNumbersChanged();
    emit turnByTurnDirectionsChanged();
    emit keepInformingChanged();
    emit speakGpsStatusChanged();
    emit spokenWarningsChanged();
    emit speedLimitToleranceChanged();
    emit arrivalDistanceChanged();
    emit alwaysShowSpeedLimitChanged();
}

void RoutePlanner::setAutoFollowDelay(int seconds)
{
    if (m_displayPreferences->setAutoFollowDelay(m_profileTransaction.router(), autoFollowProfile(), seconds, m_settings))
        emit autoFollowDelayChanged();
}

void RoutePlanner::setAutoZoomScale(AutoZoomScale scale)
{
    if (m_displayPreferences->setAutoZoomScale(m_profileTransaction.router(), int(scale), m_settings))
        emit autoZoomScaleChanged();
}

void RoutePlanner::toggleQuickActionAutoZoom()
{
    if (m_displayPreferences->toggleAutoZoom(m_profileTransaction.router(), m_settings))
        emit autoZoomScaleChanged();
}

int RoutePlanner::manualZoomPauseMs() const
{
    return m_profileTransaction.router() == QLatin1String("car") || m_profileTransaction.router() == QLatin1String("truck")
        || m_profileTransaction.router() == QLatin1String("motorcycle") || m_profileTransaction.router() == QLatin1String("bicycle") ? 15000 : 4500;
}

std::optional<NavigationZoom::Maneuver> RoutePlanner::autoZoomManeuver() const
{
    if (!m_calculationLifecycle.live().guiding() || m_progressSession.latest().offRoute || m_progressSession.latest().arrived || m_progressSession.latest().immediateStep < 0)
        return {};
    return NavigationZoom::Maneuver{m_progressSession.latest().immediateStep, m_progressSession.latest().nextTurn};
}

void RoutePlanner::setVoiceMuted(bool muted)
{
    if (muted == voiceMuted())
        return;
    m_announcements.clearPendingSpeedWarning();
    m_voicePreferences.setFlag(VoicePreferences::Muted, m_profileTransaction.router(), autoFollowProfile(), muted, m_settings);
    if (muted)
        emit stopSpeaking();
    emit voiceMutedChanged();
}
