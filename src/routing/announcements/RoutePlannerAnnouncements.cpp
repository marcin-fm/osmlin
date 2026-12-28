#include "routing/RoutePlanner.h"

#include "routing/announcements/RouteAnnouncements.h"
#include "routing/RouteProvider.h"
#include "routing/presentation/RouteDuration.h"
#include "settings/UnitFormatter.h"

#include <QDateTime>
#include <QHash>
#include <QLocale>
#include <QStringList>

#include <algorithm>
#include <cmath>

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

const QHash<QString, QString> turns{{QStringLiteral("TL"), QStringLiteral("left")},
            {QStringLiteral("TR"), QStringLiteral("right")}, {QStringLiteral("TSLL"), QStringLiteral("left_sl")},
            {QStringLiteral("TSLR"), QStringLiteral("right_sl")}, {QStringLiteral("TSHL"), QStringLiteral("left_sh")},
            {QStringLiteral("TSHR"), QStringLiteral("right_sh")}, {QStringLiteral("KL"), QStringLiteral("left_keep")},
            {QStringLiteral("KR"), QStringLiteral("right_keep")}};

enum class Bearing { Neither, Left, Right };

Bearing bearing(const QString &turn)
{
    const auto name = turns.value(turn);
    if (name.startsWith(QLatin1String("left")) || turn == QLatin1String("TU"))
        return Bearing::Left;
    if (name.startsWith(QLatin1String("right")) || turn == QLatin1String("TRU"))
        return Bearing::Right;
    return Bearing::Neither;
}

QVariant command(const QString &name, const QVariantList &args = {})
{
    return QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("args"), args}};
}

QVariant maneuver(const RouteProvider::Step *target, double metres, bool prepare, bool exitsEnabled)
{
    if (!target)
        return {};
    const auto code = target->turn;
    if (exitsEnabled && turns.contains(code) && !prepare && !target->exitRef.isEmpty()) {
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
}

// A renderer can outlive the route that produced it. Both voice backends
// must use the same maneuver snapshot, even during nested announcements.
struct ManeuverSpeech {
    std::optional<RouteProvider::Step> savedStep;
    std::optional<RouteProvider::Step> savedFollowing;
    QString currentRef;
    QString currentName;
    bool namesEnabled;
    bool exitsEnabled;
    QString followingDistance;
    QString distance;
    RouteAnnouncements::Prompt prompt;
    bool destination;
    bool followingIntermediate;
    bool followingDestination;
    bool intermediateTurnArrival;
    bool straightIntermediate;
    bool straightArrival;
    bool straightApproach;
    double destinationDistance;
    RouteProgress::Update progress;

    QString operator()(const QString &locale) const;
    QVariantList recordedCommands() const;
};

QString ManeuverSpeech::operator()(const QString &locale) const
{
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
            instruction = RoutePlanner::tr("%1 toward exit %2").arg(instruction, speakableExit(turn->exitRef));
        return street.isEmpty() ? instruction : RoutePlanner::tr("%1 onto %2").arg(instruction, street);
    };
    QString message;
    switch (prompt) {
    case RouteAnnouncements::Continue:
        message = RoutePlanner::tr("Continue for %1.").arg(distance);
        if (step && exitsEnabled && !step->exitRef.isEmpty())
            message = RoutePlanner::tr("Continue for %1. Then %2.").arg(distance, spokenInstruction(step));
        else if (step && namesEnabled) {
            const auto street = RouteAnnouncements::spokenStreet(step->streetRef, step->streetName, locale);
            if (!street.isEmpty())
                message = RoutePlanner::tr("Continue for %1 toward %2.").arg(distance, street);
            else {
                const auto current = RouteAnnouncements::spokenStreet(currentRef, currentName, locale);
                if (!current.isEmpty())
                    message = RoutePlanner::tr("Continue for %1 on %2.").arg(distance, current);
            }
        }
        break;
    case RouteAnnouncements::Prepare:
    case RouteAnnouncements::Approach:
        if (straightIntermediate && !following) {
            if (straightArrival)
                message = RoutePlanner::tr("Continue for %1, then arrive at the intermediate destination.").arg(distance);
            break;
        }
        if (destination) {
            message = RoutePlanner::tr("Destination in %1.").arg(distance);
            break;
        }
        message = straightIntermediate ? RoutePlanner::tr("Continue for %1.").arg(distance)
                                       : RoutePlanner::tr("In %1: %2.").arg(distance, spokenInstruction(step));
        if (following) {
            const auto side = bearing(following->turn);
            if (side == Bearing::Left) {
                message = straightIntermediate ? RoutePlanner::tr("Continue for %1. Then bear left.").arg(distance)
                                               : RoutePlanner::tr("In %1: %2. Then bear left.").arg(distance, spokenInstruction(step));
            } else if (side == Bearing::Right) {
                message = straightIntermediate ? RoutePlanner::tr("Continue for %1. Then bear right.").arg(distance)
                                               : RoutePlanner::tr("In %1: %2. Then bear right.").arg(distance, spokenInstruction(step));
            }
        }
        if (intermediateTurnArrival || straightArrival)
            message += RoutePlanner::tr(" Then arrive at the intermediate destination.");
        break;
    case RouteAnnouncements::Now:
        if (!step)
            break;
        if (following && following->turn != QStringLiteral("C") && following->turn != QStringLiteral("TRU")) {
            const auto next = spokenInstruction(following);
            if (!next.isEmpty())
                return RoutePlanner::tr("%1. Then in %2: %3.").arg(spokenInstruction(step), followingDistance, next);
        }
        if (followingIntermediate)
            return RoutePlanner::tr("%1. Continue for %2, then arrive at the intermediate destination.")
                .arg(spokenInstruction(step), followingDistance);
        if (followingDestination)
            return RoutePlanner::tr("%1. Continue for %2, then arrive at the destination.")
                .arg(spokenInstruction(step), followingDistance);
        if (step->turn != QStringLiteral("C"))
            return spokenInstruction(step);
        break;
    case RouteAnnouncements::None:
        break;
    }
    return message;
}

QVariantList ManeuverSpeech::recordedCommands() const
{
    const auto *step = savedStep ? &*savedStep : nullptr;
    const auto *following = savedFollowing ? &*savedFollowing : nullptr;
    QVariantList commands;
    if (prompt == RouteAnnouncements::Continue) {
        commands << command(QStringLiteral("go_ahead"), {progress.spokenDistance, QVariantMap{}});
        if (step && exitsEnabled && !step->exitRef.isEmpty()) {
            const auto exit = maneuver(step, -1, false, exitsEnabled);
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
                                         prompt == RouteAnnouncements::Prepare, exitsEnabled); first.isValid()) {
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
            else if (bearing(following->turn) == Bearing::Left)
                next = command(QStringLiteral("bear_left"), {QVariantMap{}});
            else if (bearing(following->turn) == Bearing::Right)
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
    return commands;
}
}

double RoutePlanner::pointAnnouncementRadius(double speed, int seconds) const
{
    const double base = RouteProvider::profileSpeed(m_profileTransaction.router());
    return int(seconds * base * arrivalDistanceFactors[arrivalDistance()])
        * (std::isfinite(speed) ? std::max(base, speed) : base) / base;
}

double RoutePlanner::arrivalRadius() const
{
    const double base = std::round(std::max(12.0, RouteProvider::profileSpeed(m_profileTransaction.router()) * 5));
    return int(base * arrivalDistanceFactors[arrivalDistance()]);
}

void RoutePlanner::announce(const RouteProgress::Update &originalProgress, const QGeoPositionInfo &fix, bool repeat)
{
    auto progress = originalProgress;
    const auto *directions = &m_result.m_route.steps;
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
    const auto prompt = repeat ? RouteAnnouncements::repeat(progress.spokenDistance, speed, m_profileTransaction.router(),
                                                             arrivalDistanceFactors[arrivalDistance()])
        : periodic ? RouteAnnouncements::Continue
        : m_announcements.update(progress.spokenStep, progress.spokenDistance, speed, m_profileTransaction.router(), keep,
                                 arrivalDistanceFactors[arrivalDistance()]);
    if (prompt == RouteAnnouncements::Now)
        m_deviationAnnouncements.reset();
    if (voiceMuted() || voiceProvider() == QStringLiteral("disabled") || prompt == RouteAnnouncements::None)
        return;
    const auto distance = formatDistance(progress.spokenDistance);
    const auto *following = progress.followingStep >= 0
        && RouteAnnouncements::includesFollowingTurn(prompt, progress.followingDistance, speed, m_profileTransaction.router(),
                                                      arrivalDistanceFactors[arrivalDistance()])
        ? &directions->at(progress.followingStep) : nullptr;
    const bool followingIntermediate = prompt == RouteAnnouncements::Now && step
        && step->turn != QLatin1String("C") && progress.guidanceStep >= 0
        && m_progressSession.matcher().guidanceDirections() && progress.followingStep >= 0
        && m_progressSession.matcher().guidanceDirections()->stopDirections.contains(progress.followingStep)
        && directions->at(progress.followingStep).turn == QLatin1String("C")
        && RouteAnnouncements::includesFollowingTurn(prompt, progress.followingDistance / 1.2, 0, m_profileTransaction.router());
    const auto lastSpokenStep = step && std::none_of(directions->cbegin() + progress.spokenStep + 1,
        directions->cend(), [](const auto &direction) { return !direction.skipSpeech; });
    const double destinationDistance = std::max(0.0, progress.remaining - progress.spokenDistance);
    const bool followingDestination = prompt == RouteAnnouncements::Now && step && lastSpokenStep
        && step->turn != QLatin1String("C") && progress.followingStep < 0
        && destinationDistance > 0
        && RouteAnnouncements::includesFollowingTurn(prompt, destinationDistance / 1.2, 0, m_profileTransaction.router());
    const bool intermediateTurnArrival = progress.guidanceIntermediate && step
        && step->turn != QLatin1String("C")
        && m_announcements.intermediateTurnArrival(progress.spokenStep, progress.spokenDistance, m_profileTransaction.router(), prompt, repeat);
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
        for (const auto &span : m_result.m_route.roads) {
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
    const ManeuverSpeech render{
        savedStep, savedFollowing, currentRef, currentName, namesEnabled, exitsEnabled,
        followingDistance, distance, prompt, destination, followingIntermediate, followingDestination,
        intermediateTurnArrival, straightIntermediate, straightArrival, straightApproach,
        destinationDistance, progress
    };
    const auto text = render(QLocale().name());
    if (!text.isEmpty()) {
        const auto commands = render.recordedCommands();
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
    return m_alarmGuidance.duplicateIndexes(m_result.m_route);
}

void RoutePlanner::announceWarnings(const RouteProgress::Update &progress, const QGeoPositionInfo &fix)
{
    if (progress.matchedEdge < 0)
        return;

    const int warnings = spokenWarnings();
    const bool audible = !voiceMuted() && voiceProvider() != QStringLiteral("disabled");
    const auto timestamp = fix.timestamp().toMSecsSinceEpoch();
    const double speed = fix.attribute(QGeoPositionInfo::GroundSpeed);
    const double limit = m_result.m_route.maximumSpeedAt(progress.matchedEdge);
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
        const auto generation = m_calculationLifecycle.live().publication();
        announceCommand(tr("Speed limit: %1.").arg(UnitFormatter::speedLimit(limit, unit, true)),
                         QStringLiteral("speed_alarm"), {qRound(limit * 3.6 / (imperial ? 1.6 : 1.0)), speed});
        if (!alive || alive->m_positionRevision != revision || alive->m_resultPublication != publication
            || alive->m_calculationLifecycle.live().publication() != generation)
            return;
    }

    const double defaultSpeed = RouteProvider::profileSpeed(m_profileTransaction.router());
    const double approachSpeed = std::isfinite(speed) ? std::max(defaultSpeed, speed) : defaultSpeed;
    const auto alarmRadius = [&](int seconds) {
        return int(seconds * defaultSpeed * arrivalDistanceFactors[arrivalDistance()]) * approachSpeed / defaultSpeed;
    };
    const double longRadius = alarmRadius(12);
    const double shortRadius = alarmRadius(7);
    const auto selected = m_alarmGuidance.update(m_result.m_route, m_progressSession.matcher(), progress, timestamp,
        longRadius, shortRadius, {audible, bool(warnings & TrafficWarnings), bool(warnings & Cameras),
                                  bool(warnings & Pedestrians), bool(warnings & Tunnels)});
    if (!selected)
        return;
    using AlarmType = RouteProvider::AlarmType;
    const auto text = tr("Attention: %1.").arg(RouteProvider::alarmName(*selected));
    QString type;
    switch (*selected) {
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
    if (voiceProvider().startsWith(QLatin1String("recorded:")))
        emit speakCommands(text, {QVariantMap{{QStringLiteral("name"), QStringLiteral("attention")},
                                              {QStringLiteral("args"), QVariantList{type}}}});
    else
        emit speak(text);
}

void RoutePlanner::resetRouteWarnings()
{
    m_turnAroundAnnounced = false;
    m_alarmGuidance.reset();
}

void RoutePlanner::announceRoute(bool recalculated)
{
    if (voiceMuted() || voiceProvider() == QStringLiteral("disabled") || m_result.m_route.distance <= 0
        || (recalculated && !(spokenWarnings() & RouteRecalculation)))
        return;

    const auto distance = formatDistance(m_result.m_route.distance);
    const auto duration = RoutePresentation::formatDuration(m_result.m_route.duration);
    announceCommand(recalculated ? tr("Route recalculated. %1, %2.").arg(distance, duration)
                                  : tr("Route calculated. %1, %2.").arg(distance, duration),
                    recalculated ? QStringLiteral("route_recalc") : QStringLiteral("route_new_calc"),
                    {m_result.m_route.distance, qRound(m_result.m_route.duration)});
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

    const double threshold = 20 * RouteProvider::profileSpeed(m_profileTransaction.router())
        * (2 - arrivalDistanceFactors[arrivalDistance()]);
    const auto event = m_deviationAnnouncements.update(progress.distanceFromRoute, threshold, timestamp);
    if (event == RouteDeviationAnnouncements::OffRoute) {
        announceCommand(tr("You are %1 off route.").arg(formatDistance(progress.distanceFromRoute)),
                        QStringLiteral("off_route"), {progress.distanceFromRoute});
    } else if (event == RouteDeviationAnnouncements::BackOnRoute) {
        announceCommand(tr("You are back on the route."), QStringLiteral("back_on_route"));
    }
}
