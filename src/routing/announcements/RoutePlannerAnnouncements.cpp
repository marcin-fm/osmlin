#include "routing/RoutePlanner.h"

#include "routing/RouteAnnouncements.h"
#include "routing/RouteProvider.h"
#include "routing/presentation/RouteDuration.h"
#include "settings/UnitFormatter.h"

#include <QDateTime>
#include <QHash>
#include <QLocale>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
constexpr double arrivalDistanceFactors[] = {1.5, 1.0, 0.5, 0.25};

QString speakableExit(QString ref)
{
    ref.replace(u'-', u' ');
    ref.replace(u':', u' ');
    for (qsizetype i = ref.size() - 1; i > 0; --i)
        if (ref.at(i).isLetter() && ref.at(i - 1).isDigit())
            ref.insert(i, u' ');
    return ref;
}
}

double RoutePlanner::pointAnnouncementRadius(double speed, int seconds) const
{
    const double base = RouteProvider::profileSpeed(m_profile);
    return int(seconds * base * arrivalDistanceFactors[arrivalDistance()])
        * (std::isfinite(speed) ? std::max(base, speed) : base) / base;
}

double RoutePlanner::arrivalRadius() const
{
    const double base = std::round(std::max(12.0, RouteProvider::profileSpeed(m_profile) * 5));
    return int(base * arrivalDistanceFactors[arrivalDistance()]);
}

void RoutePlanner::announce(const RouteProgress::Update &originalProgress, const QGeoPositionInfo &fix, bool repeat)
{
    auto progress = originalProgress;
    const auto *directions = &m_route.steps;
    if (progress.guidanceStep >= 0 && m_progressSession.matcher().guidanceDirections()) {
        directions = &m_progressSession.matcher().guidanceDirections()->directions;
        progress.spokenStep = progress.guidanceStep;
        progress.spokenDistance = progress.guidanceDistance;
        progress.followingStep = progress.guidanceFollowingStep;
        progress.followingDistance = progress.guidanceFollowingDistance;
    }
    if (progress.spokenStep < 0)
        return;
    const bool destination = progress.spokenStep == directions->size();
    const auto *step = destination ? nullptr : &directions->at(progress.spokenStep);
    const bool keep = step && (step->turn == QStringLiteral("KL") || step->turn == QStringLiteral("KR"));
    const double speed = fix.attribute(QGeoPositionInfo::GroundSpeed);
    const auto now = QDateTime::currentMSecsSinceEpoch();
    const bool periodic = std::isfinite(progress.spokenDistance) && progress.spokenDistance > 0
        && keepInforming() > 0 && m_lastSpokenAt && now - *m_lastSpokenAt > qint64(keepInforming()) * 60'000
        && !voiceMuted() && voiceProvider() != QStringLiteral("disabled");
    const auto prompt = repeat ? RouteAnnouncements::repeat(progress.spokenDistance, speed, m_profile,
                                                             arrivalDistanceFactors[arrivalDistance()])
        : periodic ? RouteAnnouncements::Continue
        : m_announcements.update(progress.spokenStep, progress.spokenDistance, speed, m_profile, keep,
                                 arrivalDistanceFactors[arrivalDistance()]);
    if (prompt == RouteAnnouncements::Now)
        m_deviationRepeatAfter = 0;
    if (voiceMuted() || voiceProvider() == QStringLiteral("disabled") || prompt == RouteAnnouncements::None)
        return;
    const auto distance = formatDistance(progress.spokenDistance);
    const auto *following = progress.followingStep >= 0
        && RouteAnnouncements::includesFollowingTurn(prompt, progress.followingDistance, speed, m_profile,
                                                      arrivalDistanceFactors[arrivalDistance()])
        ? &directions->at(progress.followingStep) : nullptr;
    const bool followingIntermediate = prompt == RouteAnnouncements::Now && step
        && step->turn != QLatin1String("C") && progress.guidanceStep >= 0
        && m_progressSession.matcher().guidanceDirections() && progress.followingStep >= 0
        && m_progressSession.matcher().guidanceDirections()->stopDirections.contains(progress.followingStep)
        && directions->at(progress.followingStep).turn == QLatin1String("C")
        && RouteAnnouncements::includesFollowingTurn(prompt, progress.followingDistance / 1.2, 0, m_profile);
    const auto lastSpokenStep = step && std::none_of(directions->cbegin() + progress.spokenStep + 1,
        directions->cend(), [](const auto &direction) { return !direction.skipSpeech; });
    const double destinationDistance = std::max(0.0, progress.remaining - progress.spokenDistance);
    const bool followingDestination = prompt == RouteAnnouncements::Now && step && lastSpokenStep
        && step->turn != QLatin1String("C") && progress.followingStep < 0
        && destinationDistance > 0
        && RouteAnnouncements::includesFollowingTurn(prompt, destinationDistance / 1.2, 0, m_profile);
    const bool intermediateTurnArrival = progress.guidanceIntermediate && step
        && step->turn != QLatin1String("C")
        && m_announcements.intermediateTurnArrival(progress.spokenStep, progress.spokenDistance, m_profile, prompt, repeat);
    const bool straightIntermediate = progress.guidanceIntermediate && step && step->turn == QLatin1String("C");
    const bool straightArrival = straightIntermediate
        && m_announcements.intermediateStraightArrival(progress.spokenStep, prompt, repeat);
    if (!turnByTurnDirections() && prompt != RouteAnnouncements::Continue) {
        // Android suppresses maneuvers, not arrival announcements. Straight
        // intermediate arrivals also retain the independently spoken distance.
        if (straightArrival) {
            const auto text = tr("Continue for %1, then arrive at the intermediate destination.").arg(distance);
            if (voiceProvider().startsWith(QLatin1String("recorded:"))) {
                emit speakCommands(text, {
                    QVariantMap{{QStringLiteral("name"), QStringLiteral("go_ahead")},
                                {QStringLiteral("args"), QVariantList{progress.spokenDistance, QVariantMap{}}}},
                    QVariantMap{{QStringLiteral("name"), QStringLiteral("and_arrive_intermediate")},
                                {QStringLiteral("args"), QVariantList{QString()}}}
                });
            } else {
                emit speak(text);
            }
        } else if (intermediateTurnArrival || followingIntermediate) {
            announceCommand(tr("Arrive at the intermediate destination."),
                            QStringLiteral("and_arrive_intermediate"), {QString()});
        }
        return;
    }
    const bool straightApproach = straightIntermediate && prompt == RouteAnnouncements::Approach
        && following && following->turn != QLatin1String("C");
    if (straightIntermediate && (prompt == RouteAnnouncements::Prepare || prompt == RouteAnnouncements::Approach)
        && !straightArrival && !straightApproach)
        return;
    const auto savedStep = step ? std::optional<RouteProvider::Step>(*step) : std::nullopt;
    const auto savedFollowing = following ? std::optional<RouteProvider::Step>(*following) : std::nullopt;
    QString currentRef, currentName;
    if (progress.matchedEdge >= 0) {
        for (const auto &span : m_route.roads) {
            if (span.first <= progress.matchedEdge && progress.matchedEdge < span.last) {
                currentRef = span.ref;
                currentName = span.road.name;
                break;
            }
        }
    }
    const bool namesEnabled = speakStreetNames();
    const bool exitsEnabled = speakExitNumbers();
    const auto followingDistance = formatDistance(followingDestination ? destinationDistance : progress.followingDistance);
    const auto render = [savedStep, savedFollowing, currentRef, currentName, namesEnabled, exitsEnabled,
                         followingDistance, distance, prompt, destination, followingIntermediate, followingDestination,
                         intermediateTurnArrival, straightIntermediate, straightArrival, progress](const QString &locale) {
    const auto *step = savedStep ? &*savedStep : nullptr;
    const auto *following = savedFollowing ? &*savedFollowing : nullptr;
    const auto spokenInstruction = [&](const RouteProvider::Step *turn) {
        if (!turn)
            return QString();
        const auto street = namesEnabled
            ? RouteAnnouncements::spokenStreet(turn->streetRef, turn->streetName, locale)
            : QString();
        auto instruction = turn->instruction;
        if (exitsEnabled && !turn->exitRef.isEmpty())
            instruction = tr("%1 toward exit %2").arg(instruction, speakableExit(turn->exitRef));
        return street.isEmpty() ? instruction : tr("%1 onto %2").arg(instruction, street);
    };
    QString message;
    switch (prompt) {
    case RouteAnnouncements::Continue:
        message = tr("Continue for %1.").arg(distance);
        if (step && exitsEnabled && !step->exitRef.isEmpty())
            message = tr("Continue for %1. Then %2.").arg(distance, spokenInstruction(step));
        else if (step && namesEnabled) {
            const auto street = RouteAnnouncements::spokenStreet(step->streetRef, step->streetName, locale);
            if (!street.isEmpty())
                message = tr("Continue for %1 toward %2.").arg(distance, street);
            else {
                const auto current = RouteAnnouncements::spokenStreet(currentRef, currentName, locale);
                if (!current.isEmpty())
                    message = tr("Continue for %1 on %2.").arg(distance, current);
            }
        }
        break;
    case RouteAnnouncements::Prepare:
    case RouteAnnouncements::Approach:
        if (straightIntermediate && !following) {
            if (straightArrival)
                message = tr("Continue for %1, then arrive at the intermediate destination.").arg(distance);
            break;
        }
        if (destination) {
            message = tr("Destination in %1.").arg(distance);
            break;
        }
        message = straightIntermediate ? tr("Continue for %1.").arg(distance)
                                       : tr("In %1: %2.").arg(distance, spokenInstruction(step));
        if (following) {
            const auto &turn = following->turn;
            if (turn == QStringLiteral("TL") || turn == QStringLiteral("TSLL") || turn == QStringLiteral("TSHL")
                || turn == QStringLiteral("TU") || turn == QStringLiteral("KL")) {
                message = straightIntermediate ? tr("Continue for %1. Then bear left.").arg(distance)
                                               : tr("In %1: %2. Then bear left.").arg(distance, spokenInstruction(step));
            } else if (turn == QStringLiteral("TR") || turn == QStringLiteral("TSLR") || turn == QStringLiteral("TSHR")
                       || turn == QStringLiteral("TRU") || turn == QStringLiteral("KR")) {
                message = straightIntermediate ? tr("Continue for %1. Then bear right.").arg(distance)
                                               : tr("In %1: %2. Then bear right.").arg(distance, spokenInstruction(step));
            }
        }
        if (intermediateTurnArrival || straightArrival)
            message += tr(" Then arrive at the intermediate destination.");
        break;
    case RouteAnnouncements::Now:
        if (!step)
            break;
        if (following && following->turn != QStringLiteral("C") && following->turn != QStringLiteral("TRU")) {
            const auto next = spokenInstruction(following);
            if (!next.isEmpty())
                return tr("%1. Then in %2: %3.").arg(spokenInstruction(step), followingDistance, next);
        }
        if (followingIntermediate)
            return tr("%1. Continue for %2, then arrive at the intermediate destination.")
                .arg(spokenInstruction(step), followingDistance);
        if (followingDestination)
            return tr("%1. Continue for %2, then arrive at the destination.")
                .arg(spokenInstruction(step), followingDistance);
        if (step->turn != QStringLiteral("C"))
            return spokenInstruction(step);
        break;
    case RouteAnnouncements::None:
        break;
    }
    return message;
    };
    const auto text = render(QLocale().name());
    if (!text.isEmpty()) {
        const QHash<QString, QString> turns{{QStringLiteral("TL"), QStringLiteral("left")},
            {QStringLiteral("TR"), QStringLiteral("right")}, {QStringLiteral("TSLL"), QStringLiteral("left_sl")},
            {QStringLiteral("TSLR"), QStringLiteral("right_sl")}, {QStringLiteral("TSHL"), QStringLiteral("left_sh")},
            {QStringLiteral("TSHR"), QStringLiteral("right_sh")}, {QStringLiteral("KL"), QStringLiteral("left_keep")},
            {QStringLiteral("KR"), QStringLiteral("right_keep")}};
        const auto command = [](const QString &name, const QVariantList &args = {}) -> QVariant {
            return QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("args"), args}};
        };
        const auto maneuver = [&](const RouteProvider::Step *target, double metres, bool prepare, bool allowExit = true) -> QVariant {
            if (!target)
                return {};
            const auto code = target->turn;
            if (allowExit && turns.contains(code) && !prepare && speakExitNumbers() && !target->exitRef.isEmpty()) {
                const QString exitString = speakableExit(target->exitRef);
                qsizetype digits = 0;
                while (digits < target->exitRef.size() && target->exitRef.at(digits).isDigit())
                    ++digits;
                bool ok = false;
                const int number = target->exitRef.left(digits).toInt(&ok);
                // The English recorded package only contains ordinal clips for
                // exits 1–17; do not silently drop unsupported exit numbers.
                if (!ok || number < 1 || number > 17 || digits != target->exitRef.size())
                    return {};
                return command(QStringLiteral("take_exit"),
                               {turns.value(code), metres, exitString, ok ? number : -1, QVariantMap{}});
            }
            if (code == QLatin1String("C") && !prepare)
                return command(QStringLiteral("go_ahead"), {metres, QVariantMap{}});
            if (turns.contains(code))
                return command(prepare ? QStringLiteral("prepare_turn") : QStringLiteral("turn"),
                               {turns.value(code), metres, QVariantMap{}});
            if (code == QLatin1String("TU") || code == QLatin1String("TRU"))
                return command(prepare ? QStringLiteral("prepare_make_ut") : QStringLiteral("make_ut"),
                               {metres, QVariantMap{}});
            if (code.startsWith(QLatin1String("RNDB")) || code.startsWith(QLatin1String("RNLB"))) {
                bool ok = false;
                const int exit = code.mid(4).toInt(&ok);
                if (ok && exit > 0)
                    return command(prepare ? QStringLiteral("prepare_roundabout") : QStringLiteral("roundabout"),
                                   prepare ? QVariantList{metres, exit, QVariantMap{}}
                                           : QVariantList{metres, target->turnAngle, exit, QVariantMap{}});
            }
            return {};
        };
        QVariantList commands;
        if (prompt == RouteAnnouncements::Continue) {
            commands << command(QStringLiteral("go_ahead"), {progress.spokenDistance, QVariantMap{}});
            if (step && speakExitNumbers() && !step->exitRef.isEmpty()) {
                const auto exit = maneuver(step, -1, false);
                if (exit.isValid())
                    commands << command(QStringLiteral("then")) << exit;
                else
                    commands.clear();
            }
        } else if (straightArrival && !straightApproach)
            commands << command(QStringLiteral("go_ahead"), {progress.spokenDistance, QVariantMap{}})
                     << command(QStringLiteral("and_arrive_intermediate"), {QString()});
        else if (destination)
            commands << command(QStringLiteral("go_ahead"), {progress.spokenDistance, QVariantMap{}})
                     << command(QStringLiteral("and_arrive_destination"), {QString()});
        else if (const auto first = maneuver(step, prompt == RouteAnnouncements::Now ? -1 : progress.spokenDistance,
                                             prompt == RouteAnnouncements::Prepare); first.isValid()) {
            commands << first;
            if (followingIntermediate || followingDestination) {
                commands << command(QStringLiteral("then"))
                         << command(QStringLiteral("go_ahead"), {followingDestination ? destinationDistance
                                                                                     : progress.followingDistance, QVariantMap{}})
                         << command(followingIntermediate ? QStringLiteral("and_arrive_intermediate")
                                                          : QStringLiteral("and_arrive_destination"), {QString()});
            } else if (following && !(prompt == RouteAnnouncements::Now
                                      && (following->turn == QLatin1String("TRU")
                                          || following->turn == QLatin1String("C")))) {
                QVariant next;
                if (prompt == RouteAnnouncements::Now)
                    next = maneuver(following, progress.followingDistance, false, false);
                else if (turns.value(following->turn).startsWith(QLatin1String("left")) || following->turn == QLatin1String("TU"))
                    next = command(QStringLiteral("bear_left"), {QVariantMap{}});
                else if (turns.value(following->turn).startsWith(QLatin1String("right")) || following->turn == QLatin1String("TRU"))
                    next = command(QStringLiteral("bear_right"), {QVariantMap{}});
                if (next.isValid())
                    commands << command(QStringLiteral("then")) << next;
                else {
                    bool validExit = false;
                    const int exit = following->turn.mid(4).toInt(&validExit);
                    const bool roundabout = (following->turn.startsWith(QLatin1String("RNDB"))
                                             || following->turn.startsWith(QLatin1String("RNLB")))
                        && validExit && exit > 0;
                    if (prompt != RouteAnnouncements::Approach
                        || (!roundabout && following->turn != QLatin1String("C")))
                        commands.clear();
                }
            }
        }
        if ((intermediateTurnArrival || (straightArrival && straightApproach)) && !commands.isEmpty())
            commands << command(QStringLiteral("and_arrive_intermediate"), {QString()});
        const QPointer<RoutePlanner> alive(this);
        const auto previousRenderer = std::move(m_maneuverRenderer);
        m_maneuverRenderer = render;
        if (voiceProvider().startsWith(QLatin1String("recorded:")) && !commands.isEmpty())
            emit speakCommands(text, commands);
        else
            emit speak(text);
        if (alive)
            m_maneuverRenderer = previousRenderer;
    }
}

QSet<qsizetype> RoutePlanner::duplicateAlarmIndexes() const
{
    if (m_alarmIndex.points.isSharedWith(m_route.points) && m_alarmIndex.alarms.isSharedWith(m_route.alarms))
        return m_alarmIndex.duplicates;
    m_alarmIndex = {m_route.points, m_route.alarms, {}};
    // Android groups cameras together and railway crossings separately,
    // comparing each candidate with the last accepted alarm in its group.
    auto &duplicates = m_alarmIndex.duplicates;
    std::optional<QGeoCoordinate> previousCamera;
    std::optional<QGeoCoordinate> previousRailway;
    for (qsizetype index = 0; index < m_route.alarms.size(); ++index) {
        const auto &alarm = m_route.alarms.at(index);
        const bool camera = alarm.type == RouteProvider::AlarmType::SpeedCamera
            || alarm.type == RouteProvider::AlarmType::RedLightCamera;
        const bool railway = alarm.type == RouteProvider::AlarmType::RailwayCrossing;
        if ((!camera && !railway) || alarm.first < 0 || alarm.last < alarm.first
            || alarm.last >= m_route.points.size())
            continue;
        const auto point = m_route.points.at(alarm.first);
        const QGeoCoordinate location(point.y(), point.x());
        if (!location.isValid())
            continue;
        auto &previous = camera ? previousCamera : previousRailway;
        if (previous && previous->distanceTo(location) < (camera ? 150.0 : 50.0))
            duplicates.insert(index);
        else
            previous = location;
    }
    return duplicates;
}

void RoutePlanner::announceWarnings(const RouteProgress::Update &progress, const QGeoPositionInfo &fix)
{
    if (progress.matchedEdge < 0)
        return;

    const int warnings = spokenWarnings();
    const bool audible = !voiceMuted() && voiceProvider() != QStringLiteral("disabled");
    const auto timestamp = fix.timestamp().toMSecsSinceEpoch();
    const double speed = fix.attribute(QGeoPositionInfo::GroundSpeed);
    const double limit = m_route.maximumSpeedAt(progress.matchedEdge);
    if (audible && (warnings & SpeedLimit) && limit > 0 && limit != 40
        && fix.hasAttribute(QGeoPositionInfo::GroundSpeed)
        && std::isfinite(speed) && speed > limit + speedLimitTolerance() / 3.6
        && m_announcements.speedingWarningDue(timestamp)) {
        // Android's speed alarm uses mph for imperial speed preferences and
        // km/h otherwise; its second argument remains metres per second.
        const auto unit = speedUnit();
        const bool imperial = unit == UnitFormatter::MilesPerHour || unit == UnitFormatter::MinutesPerMile
            || unit == UnitFormatter::Knots;
        const QPointer<RoutePlanner> alive(this);
        const auto revision = m_positionRevision;
        const auto publication = m_resultPublication;
        const auto generation = m_guidanceGeneration;
        announceCommand(tr("Speed limit: %1.").arg(UnitFormatter::speedLimit(limit, unit, true)),
                         QStringLiteral("speed_alarm"), {qRound(limit * 3.6 / (imperial ? 1.6 : 1.0)), speed});
        if (!alive || alive->m_positionRevision != revision || alive->m_resultPublication != publication
            || alive->m_guidanceGeneration != generation)
            return;
    }

    const double defaultSpeed = RouteProvider::profileSpeed(m_profile);
    const double approachSpeed = std::isfinite(speed) ? std::max(defaultSpeed, speed) : defaultSpeed;
    const auto alarmRadius = [&](int seconds) {
        return int(seconds * defaultSpeed * arrivalDistanceFactors[arrivalDistance()]) * approachSpeed / defaultSpeed;
    };
    const double longRadius = alarmRadius(12);
    const double shortRadius = alarmRadius(7);
    const auto &alarms = m_route.alarms;
    const auto duplicateAlarms = duplicateAlarmIndexes();
    QStringList messages;
    QVariantList alertCommands;
    using AlarmType = RouteProvider::AlarmType;
    for (auto index = m_nextAlarm; index < alarms.size(); ++index) {
        const auto &alarm = alarms.at(index);
        if (m_seenAlarms.contains(index))
            continue;
        if (duplicateAlarms.contains(index)) {
            m_seenAlarms.insert(index);
            continue;
        }
        if (alarm.first < 0 || alarm.last < alarm.first || alarm.last >= m_route.points.size()) {
            m_seenAlarms.insert(index);
            continue;
        }
        if (alarm.last <= progress.matchedEdge
            || (alarm.type == AlarmType::Tunnel && alarm.terminalTunnel && alarm.first < progress.currentNode)) {
            m_seenAlarms.insert(index);
            continue;
        }
        if (alarm.type == AlarmType::Tunnel && !alarm.terminalTunnel && alarm.first > progress.currentNode
            && alarm.last > progress.currentNode)
            continue;
        const double distance = m_progressSession.matcher().distanceToPoint(progress, alarm.first);
        if (distance > longRadius)
            break;
        const bool shortWarning = alarm.type == AlarmType::TrafficCalming || alarm.type == AlarmType::Hazard;
        const bool roundaboutPedestrian = alarm.type == AlarmType::PedestrianCrossing && index > 0
            && progress.immediateStep >= 0 && progress.immediateStep < m_route.steps.size()
            && (m_route.steps.at(progress.immediateStep).turn.startsWith(QLatin1String("RNDB"))
                || m_route.steps.at(progress.immediateStep).turn.startsWith(QLatin1String("RNLB")));
        if ((shortWarning || roundaboutPedestrian) && distance > shortRadius)
            continue;
        m_seenAlarms.insert(index);

        int preference = TrafficWarnings;
        switch (alarm.type) {
        case AlarmType::SpeedCamera:
        case AlarmType::RedLightCamera:
            preference = Cameras;
            break;
        case AlarmType::PedestrianCrossing:
            preference = Pedestrians;
            break;
        case AlarmType::Tunnel:
            preference = Tunnels;
            break;
        default:
            break;
        }
        if (!audible || !(warnings & preference))
            continue;
        if (shortWarning) {
            auto prior = m_recentAlarms.find(alarm.type);
            if (prior != m_recentAlarms.end()) {
                if (timestamp < prior->second)
                    prior->second = timestamp;
                const auto [point, time] = *prior;
                const auto location = m_route.points.at(alarm.first);
                const auto previous = m_route.points.at(point);
                if (timestamp - time < 30'000 || QGeoCoordinate(location.y(), location.x())
                        .distanceTo({previous.y(), previous.x()}) <= shortRadius)
                    continue;
            }
        }
        // WaypointHelper marks all eligible alarms announced, then dispatches
        // only the first approach alarm in this location update.
        if (!messages.isEmpty())
            continue;
        if (shortWarning)
            m_recentAlarms.insert(alarm.type, {alarm.first, timestamp});
        messages.append(tr("Attention: %1.").arg(RouteProvider::alarmName(alarm.type)));
        QString type;
        switch (alarm.type) {
        case AlarmType::SpeedCamera: type = QStringLiteral("SPEED_CAMERA"); break;
        case AlarmType::RedLightCamera: type = QStringLiteral("RED_LIGHT_CAMERA"); break;
        case AlarmType::Stop: type = QStringLiteral("STOP"); break;
        case AlarmType::TollBooth: type = QStringLiteral("TOLL_BOOTH"); break;
        case AlarmType::BorderControl: type = QStringLiteral("BORDER_CONTROL"); break;
        case AlarmType::TrafficCalming: type = QStringLiteral("TRAFFIC_CALMING"); break;
        case AlarmType::Hazard: type = QStringLiteral("HAZARD"); break;
        case AlarmType::RailwayCrossing: type = QStringLiteral("RAILWAY"); break;
        case AlarmType::PedestrianCrossing: type = QStringLiteral("PEDESTRIAN"); break;
        case AlarmType::Tunnel: type = QStringLiteral("TUNNEL"); break;
        }
        alertCommands << QVariantMap{{QStringLiteral("name"), QStringLiteral("attention")},
                                     {QStringLiteral("args"), QVariantList{type}}};
    }
    while (m_seenAlarms.remove(m_nextAlarm))
        ++m_nextAlarm;
    if (!messages.isEmpty()) {
        const auto text = messages.join(QLatin1Char(' '));
        if (voiceProvider().startsWith(QLatin1String("recorded:")))
            emit speakCommands(text, alertCommands);
        else
            emit speak(text);
    }
}

void RoutePlanner::resetRouteWarnings()
{
    m_turnAroundAnnounced = false;
    m_nextAlarm = 0;
    m_seenAlarms.clear();
    m_recentAlarms.clear();
}

void RoutePlanner::announceRoute(bool recalculated)
{
    if (voiceMuted() || voiceProvider() == QStringLiteral("disabled") || m_route.distance <= 0
        || (recalculated && !(spokenWarnings() & RouteRecalculation)))
        return;

    const auto distance = formatDistance(m_route.distance);
    const auto duration = RoutePresentation::formatDuration(m_route.duration);
    announceCommand(recalculated ? tr("Route recalculated. %1, %2.").arg(distance, duration)
                                  : tr("Route calculated. %1, %2.").arg(distance, duration),
                    recalculated ? QStringLiteral("route_recalc") : QStringLiteral("route_new_calc"),
                    {m_route.distance, qRound(m_route.duration)});
}

void RoutePlanner::announceCommand(const QString &text, const QString &name, const QVariantList &args)
{
    if (voiceProvider().startsWith(QLatin1String("recorded:")))
        emit speakCommands(text, {QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("args"), args}}});
    else
        emit speak(text);
}

void RoutePlanner::announceDeviation(const RouteProgress::Update &progress, qint64 timestamp)
{
    if (!(spokenWarnings() & RouteDeviation) || voiceMuted()
        || voiceProvider() == QStringLiteral("disabled") || progress.matchedEdge < 0)
        return;

    const double threshold = 20 * RouteProvider::profileSpeed(m_profile)
        * (2 - arrivalDistanceFactors[arrivalDistance()]);
    if (progress.distanceFromRoute > threshold) {
        if (m_deviationRepeatAfter && timestamp < m_deviationAnnouncedAt) {
            m_deviationAnnouncedAt = timestamp;
            return;
        }
        if (m_deviationRepeatAfter
            && quint64(timestamp) - quint64(m_deviationAnnouncedAt) <= quint64(m_deviationRepeatAfter))
            return;
        if (!m_deviationRepeatAfter) {
            m_deviationRepeatAfter = 60'000;
        } else {
            // Java's long *= 2.5 converts through double, then saturates on overflow.
            const double next = double(m_deviationRepeatAfter) * 2.5;
            const auto max = std::numeric_limits<qint64>::max();
            m_deviationRepeatAfter = next >= double(max) ? max : qint64(next);
        }
        m_deviationAnnouncedAt = timestamp;
        announceCommand(tr("You are %1 off route.").arg(formatDistance(progress.distanceFromRoute)),
                        QStringLiteral("off_route"), {progress.distanceFromRoute});
    } else if (m_deviationRepeatAfter && progress.distanceFromRoute < 0.3 * threshold) {
        m_deviationRepeatAfter = 0;
        announceCommand(tr("You are back on the route."), QStringLiteral("back_on_route"));
    }
}
