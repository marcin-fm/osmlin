#include "RouteAnnouncements.h"
#include "RouteProvider.h"

#include <algorithm>
#include <cmath>
#include <limits>

bool RouteAnnouncements::speedingWarningDue(qint64 timestamp)
{
    // VoiceRouter waits for a second speeding fix after five seconds, expires
    // old observations after thirty seconds, and spaces warnings two minutes apart.
    if (m_lastSpeedWarning && timestamp < *m_lastSpeedWarning)
        m_lastSpeedWarning.reset();
    if (!m_speedWarningStarted) {
        if (!m_lastSpeedWarning || timestamp - *m_lastSpeedWarning > 120'000)
            m_speedWarningStarted = timestamp;
        return false;
    }

    const auto elapsed = timestamp - *m_speedWarningStarted;
    if (elapsed < 0 || elapsed > 30'000) {
        m_speedWarningStarted.reset();
    } else if (elapsed > 5'000) {
        m_speedWarningStarted.reset();
        m_lastSpeedWarning = timestamp;
        return true;
    }
    return false;
}

void RouteAnnouncements::clearPendingSpeedWarning()
{
    m_speedWarningStarted.reset();
}

void RouteAnnouncements::resetSpeedWarning()
{
    clearPendingSpeedWarning();
    m_lastSpeedWarning.reset();
}

bool RouteAnnouncements::recalculationDue(qint64 timestamp, bool againstMovement)
{
    if (againstMovement) {
        if (!m_firstSuppressedRecalculation || timestamp < m_lastSuppressedRecalculation
            || timestamp - m_lastSuppressedRecalculation > 60'000)
            m_firstSuppressedRecalculation = timestamp;
        m_lastSuppressedRecalculation = timestamp;
        if (timestamp - *m_firstSuppressedRecalculation <= 15'000)
            return false;
    } else {
        m_firstSuppressedRecalculation.reset();
    }

    if (timestamp >= m_lastRecalculationPrompt
        && timestamp - m_lastRecalculationPrompt < m_recalculationPromptInterval)
        return false;
    m_lastRecalculationPrompt = timestamp;
    m_recalculationPromptInterval = m_recalculationPromptInterval
        ? std::min<qint64>(300'000, m_recalculationPromptInterval * 5 / 2) : 5'000;
    return true;
}

void RouteAnnouncements::observeRouteFollowing(qint64 timestamp, bool following)
{
    if (!following) {
        m_followingSince.reset();
        return;
    }
    if (!m_followingSince || timestamp < *m_followingSince)
        m_followingSince = timestamp;
    if (timestamp - *m_followingSince >= 15'000)
        resetRecalculation();
}

void RouteAnnouncements::resetRecalculation()
{
    m_firstSuppressedRecalculation.reset();
    m_recalculationPromptInterval = 0;
    m_followingSince.reset();
}

QString RouteAnnouncements::spokenStreet(const QString &ref, const QString &name, const QString &language)
{
    const auto clean = [&](QString value) {
        value.replace(QLatin1Char('-'), QLatin1Char(' '));
        value.replace(QLatin1Char(':'), QLatin1Char(' '));
        value.replace(QStringLiteral(";"), QStringLiteral(", "));
        value.replace(QStringLiteral("/"), QStringLiteral(", "));
        if (!language.startsWith(QLatin1String("de")))
            value.replace(QStringLiteral("ß"), QStringLiteral("ss"));
        if (language.startsWith(QLatin1String("en"))) {
            value.replace(QStringLiteral("SR"), QStringLiteral("S R"));
            value.replace(QStringLiteral("Dr."), QStringLiteral("Dr "));
        }
        if (language.startsWith(QLatin1String("de")) && value.startsWith(QLatin1String("St ")))
            value.replace(QStringLiteral("St "), QStringLiteral("S T "));
        return value.trimmed();
    };
    const auto roadRef = clean(ref);
    const auto roadName = clean(name);
    if (roadRef.isEmpty())
        return roadName;
    if (roadName.isEmpty())
        return roadRef;
    return roadRef + (language.startsWith(QLatin1String("en")) ? QStringLiteral("; ") : QStringLiteral(", ")) + roadName;
}
namespace {
struct TurnTiming {
    TurnTiming(const QString &profile, double groundSpeed, double arrivalFactor)
        : defaultSpeed(RouteProvider::profileSpeed(profile))
        , speed(std::isfinite(groundSpeed) && groundSpeed >= 0 ? groundSpeed : defaultSpeed)
        , approachEnd(int(defaultSpeed * 15))
        , factor(arrivalFactor)
    {
    }

    double turnNow() const
    {
        const int distance = int(std::max(12.0, defaultSpeed * std::min(std::sqrt(defaultSpeed * 3.6), 8.0))
                                 * factor);
        if (speed < defaultSpeed)
            return std::max(12.0, speed / defaultSpeed * distance);
        return std::max(double(distance), speed / defaultSpeed * distance);
    }

    double defaultSpeed;
    double speed;
    int approachEnd;
    double factor;
};
}

void RouteAnnouncements::reset()
{
    m_maneuver = -1;
    m_stage = None;
    m_longPreparePassed = false;
    m_continueAt = 0;
    m_intermediateArrivalManeuver = -1;
}

bool RouteAnnouncements::intermediateTurnArrival(qsizetype maneuver, double distance,
                                                  const QString &profile, Prompt prompt, bool repeat)
{
    // VoiceRouter checks integer distance / 2 at zero speed, and only from
    // the prepare/turn-in branches, not from turn-now or periodic speech.
    if ((prompt != Prepare && prompt != Approach) || (!repeat && maneuver == m_intermediateArrivalManeuver)
        || !std::isfinite(distance) || distance <= 0 || distance > std::numeric_limits<int>::max()
        || int(distance) / 2 > int(RouteProvider::profileSpeed(profile) * 22))
        return false;
    m_intermediateArrivalManeuver = maneuver;
    return true;
}

bool RouteAnnouncements::intermediateStraightArrival(qsizetype maneuver, Prompt prompt, bool repeat)
{
    if ((prompt != Prepare && prompt != Approach) || (!repeat && maneuver == m_intermediateArrivalManeuver))
        return false;
    m_intermediateArrivalManeuver = maneuver;
    return true;
}

RouteAnnouncements::Prompt RouteAnnouncements::update(qsizetype maneuver, double distance,
                                                      double groundSpeed, const QString &profile,
                                                      bool keep, double arrivalFactor)
{
    if (distance <= 0 || !std::isfinite(distance))
        return None;

    // VoiceRouter and AnnounceTimeDistances, using the default profile speeds and no audio delay.
    const TurnTiming timing(profile, groundSpeed, arrivalFactor);
    const double speedRatio = timing.speed / timing.defaultSpeed;
    const int prepareDistance = int(timing.defaultSpeed * 115);
    const int prepareEnd = int(timing.defaultSpeed * 90);
    const int approachDistance = int(timing.defaultSpeed * 22);

    if (m_maneuver != maneuver) {
        const bool first = m_maneuver < 0;
        m_maneuver = maneuver;
        m_intermediateArrivalManeuver = -1;
        m_stage = None;
        m_longPreparePassed = false;
        m_continueAt = first || distance > int(timing.defaultSpeed * 300) ? distance - 10 * timing.speed : 0;
    }

    if (m_stage < Now && distance <= timing.turnNow()) {
        m_stage = Now;
        return Now;
    }
    if (m_stage < Approach && distance <= std::max(1.0, speedRatio) * approachDistance) {
        m_stage = Approach;
        return distance > timing.approachEnd ? Approach : None;
    }
    if (m_stage < Prepare && distance <= prepareDistance) {
        m_stage = Prepare;
        return !keep && prepareEnd - approachDistance >= 150 && distance > prepareEnd ? Prepare : None;
    }
    if (timing.defaultSpeed >= 30 && m_stage < Prepare && !m_longPreparePassed
        && distance <= int(timing.defaultSpeed * 300)) {
        m_longPreparePassed = true;
        m_stage = Continue;
        const int longPrepareEnd = int(timing.defaultSpeed * 250);
        return distance > longPrepareEnd ? Prepare : None;
    }
    if (m_stage < Prepare && m_continueAt > 0 && distance < m_continueAt) {
        m_continueAt = 0;
        if (m_stage == None)
            m_stage = Continue;
        return Continue;
    }
    return None;
}

RouteAnnouncements::Prompt RouteAnnouncements::repeat(double distance, double groundSpeed,
                                                       const QString &profile, double arrivalFactor)
{
    if (!std::isfinite(distance))
        return None;
    const TurnTiming timing(profile, groundSpeed, arrivalFactor);
    if (distance <= timing.turnNow())
        return Now;
    if (distance <= std::max(1.0, timing.speed / timing.defaultSpeed) * int(timing.defaultSpeed * 22))
        return Approach;
    if (distance <= int(timing.defaultSpeed * 115)
        || (timing.defaultSpeed >= 30 && distance <= int(timing.defaultSpeed * 300)))
        return Prepare;
    return Continue;
}

bool RouteAnnouncements::includesFollowingTurn(Prompt prompt, double distance, double groundSpeed,
                                                 const QString &profile, double arrivalFactor)
{
    const TurnTiming timing(profile, groundSpeed, arrivalFactor);
    // VoiceRouter uses the unscaled turn-in end for "now"; the approach prompt
    // anticipates turns that are too close for their own approach announcement.
    if (prompt == Now)
        return distance <= timing.approachEnd;
    if (prompt == Approach)
        return distance <= std::max(timing.turnNow(),
                                   std::max(1.0, timing.speed / timing.defaultSpeed) * timing.approachEnd);
    return false;
}
