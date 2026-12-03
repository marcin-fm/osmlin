#include "NavigationInfo.h"

#include "settings/ApplicationProfiles.h"
#include "location/MapLocation.h"
#include "RoutePlanner.h"
#include "settings/UnitFormatter.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QSettings>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>

namespace {
struct HapticPulse {
    double amplitude = 0;
    uint milliseconds = 0;
};

QDBusArgument &operator<<(QDBusArgument &argument, const HapticPulse &pulse)
{
    argument.beginStructure();
    argument << pulse.amplitude << pulse.milliseconds;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, HapticPulse &pulse)
{
    argument.beginStructure();
    argument >> pulse.amplitude >> pulse.milliseconds;
    argument.endStructure();
    return argument;
}

void vibrateForDirection(NavigationInfo *context, int inclination, int opposite)
{
    const auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
        return;
    static const auto patternType = [] {
        qDBusRegisterMetaType<HapticPulse>();
        return qDBusRegisterMetaType<QList<HapticPulse>>();
    }();
    Q_UNUSED(patternType);
    QList<HapticPulse> pattern;
    if (inclination == opposite)
        pattern = {{1, 200}};
    else if (inclination < opposite)
        pattern = {{1, 60}};
    else
        pattern = {{1, 20}, {0, 80}, {1, 20}};

    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.sigxcpu.Feedback"),
        QStringLiteral("/org/sigxcpu/Feedback"), QStringLiteral("org.sigxcpu.Feedback.Haptic"),
        QStringLiteral("Vibrate"));
    message << QStringLiteral("osmlin") << QVariant::fromValue(pattern);
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(message), context);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, context, [bus, watcher, context] {
        const QDBusPendingReply<> reply = *watcher;
        watcher->deleteLater();
        if (!reply.isError() || !context->enabled() || !context->directionHaptics() || !context->hasTarget())
            return;
        // feedbackd on Phosh provides themed events rather than arbitrary pulse patterns.
        auto fallback = QDBusMessage::createMethodCall(QStringLiteral("org.sigxcpu.Feedback"),
            QStringLiteral("/org/sigxcpu/Feedback"), QStringLiteral("org.sigxcpu.Feedback"),
            QStringLiteral("TriggerFeedback"));
        fallback << QStringLiteral("osmlin") << QStringLiteral("button-pressed")
                 << QVariantMap{{QStringLiteral("profile"), QStringLiteral("quiet")}} << -1;
        bus.asyncCall(fallback);
    });
}

bool hasCourse(const QGeoPositionInfo &fix)
{
    const auto speed = fix.attribute(QGeoPositionInfo::GroundSpeed);
    return fix.isValid() && std::isfinite(speed) && speed >= 0.5
        && std::isfinite(fix.attribute(QGeoPositionInfo::Direction));
}

int directionSector(double angle, int count)
{
    const auto normalized = std::remainder(angle, 360.0);
    const auto magnitude = qRound(std::abs(normalized) * count / 360.0);
    return (count + (normalized < 0 ? -magnitude : magnitude)) % count;
}
}

NavigationInfo::NavigationInfo(MapLocation &location, ApplicationProfiles &profiles, QSettings &settings)
    : m_location(location)
    , m_profiles(profiles)
    , m_settings(settings)
    , m_accessibilityActive(QAccessible::isActive())
{
    QAccessible::installActivationObserver(this);
    m_directionPlayer.setAudioOutput(&m_directionOutput);
    connect(&profiles, &ApplicationProfiles::activeChanged, this, &NavigationInfo::loadProfile);
    connect(&profiles, &ApplicationProfiles::unitsChanged, this, &NavigationInfo::statusChanged);
    // Let route matching consume this fix before looking up its next instruction.
    connect(&location, &MapLocation::fixChanged, this, &NavigationInfo::updatePosition, Qt::QueuedConnection);
    connect(&m_compass, &QCompass::readingChanged, this, [this] {
        const auto *reading = m_compass.reading();
        if (reading)
            updateHeading(reading->azimuth());
    });
    connect(&m_compass, &QCompass::sensorError, this, [this](int) {
        updateHeading(std::numeric_limits<double>::quiet_NaN());
    });
    connect(&m_compass, &QCompass::activeChanged, this, [this] {
        if (!m_compass.isActive())
            updateHeading(std::numeric_limits<double>::quiet_NaN());
    });
    connect(this, &NavigationInfo::enabledChanged, this, &NavigationInfo::updateCompass);
    loadProfile();
}

void NavigationInfo::updateHeading(double heading)
{
    if (!std::isfinite(heading)) {
        if (m_heading) {
            m_heading.reset();
            m_targetAligned = false;
            emit statusChanged();
        }
        return;
    }
    m_heading = heading;
    updateDirectionFeedback(m_location.fix());
    emit statusChanged();
}

NavigationInfo::~NavigationInfo()
{
    QAccessible::removeActivationObserver(this);
}

void NavigationInfo::setRoutePlanner(RoutePlanner *planner)
{
    if (m_planner == planner)
        return;
    if (m_planner)
        disconnect(m_planner, nullptr, this, nullptr);
    m_planner = planner;
    if (planner) {
        connect(planner, &RoutePlanner::nextTargetChanged, this, &NavigationInfo::updateTarget);
        connect(planner, &RoutePlanner::profileChanged, this, &NavigationInfo::statusChanged);
        connect(planner, &QObject::destroyed, this, &NavigationInfo::updateTarget);
    }
    updateTarget();
}

bool NavigationInfo::enabled() const
{
    return m_pluginEnabled && (m_mode == On || (m_mode == System && m_accessibilityActive));
}

void NavigationInfo::accessibilityActiveChanged(bool active)
{
    if (QThread::currentThread() != thread()) {
        QMetaObject::invokeMethod(this, [this, active] { accessibilityActiveChanged(active); }, Qt::QueuedConnection);
        return;
    }
    const bool previouslyEnabled = enabled();
    m_accessibilityActive = active;
    if (!enabled())
        setAutomatic(false);
    if (enabled() != previouslyEnabled)
        emit enabledChanged();
}

void NavigationInfo::setPluginEnabled(bool enabled)
{
    if (m_pluginEnabled == enabled)
        return;
    const bool previouslyEnabled = this->enabled();
    m_pluginEnabled = enabled;
    if (!enabled)
        setAutomatic(false);
    if (this->enabled() != previouslyEnabled)
        emit enabledChanged();
}

QString NavigationInfo::key(const char *setting) const
{
    return QStringLiteral("profiles/%1/accessibility/%2").arg(m_profiles.active(), QString::fromLatin1(setting));
}

void NavigationInfo::loadProfile()
{
    const bool previouslyEnabled = enabled();
    const int savedMode = m_settings.value(key("mode"), System).toInt();
    m_mode = savedMode >= System && savedMode <= Off ? Mode(savedMode) : System;
    m_clockDirections = m_settings.value(key("clockDirections"), false).toBool();
    m_smartAnnouncements = m_settings.value(key("smartAnnouncements"), true).toBool();
    m_directionHaptics = m_settings.value(key("directionHaptics"), false).toBool();
    m_directionAudio = m_settings.value(key("directionAudio"), false).toBool();
    m_directionPlayer.stop();
    m_targetAligned = false;
    const int savedAnnouncementSeconds = m_settings.value(key("announcementSeconds"), 10).toInt();
    m_announcementSeconds = isAnnouncementIntervalSupported(savedAnnouncementSeconds)
        ? savedAnnouncementSeconds : 10;
    if (!enabled())
        setAutomatic(false);
    resetAnnouncement();
    updateCompass();
    emit settingsChanged();
    emit statusChanged();
    if (enabled() != previouslyEnabled)
        emit enabledChanged();
}

void NavigationInfo::setMode(Mode mode)
{
    if (mode < System || mode > Off || m_mode == mode)
        return;
    const bool previouslyEnabled = enabled();
    m_mode = mode;
    m_settings.setValue(key("mode"), int(mode));
    if (!enabled())
        setAutomatic(false);
    resetAnnouncement();
    emit settingsChanged();
    if (enabled() != previouslyEnabled)
        emit enabledChanged();
}

void NavigationInfo::setClockDirections(bool clock)
{
    if (m_clockDirections == clock)
        return;
    m_clockDirections = clock;
    m_targetAligned = false;
    m_settings.setValue(key("clockDirections"), clock);
    resetAnnouncement();
    emit settingsChanged();
    emit statusChanged();
}

void NavigationInfo::setSmartAnnouncements(bool smart)
{
    if (m_smartAnnouncements == smart)
        return;
    m_smartAnnouncements = smart;
    m_settings.setValue(key("smartAnnouncements"), smart);
    emit settingsChanged();
}

void NavigationInfo::setDirectionHaptics(bool enabled)
{
    if (m_directionHaptics == enabled)
        return;
    m_directionHaptics = enabled;
    m_targetAligned = false;
    m_settings.setValue(key("directionHaptics"), enabled);
    updateCompass();
    emit settingsChanged();
}

void NavigationInfo::setDirectionAudio(bool enabled)
{
    if (m_directionAudio == enabled)
        return;
    m_directionAudio = enabled;
    m_settings.setValue(key("directionAudio"), enabled);
    updateCompass();
    emit settingsChanged();
}

void NavigationInfo::setAnnouncementSeconds(int seconds)
{
    if (!isAnnouncementIntervalSupported(seconds) || m_announcementSeconds == seconds)
        return;
    m_announcementSeconds = seconds;
    m_settings.setValue(key("announcementSeconds"), seconds);
    resetAnnouncement();
    emit settingsChanged();
}

bool NavigationInfo::isAnnouncementIntervalSupported(int seconds)
{
    static constexpr int intervals[]{5, 10, 15, 20, 30, 45, 60, 90, 120, 180, 300};
    return std::find(std::begin(intervals), std::end(intervals), seconds) != std::end(intervals);
}

void NavigationInfo::setAutomatic(bool automatic)
{
    if (m_automatic == automatic || (automatic && (!enabled() || !hasTarget())))
        return;
    m_automatic = automatic;
    resetAnnouncement();
    emit automaticChanged();
}

void NavigationInfo::listenToCompass(bool listen)
{
    m_listenToCompass = listen;
    updateCompass();
}

void NavigationInfo::updateCompass()
{
    const bool feedback = enabled() && (m_directionHaptics || m_directionAudio) && hasTarget();
    if (!feedback || !m_directionAudio)
        m_directionPlayer.stop();
    if (!feedback)
        m_targetAligned = false;
    const bool listen = m_listenToCompass || feedback;
    m_compass.setActive(listen);
    if (!listen && m_heading) {
        m_heading.reset();
        emit statusChanged();
    }
}

void NavigationInfo::updateTarget()
{
    const auto target = m_planner ? m_planner->accessibilityDestination() : QGeoCoordinate();
    if (m_target == target)
        return;
    m_target = target;
    m_targetAligned = false;
    updateCompass();
    if (!hasTarget())
        setAutomatic(false);
    resetAnnouncement();
    emit statusChanged();
}

QString NavigationInfo::cardinalDirection(double bearing)
{
    static const char *const names[]{
        QT_TR_NOOP("north"), QT_TR_NOOP("north-northeast"), QT_TR_NOOP("northeast"), QT_TR_NOOP("east-northeast"),
        QT_TR_NOOP("east"), QT_TR_NOOP("east-southeast"), QT_TR_NOOP("southeast"), QT_TR_NOOP("south-southeast"),
        QT_TR_NOOP("south"), QT_TR_NOOP("south-southwest"), QT_TR_NOOP("southwest"), QT_TR_NOOP("west-southwest"),
        QT_TR_NOOP("west"), QT_TR_NOOP("west-northwest"), QT_TR_NOOP("northwest"), QT_TR_NOOP("north-northwest"),
    };
    return tr(names[directionSector(bearing, std::size(names))]);
}

QString NavigationInfo::relativeDirection(int sector) const
{
    static const char *const sidewise[]{
        QT_TR_NOOP("straight ahead"), QT_TR_NOOP("ahead to the right"), QT_TR_NOOP("to the right"),
        QT_TR_NOOP("behind to the right"), QT_TR_NOOP("behind"), QT_TR_NOOP("behind to the left"),
        QT_TR_NOOP("to the left"), QT_TR_NOOP("ahead to the left"),
    };
    return m_clockDirections ? tr("towards %1 o’clock").arg(sector ? sector : 12) : tr(sidewise[sector]);
}

int NavigationInfo::relativeSector(double bearing, double heading) const
{
    return directionSector(bearing - heading, m_clockDirections ? 12 : 8);
}

QString NavigationInfo::targetDirection() const
{
    const auto fix = m_location.fix();
    if (!fix.isValid() || !hasTarget())
        return {};
    const auto coordinate = fix.coordinate();
    const auto bearing = coordinate.azimuthTo(m_target);
    const auto distance = UnitFormatter::distance(coordinate.distanceTo(m_target), m_profiles.distanceUnit());
    QString direction;
    if (hasCourse(fix))
        direction = relativeDirection(relativeSector(bearing, fix.attribute(QGeoPositionInfo::Direction)));
    else if (m_heading)
        direction = relativeDirection(relativeSector(bearing, *m_heading));
    else
        direction = tr("towards %1").arg(cardinalDirection(bearing));
    return tr("%1 %2").arg(distance, direction);
}

QString NavigationInfo::requestNavigationHint()
{
    if (!enabled())
        return {};
    if (!hasTarget()) {
        const auto message = tr("No destination");
        emit announce(message);
        return message;
    }
    if (m_planner && m_planner->guiding()) {
        const auto navigation = m_planner->navigation();
        const auto instruction = navigation.value(QStringLiteral("instruction")).toString();
        if (!instruction.isEmpty()) {
            const auto distance = navigation.value(QStringLiteral("turnDistance")).toString();
            const auto message = distance.isEmpty() ? instruction : tr("In %1, %2").arg(distance, instruction);
            emit announce(message);
            return message;
        }
    }
    const auto direction = targetDirection();
    const auto message = direction.isEmpty() ? tr("No location information") : direction;
    emit announce(message);
    return message;
}

QStringList NavigationInfo::status() const
{
    const auto fix = m_location.fix();
    if (!fix.isValid())
        return {};
    QStringList lines;
    const auto direction = targetDirection();
    if (!direction.isEmpty())
        lines.append(direction);
    const auto speed = fix.attribute(QGeoPositionInfo::GroundSpeed);
    const auto course = fix.attribute(QGeoPositionInfo::Direction);
    const auto accuracy = fix.attribute(QGeoPositionInfo::HorizontalAccuracy);
    const auto altitude = fix.coordinate().altitude();
    if (std::isfinite(speed) && speed >= 0) {
        auto value = UnitFormatter::speed(speed, m_profiles.speedUnit(), m_planner && m_planner->fastProfile());
        if (!value.isEmpty()) {
            if (std::isfinite(course))
                value = tr("%1 %2").arg(value, cardinalDirection(course));
            lines.append(value);
        }
    }
    if (std::isfinite(accuracy) && accuracy >= 0)
        lines.append(tr("Accuracy: %1").arg(UnitFormatter::distance(accuracy, m_profiles.distanceUnit())));
    if (std::isfinite(altitude))
        lines.append(tr("Altitude: %1").arg(UnitFormatter::altitude(altitude, m_profiles.altitudeUnit())));
    return lines;
}

void NavigationInfo::updatePosition()
{
    emit statusChanged();
    const auto fix = m_location.fix();
    if (!fix.isValid())
        m_targetAligned = false;
    if (!m_automatic || !enabled() || !hasTarget())
        return;
    if (!hasCourse(fix)) {
        m_lastSector = -1;
        return;
    }
    if (m_announcement.isValid() && m_announcement.elapsed() < m_announcementSeconds * 1000)
        return;
    const int sector = relativeSector(fix.coordinate().azimuthTo(m_target), fix.attribute(QGeoPositionInfo::Direction));
    if (m_smartAnnouncements && sector == m_lastSector)
        return;
    m_lastSector = sector;
    m_announcement.start();
    emit announce(targetDirection());
}

void NavigationInfo::updateDirectionFeedback(const QGeoPositionInfo &fix)
{
    if (!enabled() || (!m_directionHaptics && !m_directionAudio) || !hasTarget() || !fix.isValid()) {
        m_targetAligned = false;
        return;
    }
    const auto target = m_planner ? m_planner->accessibilityDirectionTarget() : QGeoCoordinate();
    if (m_feedbackTarget != target) {
        m_feedbackTarget = target;
        m_targetAligned = false;
    }
    if (!m_heading || !target.isValid()) {
        m_targetAligned = false;
        return;
    }
    const int sector = relativeSector(fix.coordinate().azimuthTo(target), *m_heading);
    const bool aligned = sector == 0;
    if (m_targetAligned && !aligned) {
        const int opposite = m_clockDirections ? 6 : 4;
        if (m_directionHaptics)
            vibrateForDirection(this, sector, opposite);
        if (m_directionAudio) {
            QString file;
            if (sector == opposite)
                file = QStringLiteral("direction_notification.ogg");
            else if (sector < opposite)
                file = QStringLiteral("inclination_left.ogg");
            else
                file = QStringLiteral("inclination_right.ogg");
            const QUrl source(QStringLiteral("qrc:/direction-sounds/") + file);
            m_directionPlayer.stop();
            m_directionPlayer.setSource(source);
            m_directionPlayer.play();
            emit directionCueRequested(source);
        }
    }
    m_targetAligned = aligned;
}

void NavigationInfo::resetAnnouncement()
{
    m_lastSector = -1;
    m_announcement.invalidate();
}
