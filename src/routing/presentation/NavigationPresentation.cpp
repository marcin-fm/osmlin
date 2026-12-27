#include "NavigationPresentation.h"

#include "routing/RoutePlanner.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>

#include <algorithm>
#include <cmath>
#include <utility>

namespace NavigationPresentation
{
bool State::setEdge(qsizetype edge)
{
    if (m_edge == edge)
        return false;
    m_edge = edge;
    return true;
}

bool State::advanceEdge(qsizetype edge)
{
    return setEdge(std::max(m_edge, edge));
}

bool State::setGuidance(QString guidance, bool arrived)
{
    if (m_guidance == guidance && !arrived)
        return false;
    m_guidance = std::move(guidance);
    return true;
}

bool State::setNavigation(QVariantMap navigation)
{
    if (m_navigation == navigation)
        return false;
    m_navigation = std::move(navigation);
    return true;
}

State::ResetChanges State::reset(bool guidanceActive)
{
    const bool guidance = guidanceActive || !m_guidance.isEmpty();
    const ResetChanges changes{guidance, guidance && m_edge != -1, guidance && !m_navigation.isEmpty()};
    if (guidance) {
        m_edge = -1;
        m_guidance.clear();
        m_navigation.clear();
    }
    return changes;
}

QString guidanceText(const RouteProgress::Update &progress, bool rerouting, bool aircraftProfile,
                     UnitFormatter::DistanceUnit distanceUnit)
{
    const auto distance = [distanceUnit](double value) { return UnitFormatter::distance(value, distanceUnit); };
    if (progress.arrived)
        return QCoreApplication::translate("RoutePlanner", "You have arrived.");
    if (rerouting)
        return QCoreApplication::translate("RoutePlanner", "Recalculating route…");
    if (progress.turnAround && !aircraftProfile)
        return QCoreApplication::translate("RoutePlanner", "Make a U-turn when possible.");
    if (progress.offRoute)
        return QCoreApplication::translate("RoutePlanner", "Off route");
    if (progress.instruction.isEmpty())
        return QCoreApplication::translate("RoutePlanner", "Destination in %1").arg(distance(progress.remaining));
    return QCoreApplication::translate("RoutePlanner", "%1 in %2 · %3 remaining")
        .arg(progress.instruction, distance(progress.nextTurn), distance(progress.remaining));
}

QVariantMap build(const RouteProvider::Route &route, const RouteProgress::Update &progress,
                  const QGeoPositionInfo &fix, bool guiding, bool rerouting,
                  bool trackUsesLinkedRoad, const Preferences &preferences)
{
    const auto distance = [&preferences](double value) {
        return UnitFormatter::distance(value, preferences.distanceUnit());
    };
    QVariantMap navigation;
    if (guiding) {
        const bool linkedRoad = progress.offRoute || rerouting || trackUsesLinkedRoad;
        navigation.insert(QStringLiteral("maximumSpeedUseLinkedRoad"), linkedRoad);
        const double maximumSpeed = route.maximumSpeedAt(progress.matchedEdge);
        if (!progress.arrived && std::isfinite(maximumSpeed) && maximumSpeed > 0)
            navigation.insert(QStringLiteral("maximumSpeed"), maximumSpeed);
    }
    if (!progress.arrived && progress.spokenStep >= 0) {
        const auto speed = fix.attribute(QGeoPositionInfo::GroundSpeed);
        if (std::isfinite(speed) && speed >= 0)
            navigation.insert(QStringLiteral("speed"), UnitFormatter::speed(speed, preferences.speedUnit(), preferences.fastProfile()));
        if (progress.offRoute || rerouting) {
            navigation.insert(QStringLiteral("turn"), QStringLiteral("OFFR"));
        } else {
            // An unnamed current road falls back to the next named road.
            for (const auto &road : route.roads) {
                if (progress.matchedEdge >= 0 && road.last > progress.matchedEdge
                    && !road.road.name.trimmed().isEmpty()) {
                    navigation.insert(QStringLiteral("streetName"), road.road.name);
                    break;
                }
            }
            const auto maximumSpeed = route.maximumSpeedAt(progress.matchedEdge);
            // Legacy parseSpeed() encodes maxspeed=none as 40 m/s.
            if (maximumSpeed > 0 && maximumSpeed != 40) {
                const bool exceeded = std::isfinite(speed) && speed > maximumSpeed + preferences.speedLimitTolerance() / 3.6;
                if (exceeded || preferences.alwaysShowSpeedLimit()) {
                    navigation.insert(QStringLiteral("speedLimit"),
                                      UnitFormatter::speedLimit(maximumSpeed, preferences.speedUnit(), false));
                    navigation.insert(QStringLiteral("speedLimitText"),
                                      UnitFormatter::speedLimit(maximumSpeed, preferences.speedUnit(), true));
                }
                if (exceeded)
                    navigation.insert(QStringLiteral("speedLimitAlert"), QStringLiteral("exceeded"));
                else if (std::isfinite(speed) && speed > maximumSpeed)
                    navigation.insert(QStringLiteral("speedLimitAlert"), QStringLiteral("warning"));
            }
            if (progress.immediateStep >= 0) {
                const auto &step = route.steps.at(progress.immediateStep);
                // Android AnnounceTimeDistances.tooFarToDisplayLanes().
                const double limit = step.skipSpeech ? 800 : 1200;
                if (!step.lanes.isEmpty() && progress.nextTurn <= limit) {
                    QVariantList lanes;
                    for (const auto &lane : step.lanes)
                        lanes.append(QVariantMap{{QStringLiteral("turns"), lane.turns},
                                                 {QStringLiteral("instructions"), RouteProvider::laneInstructions(lane)},
                                                 {QStringLiteral("recommended"), lane.recommended}});
                    navigation.insert(QStringLiteral("lanes"), lanes);
                    navigation.insert(QStringLiteral("laneDistance"), distance(progress.nextTurn));
                }
            }
            const auto nextIndex = progress.spokenStep;
            if (nextIndex < route.steps.size()) {
                const auto &next = route.steps.at(nextIndex);
                navigation.insert(QStringLiteral("turn"), next.turn);
                navigation.insert(QStringLiteral("instruction"), next.instruction);
                navigation.insert(QStringLiteral("turnDistance"), distance(progress.spokenDistance));
            }
            if (progress.followingStep >= 0) {
                const auto &after = route.steps.at(progress.followingStep);
                navigation.insert(QStringLiteral("followingTurn"), after.turn);
                navigation.insert(QStringLiteral("followingInstruction"), after.instruction);
                navigation.insert(QStringLiteral("followingDistance"),
                    progress.followingDistance < 0.5 ? RoutePlanner::tr("<%1").arg(distance(1))
                                                     : distance(progress.followingDistance));
            }
            if (progress.remaining > 20)
                navigation.insert(QStringLiteral("remaining"), distance(progress.remaining));
            if (progress.passedStops < route.stopIndices.size()) {
                navigation.insert(QStringLiteral("intermediateDistance"), distance(progress.remainingToStop));
                const auto intermediateSeconds = qRound64(progress.secondsToStop);
                if (intermediateSeconds > 0) {
                    const QLocale locale;
                    const auto eta = QDateTime::currentDateTime().addSecs(intermediateSeconds).time();
                    navigation.insert(QStringLiteral("intermediateArrival"), locale.toString(eta, QLocale::ShortFormat));
                    const int minutes = qMax(1, int(intermediateSeconds / 60));
                    navigation.insert(QStringLiteral("intermediateTimeLeft"), minutes < 60
                        ? RoutePlanner::tr("%n min", nullptr, minutes)
                        : RoutePlanner::tr("%1 h %2 min").arg(locale.toString(minutes / 60), locale.toString(minutes % 60)));
                }
            }
            const auto seconds = qRound64(progress.remainingSeconds);
            if (seconds > 0) {
                const QLocale locale;
                const auto eta = QDateTime::currentDateTime().addSecs(seconds).time();
                navigation.insert(QStringLiteral("arrival"), locale.toString(eta, QLocale::ShortFormat));
                const int minutes = qMax(1, int(seconds / 60));
                const auto duration = minutes < 60 ? RoutePlanner::tr("%n min", nullptr, minutes)
                    : RoutePlanner::tr("%1 h %2 min").arg(locale.toString(minutes / 60), locale.toString(minutes % 60));
                navigation.insert(QStringLiteral("timeLeft"), duration);
            }
        }
    }
    return navigation;
}
}
