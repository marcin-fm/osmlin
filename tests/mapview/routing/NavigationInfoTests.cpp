#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "fixtures/MapDownloadFixtures.h"
#include "location/MapLocation.h"
#include "map/MapView.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "mapview/routing/TimedGpxFixture.h"
#include "mapview/routing/TrackTargetTest.h"
#include "offline-maps/MapCatalog.h"
#include "plugins/BundledPlugins.h"
#include "routing/NavigationInfo.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProgress.h"
#include "routing/RouteProvider.h"
#include "routing/announcements/RecordedVoice.h"
#include "settings/ApplicationProfiles.h"
#include "tracks/TrackStartPointFinder.h"

#include <QAccessible>
#include <QByteArray>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QPromise>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/Utilities.h>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace MapViewTestSupport;

namespace {
class TestHaptics : public QDBusVirtualObject {
public:
    QString introspect(const QString &) const override { return {}; }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        if (message.interface() == QStringLiteral("org.sigxcpu.Feedback")
            && message.member() == QStringLiteral("TriggerFeedback")) {
            fallbackCalls.append(message.arguments());
            connection.send(message.createReply(QVariant::fromValue(uint(1))));
            return true;
        }
        if (message.interface() != QStringLiteral("org.sigxcpu.Feedback.Haptic")
            || message.member() != QStringLiteral("Vibrate"))
            return false;
        if (rejectHaptics) {
            connection.send(message.createErrorReply(QStringLiteral("org.freedesktop.DBus.Error.UnknownMethod"),
                                                     QStringLiteral("Haptic interface unavailable")));
            return true;
        }
        const auto arguments = message.arguments();
        if (message.signature() != QStringLiteral("sa(du)") || arguments.size() != 2)
            return false;
        applications.append(arguments.first().toString());
        const auto pattern = arguments.last().value<QDBusArgument>();
        QList<QPair<double, uint>> pulses;
        pattern.beginArray();
        while (!pattern.atEnd()) {
            double amplitude;
            uint milliseconds;
            pattern.beginStructure();
            pattern >> amplitude >> milliseconds;
            pattern.endStructure();
            pulses.append({amplitude, milliseconds});
        }
        pattern.endArray();
        patterns.append(pulses);
        connection.send(message.createReply());
        return true;
    }

    QStringList applications;
    QList<QList<QPair<double, uint>>> patterns;
    QList<QVariantList> fallbackCalls;
    bool rejectHaptics = false;
};
}

void MapViewTest::announcesNavigationInformation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    RoutePlanner planner;
    NavigationInfo info(location, profiles, settings);
    info.setRoutePlanner(&planner);
    info.setMode(NavigationInfo::On);
    QVERIFY(!info.enabled());
    info.setPluginEnabled(true);
    QVERIFY(info.enabled());
    QCOMPARE(info.announcementSeconds(), 10);
    QVERIFY(info.status().isEmpty());
    QSignalSpy announcements(&info, &NavigationInfo::announce);
    QCOMPARE(info.requestNavigationHint(), QStringLiteral("No destination"));
    QCOMPARE(announcements.takeFirst().first().toString(), QStringLiteral("No destination"));
    QVERIFY(location.startUpdates());

    planner.beginTo(QPointF(0.01, 0), {});
    QVERIFY(info.hasTarget());
    QCOMPARE(info.requestNavigationHint(), QStringLiteral("No location information"));
    QCOMPARE(announcements.takeFirst().first().toString(), QStringLiteral("No location information"));
    info.setAutomatic(true);
    info.setAnnouncementSeconds(5);
    source->report({}, 1, 5, -1, 0);
    QTRY_COMPARE(info.status().size(), 4);
    QVERIFY(info.status().first().endsWith(QStringLiteral("towards east")));
    QVERIFY(planner.quickActionPoint(QPointF(0, 0.01), 3));
    QCOMPARE(planner.nextTarget(), QGeoCoordinate(0.01, 0));
    QCOMPARE(planner.accessibilityDestination(), QGeoCoordinate(0, 0.01));
    QCOMPARE(planner.accessibilityDirectionTarget(), QGeoCoordinate(0, 0.01));
    QVERIFY(info.status().first().endsWith(QStringLiteral("towards east")));
    QCOMPARE(info.requestNavigationHint(), info.status().first());
    QCOMPARE(announcements.takeFirst().first().toString(), info.status().first());
    QCOMPARE(announcements.size(), 0);

    source->report({}, 2, 5, 0);
    QTRY_COMPARE(announcements.size(), 1);
    QVERIFY(announcements.first().first().toString().endsWith(QStringLiteral("to the right")));
    source->report({}, 3, 5, 90);
    QCoreApplication::processEvents();
    QCOMPARE(announcements.size(), 1);
    QTest::qWait(5000);
    source->report({}, 4, 5, 0);
    QCoreApplication::processEvents();
    QCOMPARE(announcements.size(), 1);
    source->report({}, 5, 5, 90);
    QTRY_COMPARE(announcements.size(), 2);
    QVERIFY(announcements.last().first().toString().endsWith(QStringLiteral("straight ahead")));

    // Disabling and restarting automatic announcements resets the throttle.
    info.setAutomatic(false);
    info.setAutomatic(true);
    info.setSmartAnnouncements(false);
    source->report({}, 6, 5, 90);
    QTRY_COMPARE(announcements.size(), 3);
    source->report({}, 7, 5, 90);
    QCoreApplication::processEvents();
    QCOMPARE(announcements.size(), 3);
    info.setPluginEnabled(false);
    QVERIFY(!info.automatic());
    source->report({}, 8, 5, 90);
    QCoreApplication::processEvents();
    QCOMPARE(announcements.size(), 3);
    info.setPluginEnabled(true);

    info.setClockDirections(true);
    QVERIFY(info.status().first().endsWith(QStringLiteral("towards 12 o’clock")));
    planner.clear();
    QVERIFY(!info.hasTarget());
    QVERIFY(!info.automatic());
    QVERIFY(!info.status().first().contains(QStringLiteral("o’clock")));

    const auto originalProfile = profiles.active();
    profiles.setActive(originalProfile == QStringLiteral("car") ? QStringLiteral("bicycle") : QStringLiteral("car"));
    QCOMPARE(info.mode(), NavigationInfo::System);
    QVERIFY(!info.clockDirections());
    QCOMPARE(info.announcementSeconds(), 10);
    const int announcementIntervals[]{5, 10, 15, 20, 30, 45, 60, 90, 120, 180, 300};
    for (const int seconds : announcementIntervals) {
        info.setAnnouncementSeconds(seconds);
        QCOMPARE(info.announcementSeconds(), seconds);
    }
    info.setAnnouncementSeconds(7);
    QCOMPARE(info.announcementSeconds(), 300);
    profiles.setActive(originalProfile);
    QCOMPARE(info.announcementSeconds(), 5);
    info.setAnnouncementSeconds(300);
    profiles.setActive(originalProfile == QStringLiteral("car") ? QStringLiteral("bicycle") : QStringLiteral("car"));
    QCOMPARE(info.announcementSeconds(), 300);
    profiles.setActive(originalProfile);
    QCOMPARE(info.mode(), NavigationInfo::On);
    QVERIFY(info.clockDirections());
    QCOMPARE(info.announcementSeconds(), 300);
    planner.beginTo(QPointF(0.01, 0), {});
    info.setAutomatic(true);
    QVERIFY(info.automatic());
    info.setMode(NavigationInfo::Off);
    QVERIFY(!info.automatic());
    QVERIFY(!info.enabled());
    QVERIFY(info.requestNavigationHint().isEmpty());
}

void MapViewTest::vibratesWhenLeavingAccessibleHeading()
{
    const auto serviceName = QStringLiteral("org.sigxcpu.Feedback");
    const auto connectionName = QStringLiteral("osmlin-test-haptics");
    auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, connectionName);
    const auto closeBus = qScopeGuard([&] { QDBusConnection::disconnectFromBus(connectionName); });
    if (!bus.isConnected() || !bus.registerService(serviceName))
        QSKIP("A private D-Bus session is required for the haptics test.");
    TestHaptics haptics;
    QVERIFY(bus.registerVirtualObject(QStringLiteral("/org/sigxcpu/Feedback"), &haptics));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    auto *source = new TestPositionSource;
    MapLocation location(source);
    RoutePlanner planner;
    NavigationInfo info(location, profiles, settings);
    info.setRoutePlanner(&planner);
    info.setMode(NavigationInfo::On);
    info.setPluginEnabled(true);
    QVERIFY(location.startUpdates());
    planner.beginTo(QPointF(0.01, 0), {});

    QVERIFY(!info.directionHaptics());
    QVERIFY(!info.directionAudio());
    info.setDirectionHaptics(true);
    info.setDirectionAudio(true);
    QSignalSpy cues(&info, &NavigationInfo::directionCueRequested);
    using Pattern = QList<QPair<double, uint>>;
    const QPointF origin(0, 0);
    QSignalSpy statusUpdates(&info, &NavigationInfo::statusChanged);
    source->report(origin, 1, 5, 90);
    QTRY_VERIFY(!statusUpdates.isEmpty());
    QVERIFY(info.hasTarget());
    info.updateHeading(90);
    QVERIFY(info.headingAvailable());
    info.updateHeading(std::numeric_limits<double>::quiet_NaN());
    QVERIFY(!info.headingAvailable());
    info.updateHeading(180);
    QCOMPARE(cues.size(), 0);
    info.updateHeading(90);
    statusUpdates.clear();
    source->report(origin, 2, 5, 180);
    QTRY_VERIFY(!statusUpdates.isEmpty());
    QCOMPARE(cues.size(), 0);
    info.updateHeading(180);
    QTRY_COMPARE(haptics.patterns.size(), 1);
    QCOMPARE(cues.size(), 1);
    QCOMPARE(cues.at(0).at(0).toUrl().fileName(), QStringLiteral("inclination_right.ogg"));
    QCOMPARE(haptics.patterns.last(), (Pattern{{1, 20}, {0, 80}, {1, 20}}));
    info.updateHeading(180);
    QCOMPARE(cues.size(), 1);
    info.updateHeading(90);
    info.updateHeading(0);
    QTRY_COMPARE(haptics.patterns.size(), 2);
    QCOMPARE(cues.size(), 2);
    QCOMPARE(cues.at(1).at(0).toUrl().fileName(), QStringLiteral("inclination_left.ogg"));
    QCOMPARE(haptics.patterns.last(), (Pattern{{1, 60}}));
    info.updateHeading(90);
    info.updateHeading(270);
    QTRY_COMPARE(haptics.patterns.size(), 3);
    QCOMPARE(cues.size(), 3);
    QCOMPARE(cues.at(2).at(0).toUrl().fileName(), QStringLiteral("direction_notification.ogg"));
    QCOMPARE(haptics.patterns.last(), (Pattern{{1, 200}}));
    QCOMPARE(haptics.applications, QStringList(3, QStringLiteral("osmlin")));
    haptics.rejectHaptics = true;
    info.updateHeading(90);
    info.updateHeading(0);
    QTRY_COMPARE(haptics.fallbackCalls.size(), 1);
    const auto fallback = haptics.fallbackCalls.first();
    QCOMPARE(fallback.size(), 4);
    QCOMPARE(fallback.at(0).toString(), QStringLiteral("osmlin"));
    QCOMPARE(fallback.at(1).toString(), QStringLiteral("button-pressed"));
    QCOMPARE(qdbus_cast<QVariantMap>(fallback.at(2).value<QDBusArgument>()).value(QStringLiteral("profile")).toString(),
             QStringLiteral("quiet"));
    QCOMPARE(fallback.at(3).toInt(), -1);
    QCOMPARE(cues.size(), 4);
    info.setMode(NavigationInfo::Off);
    info.updateHeading(90);
    info.updateHeading(0);
    QCOMPARE(cues.size(), 4);
    info.setMode(NavigationInfo::On);

    // A changed target must be aligned afresh before any cue is emitted.
    haptics.rejectHaptics = false;
    planner.beginTo(QPointF(0, 0.01), {});
    info.updateHeading(180);
    QCOMPARE(cues.size(), 4);
    info.updateHeading(0);
    info.updateHeading(90);
    QTRY_COMPARE(cues.size(), 5);
    QCOMPARE(cues.last().first().toUrl().fileName(), QStringLiteral("inclination_right.ogg"));

    const auto original = profiles.active();
    profiles.setActive(original == QStringLiteral("car") ? QStringLiteral("bicycle") : QStringLiteral("car"));
    QVERIFY(!info.directionHaptics());
    QVERIFY(!info.directionAudio());
    profiles.setActive(original);
    QVERIFY(info.directionHaptics());
    QVERIFY(info.directionAudio());

    // Android follows the next maneuver while guiding, and the final destination
    // otherwise. A new maneuver must be aligned before it can trigger feedback.
    planner.m_result.m_route = {{{0, 0}, {0.01, 0}, {0.01, 0.01}},
                       {{{0.01, 0}, QStringLiteral("Turn left"), 100, 1},
                        {{0.01, 0.01}, QStringLiteral("Arrive"), 100, 2}}};
    planner.m_planning.targets.m_end = {0.01, 0.01};
    planner.m_planning.targets.m_destinationSet = true;
    planner.m_state = RoutePlanner::Ready;
    planner.startGuidance();
    planner.m_progressSession.latest().immediateStep = 0;
    QCOMPARE(planner.accessibilityDirectionTarget(), QGeoCoordinate(0, 0.01));
    const auto previousCues = cues.size();
    info.updateHeading(90);
    info.updateHeading(180);
    QTRY_COMPARE(cues.size(), previousCues + 1);
    planner.m_progressSession.latest().immediateStep = 1;
    info.updateHeading(180);
    QCOMPARE(cues.size(), previousCues + 1);
    const auto nextBearing = location.fix().coordinate().azimuthTo(planner.accessibilityDirectionTarget());
    info.updateHeading(nextBearing);
    info.updateHeading(nextBearing + 90);
    QTRY_COMPARE(cues.size(), previousCues + 2);
    planner.stopGuidance();
    QCOMPARE(planner.accessibilityDirectionTarget(), QGeoCoordinate(0.01, 0.01));
}

void MapViewTest::opensNavigationInformationWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings);
    const auto id = QStringLiteral("osmand.accessibility");
    auto *source = new TestPositionSource;
    MapLocation location(source);
    NavigationInfo info(location, profiles, settings);
    info.setMode(NavigationInfo::On);

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("navigationInfo"), QVariant::fromValue(&info)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    auto *action = window->findChild<QObject *>(QStringLiteral("navigationInfoAction"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("navigationInfoDialog"));
    auto *accessibility = window->findChild<QObject *>(QStringLiteral("navigationAccessibility"));
    QVERIFY(map && action && dialog && accessibility);
    QSignalSpy passiveAnnouncements(accessibility, SIGNAL(announcementRequested(QString)));
    QVERIFY(passiveAnnouncements.isValid());
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    info.setRoutePlanner(map->routePlanner());
    map->routePlanner()->setVoiceProvider(QStringLiteral("disabled"));
    auto *mapAccessible = QAccessible::queryAccessibleInterface(map);
    QVERIFY(mapAccessible);
    QSignalSpy mapHints(&info, &NavigationInfo::announce);
    QVERIFY(mapHints.isValid());
    QCOMPARE(mapAccessible->role(), QAccessible::Pane);
    QCOMPARE(mapAccessible->text(QAccessible::Name), QStringLiteral("Map"));
    QCOMPARE(mapAccessible->text(QAccessible::Description), QString());
    if (auto *actions = mapAccessible->actionInterface())
        actions->doAction(QAccessibleActionInterface::pressAction());
    QCOMPARE(mapHints.size(), 0);
    QVERIFY(!action->property("visible").toBool());
    QVERIFY(plugins.setEnabled(id, true));
    QTRY_VERIFY(action->property("visible").toBool());
    QTRY_COMPARE(mapAccessible->role(), QAccessible::Button);
    QCOMPARE(mapAccessible->text(QAccessible::Name), QStringLiteral("Map"));
    QCOMPARE(mapAccessible->text(QAccessible::Description),
             QStringLiteral("Activate to announce navigation information."));
    auto *mapActions = mapAccessible->actionInterface();
    QVERIFY(mapActions);
    QVERIFY(mapActions->actionNames().contains(QAccessibleActionInterface::pressAction()));
    mapActions->doAction(QAccessibleActionInterface::pressAction());
    QTRY_COMPARE(mapHints.size(), 1);
    QCOMPARE(mapHints.first().first().toString(), QStringLiteral("No destination"));
    QVERIFY(plugins.setEnabled(id, false));
    QTRY_COMPARE(mapAccessible->role(), QAccessible::Pane);
    QCOMPARE(mapAccessible->text(QAccessible::Description), QString());
    mapActions->doAction(QAccessibleActionInterface::pressAction());
    QCOMPARE(mapHints.size(), 1);
    QVERIFY(plugins.setEnabled(id, true));
    QTRY_VERIFY(action->property("visible").toBool());
    passiveAnnouncements.clear();
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(source->starts, 1);
    auto *noLocation = window->findChild<QObject *>(QStringLiteral("navigationLocationUnavailable"));
    QVERIFY(noLocation);
    QTRY_VERIFY(noLocation->property("visible").toBool());
    QCOMPARE(noLocation->property("text").toString(),
             QStringLiteral("No location information available. Check the location service and permissions."));
    source->report(QPointF(24.15, 56.93), 1, 6, 90);
    map->routePlanner()->beginTo(QPointF(24.17, 56.93), location.fix());
    QTRY_VERIFY(info.hasTarget());
    auto *noCompass = window->findChild<QObject *>(QStringLiteral("navigationCompassUnavailable"));
    QVERIFY(noCompass);
    QTRY_VERIFY(noCompass->property("visible").toBool());
    QVERIFY(noCompass->property("text").toString().contains(QStringLiteral("Compass heading unavailable")));

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *hintButton = item("announceNavigationHint");
    QVERIFY(hintButton);
    auto *hintAccessible = QAccessible::queryAccessibleInterface(hintButton);
    QVERIFY(hintAccessible);
    QCOMPARE(hintAccessible->role(), QAccessible::Button);
    QCOMPARE(hintAccessible->text(QAccessible::Name), QStringLiteral("Announce navigation hint"));
    QSignalSpy requestedHints(&info, &NavigationInfo::announce);
    hintButton->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(requestedHints.size(), 1);
    QTRY_COMPARE(item("latestNavigationAnnouncement")->property("text").toString(),
                 requestedHints.first().first().toString());
    QCOMPARE(passiveAnnouncements.size(), 0);
    item("navigationAccessibilitySettings")->forceActiveFocus();
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *control) {
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("navigationAccessibilitySettings") && item("navigationAccessibilitySettings")->isVisible());
    QTRY_VERIFY(item("navigationAccessibilitySettings")->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(dialog->property("configuring").toBool());
    QTRY_VERIFY(item("navigationAccessibilityMode")->hasActiveFocus());
    auto *modeAccessible = QAccessible::queryAccessibleInterface(item("navigationAccessibilityMode"));
    QVERIFY(modeAccessible);
    QCOMPARE(modeAccessible->text(QAccessible::Name), QStringLiteral("Accessibility mode"));
    auto *directions = window->findChild<QObject *>(QStringLiteral("navigationDirectionDialog"));
    QVERIFY(directions);
    QTRY_VERIFY(item("navigationDirectionStyle") && item("navigationDirectionStyle")->isVisible());
    tap(item("navigationDirectionStyle"));
    QTRY_VERIFY(directions->property("opened").toBool());
    QVERIFY(item("navigationSidewiseDirections")->property("checked").toBool());
    tap(item("navigationClockDirections"));
    QTRY_VERIFY(item("navigationClockDirections")->property("checked").toBool());
    QVERIFY(!info.clockDirections());
    tap(item("cancelNavigationDirections"));
    QTRY_VERIFY(!directions->property("visible").toBool());
    QVERIFY(!info.clockDirections());
    tap(item("navigationDirectionStyle"));
    QTRY_VERIFY(directions->property("opened").toBool());
    QVERIFY(item("navigationSidewiseDirections")->property("checked").toBool());
    tap(item("navigationClockDirections"));
    QTRY_VERIFY(item("navigationClockDirections")->property("checked").toBool());
    saveScreenshot(window, QStringLiteral("phone-navigation-direction-style.png"));
    tap(item("applyNavigationDirections"));
    QTRY_VERIFY(info.clockDirections());
    QTRY_VERIFY(!directions->property("visible").toBool());
    QTRY_VERIFY(item("navigationDirectionHaptics") && item("navigationDirectionHaptics")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    tap(item("navigationDirectionHaptics"));
    QTRY_VERIFY(info.directionHaptics());
    QTRY_VERIFY(item("navigationDirectionAudio") && item("navigationDirectionAudio")->isVisible());
    tap(item("navigationDirectionAudio"));
    QTRY_VERIFY(info.directionAudio());
    QVERIFY(info.directionHaptics());
    saveScreenshot(window, QStringLiteral("phone-navigation-haptics.png"));
    auto *announcementInterval = item("navigationAnnouncementInterval");
    QVERIFY(announcementInterval && announcementInterval->isVisible());
    QCOMPARE(announcementInterval->property("count").toInt(), 11);
    QCOMPARE(announcementInterval->property("currentIndex").toInt(), 1);
    QVERIFY(QMetaObject::invokeMethod(announcementInterval, "activated", Q_ARG(int, 10)));
    QTRY_COMPARE(info.announcementSeconds(), 300);
    QVERIFY(QMetaObject::invokeMethod(announcementInterval, "activated", Q_ARG(int, 9)));
    QTRY_COMPARE(info.announcementSeconds(), 180);

    auto *smartAnnouncements = item("navigationSmartAnnouncements");
    QVERIFY(smartAnnouncements);
    tap(smartAnnouncements);
    QTRY_VERIFY(!info.smartAnnouncements());
    tap(item("navigationDirectionStyle"));
    QTRY_VERIFY(directions->property("opened").toBool());
    tap(item("navigationSidewiseDirections"));
    QTRY_VERIFY(item("navigationSidewiseDirections")->property("checked").toBool());
    info.setMode(NavigationInfo::Off);
    QTRY_VERIFY(!directions->property("visible").toBool());

    const auto preferenceControls = {"navigationSmartAnnouncements", "navigationAnnouncementInterval",
                                     "navigationDirectionStyle", "navigationDirectionAudio",
                                     "navigationDirectionHaptics"};
    for (const auto *name : preferenceControls) {
        QVERIFY(item(name));
        QTRY_VERIFY(!item(name)->isEnabled());
    }
    QVERIFY(item("navigationAccessibilityMode")->isEnabled());
    tap(item("navigationDirectionStyle"));
    QVERIFY(!directions->property("visible").toBool());
    tap(item("navigationDirectionAudio"));
    QVERIFY(info.directionAudio());
    saveScreenshot(window, QStringLiteral("phone-navigation-accessibility-off.png"));

    info.setMode(NavigationInfo::System);
    QTRY_COMPARE(info.enabled(), QAccessible::isActive());
    for (const auto *name : preferenceControls)
        QTRY_COMPARE(item(name)->isEnabled(), info.enabled());
    info.setMode(NavigationInfo::On);
    for (const auto *name : preferenceControls)
        QTRY_VERIFY(item(name)->isEnabled());
    QVERIFY(info.clockDirections());
    QVERIFY(!info.smartAnnouncements());
    QVERIFY(info.directionAudio());
    QVERIFY(info.directionHaptics());
    QCOMPARE(info.announcementSeconds(), 180);
    QTRY_VERIFY(item("backToNavigationInformation") && item("backToNavigationInformation")->isVisible()
                && QRect(QPoint(), window->size()).contains(sceneCenter(item("backToNavigationInformation"))));
    QVERIFY(!window->grabWindow().isNull());
    item("backToNavigationInformation")->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_VERIFY(!dialog->property("configuring").toBool());
    QTRY_VERIFY(item("navigationAccessibilitySettings")->hasActiveFocus());
    auto *automatic = item("automaticNavigationAnnouncements");
    QVERIFY(automatic);
    QTRY_VERIFY(automatic->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    QTRY_VERIFY(QRect(QPoint(), window->size()).contains(sceneCenter(automatic)));
    tap(automatic);
    QTRY_VERIFY(info.automatic());
    QTRY_VERIFY(item("navigationInfoLine-0")
                && item("navigationInfoLine-0")->property("text").toString().contains(QStringLiteral("12 o’clock")));
    saveScreenshot(window, QStringLiteral("phone-navigation-information.png"));

    info.setAutomatic(false);
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QTRY_VERIFY(!map->property("pickingRoutePoint").toBool());
    mapAccessible = QAccessible::queryAccessibleInterface(map);
    QVERIFY(mapAccessible && mapAccessible->actionInterface());
    QCOMPARE(mapAccessible->text(QAccessible::Name), QStringLiteral("Map"));
    QVERIFY(mapAccessible->actionInterface()->actionNames().contains(QAccessibleActionInterface::pressAction()));
    mapAccessible->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
    QTRY_COMPARE(requestedHints.size(), 2);
    QTRY_COMPARE(passiveAnnouncements.size(), 1);
    QCOMPARE(passiveAnnouncements.first().first().toString(), requestedHints.last().first().toString());
    map->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(requestedHints.size(), 3);
    const auto hint = info.status().first();
    const auto hasVisibleText = [&hint](auto &&find, QQuickItem *parent) -> bool {
        if (parent->isVisible() && parent->property("text").toString() == hint)
            return true;
        for (auto *child : parent->childItems()) {
            if (find(find, child))
                return true;
        }
        return false;
    };
    tap(map);
    QTRY_VERIFY(hasVisibleText(hasVisibleText, window->contentItem()));
    QSignalSpy automaticAnnouncements(&info, &NavigationInfo::announce);
    info.setAutomatic(true);
    source->report(QPointF(24.15, 56.93), 1, 6, 270);
    QTRY_COMPARE(automaticAnnouncements.size(), 1);
    const auto automaticHint = automaticAnnouncements.first().first().toString();
    QVERIFY(automaticHint != hint);
    const auto hasAutomaticText = [&automaticHint](auto &&find, QQuickItem *parent) -> bool {
        if (parent->isVisible() && parent->property("text").toString() == automaticHint)
            return true;
        for (auto *child : parent->childItems()) {
            if (find(find, child))
                return true;
        }
        return false;
    };
    QTRY_VERIFY(hasAutomaticText(hasAutomaticText, window->contentItem()));
    info.setAutomatic(false);

    auto *locationDialog = window->findChild<QObject *>(QStringLiteral("accessibleLocationDialog"));
    QVERIFY(locationDialog);
    QTRY_VERIFY(item("myLocation") && item("myLocation")->isVisible());
    tap(item("myLocation"));
    QTRY_VERIFY(locationDialog->property("opened").toBool());
    QTRY_VERIFY(item("accessibleShowLocationDetails") && item("accessibleShowLocationDetails")->isVisible());
    QTRY_VERIFY(item("accessibleShowPosition")->hasActiveFocus());
    auto *positionAccessible = QAccessible::queryAccessibleInterface(item("accessibleShowPosition"));
    QVERIFY(positionAccessible);
    QCOMPARE(positionAccessible->text(QAccessible::Name), QStringLiteral("Show your position"));
    saveScreenshot(window, QStringLiteral("phone-accessible-location.png"));
    tap(item("accessibleShowLocationDetails"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());

    tap(item("myLocation"));
    QTRY_VERIFY(locationDialog->property("opened").toBool());
    QTRY_VERIFY(item("accessibleShowPosition") && item("accessibleShowPosition")->isVisible());
    tap(item("accessibleShowPosition"));
    QTRY_VERIFY(!locationDialog->property("visible").toBool());
    QTRY_VERIFY(location.following());

    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    info.setAutomatic(true);
    QVERIFY(info.automatic());
    QVERIFY(plugins.setEnabled(id, false));
    QTRY_VERIFY(!action->property("visible").toBool());
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(!info.enabled());
    QVERIFY(!info.automatic());

    QVERIFY(plugins.setEnabled(id, true));
    QTRY_VERIFY(action->property("visible").toBool());
    tap(item("myLocation"));
    QTRY_VERIFY(locationDialog->property("opened").toBool());
    QVERIFY(plugins.setEnabled(id, false));
    QTRY_VERIFY(!locationDialog->property("visible").toBool());
    QVERIFY(!dialog->property("visible").toBool());
    QVERIFY(!info.enabled());
}

void MapViewTest::loadsNavigationDisplayAfterResumeSignal()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("navigation/showArrivalTime/bicycle"), false);
    settings.setValue(QStringLiteral("navigation/arrivalDistance/custom"), int(RoutePlanner::ArrivalLate));
    RoutePlanner planner;
    bool observed = false;
    connect(&planner, &RoutePlanner::resumePendingChanged, &planner, [&] {
        observed = true;
        planner.setProfile(QStringLiteral("bicycle"));
        planner.setAutoFollowProfile(QStringLiteral("custom"));
        QVERIFY(planner.showArrivalTime());
        QCOMPARE(planner.arrivalDistance(), RoutePlanner::ArrivalNormal);
    });
    QSignalSpy arrivalChanged(&planner, &RoutePlanner::arrivalDistanceChanged);
    planner.setSettings(settings);
    QVERIFY(observed);
    QVERIFY(!planner.showArrivalTime());
    QCOMPARE(planner.arrivalDistance(), RoutePlanner::ArrivalLate);
    QVERIFY(arrivalChanged.count() >= 3);
}

namespace {
RouteProvider::Route intermediateTurnRoute()
{
    RouteProvider::Route route{
        {{0, 0}, {0.003, 0}, {0.003, 0.003}},
        {{{0, 0}, QStringLiteral("Head east"), 334, 0},
         {{0.003, 0}, QStringLiteral("Turn left"), 334, 1}}};
    route.stopIndices = {1};
    route.edgeTimes = {60, 300};
    return route;
}

QGeoPositionInfo progressFix(double lon, double lat, double bearing)
{
    QGeoPositionInfo result({lat, lon}, QDateTime::currentDateTimeUtc());
    result.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
    result.setAttribute(QGeoPositionInfo::Direction, bearing);
    return result;
}
}

void TrackTargetTest::recalculatesFirstNodeDeviationWhenEnabled()
{
    const auto route = intermediateTurnRoute();
    // The first-node deviation obeys the same recalculation preference as
    // deviations after the route has advanced.
    RoutePlanner planner;
    planner.m_result.m_route = route;
    planner.m_planning.targets.m_destinationSet = true;
    planner.m_planning.targets.m_end = route.points.last();
    planner.m_state = RoutePlanner::Ready;
    planner.setRouteRecalculationDistance(20);
    planner.setWrongDirectionRecalculation(false);
    planner.setOffRouteRecalculation(false);
    planner.startGuidance();
    const auto firstFix = progressFix(0.00027, 0, 90);
    planner.updatePosition(firstFix);
    QCOMPARE(planner.m_progressSession.latest().currentNode, qsizetype(0));
    QVERIFY(planner.m_progressSession.latest().offRoute);
    QCOMPARE(planner.guidance(), QStringLiteral("Off route"));

    planner.setOffRouteRecalculation(true);
    planner.updatePosition(firstFix);
    QCOMPARE(planner.guidance(), QStringLiteral("Recalculating route…"));
}

void MapViewTest::tracksRouteProgress()
{
    const auto route = intermediateTurnRoute();
    // Exercise the planner transitions, not just the geometry counter.
    QTemporaryDir navigationDirectory;
    QVERIFY(navigationDirectory.isValid());
    QSettings navigationSettings(navigationDirectory.filePath(QStringLiteral("route.ini")), QSettings::IniFormat);
    {
        RouteAnnouncements timing;
        const auto limit = int(RouteProvider::profileSpeed(QStringLiteral("car")) * 22);
        QVERIFY(!timing.intermediateTurnArrival(0, 2 * limit + 2, QStringLiteral("car"), RouteAnnouncements::Prepare));
        QVERIFY(timing.intermediateTurnArrival(0, 2 * limit + 1, QStringLiteral("car"), RouteAnnouncements::Prepare));
        QVERIFY(!timing.intermediateTurnArrival(0, 200, QStringLiteral("car"), RouteAnnouncements::Approach));
        QVERIFY(timing.intermediateTurnArrival(0, 200, QStringLiteral("car"), RouteAnnouncements::Approach, true));
        QVERIFY(!timing.intermediateTurnArrival(0, 200, QStringLiteral("car"), RouteAnnouncements::Approach));
        QVERIFY(timing.intermediateTurnArrival(1, 200, QStringLiteral("car"), RouteAnnouncements::Approach));
        timing.reset();
        QVERIFY(timing.intermediateTurnArrival(0, 200, QStringLiteral("car"), RouteAnnouncements::Approach));
        timing.update(0, 200, 12.5, QStringLiteral("car"), false);
        QVERIFY(timing.intermediateTurnArrival(0, 200, QStringLiteral("car"), RouteAnnouncements::Approach));
        timing.update(1, 200, 12.5, QStringLiteral("car"), false);
        timing.update(0, 200, 12.5, QStringLiteral("car"), false);
        QVERIFY(timing.intermediateTurnArrival(0, 200, QStringLiteral("car"), RouteAnnouncements::Approach));

        RoutePlanner turnStop;
        turnStop.setAvailableVoiceEngines({QStringLiteral("recorded:en_0.voice.zip")});
        turnStop.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
        turnStop.m_result.m_route.points = {{0, 0}, {0.0045, 0}, {0.006, 0}};
        turnStop.m_result.m_route.steps = {{{0.0045, 0}, QStringLiteral("Turn left"), 500, 1, QStringLiteral("TL")}};
        turnStop.m_result.m_route.stopIndices = {1};
        turnStop.m_progressSession.matcher().reset(turnStop.m_result.m_route, {{0.0045, 0}});
        QGeoPositionInfo moving(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
        moving.setAttribute(QGeoPositionInfo::GroundSpeed, 25);
        const auto atTurn = turnStop.m_progressSession.matcher().advance(moving, turnStop.m_result.m_route, 12);
        QVERIFY(atTurn.guidanceIntermediate);
        QSignalSpy recordedTurn(&turnStop, &RoutePlanner::speakCommands);
        turnStop.announce(atTurn, moving);
        QCOMPARE(recordedTurn.size(), 1);
        turnStop.announce(atTurn, moving, true);
        QCOMPARE(recordedTurn.size(), 2);
        const auto repeatedCommands = recordedTurn.last().at(1).toList();
        QCOMPARE(repeatedCommands.size(), 2);
        QCOMPARE(repeatedCommands.last().toMap().value(QStringLiteral("name")).toString(),
                 QStringLiteral("and_arrive_intermediate"));
        QVERIFY(recordedTurn.last().first().toString().contains(QStringLiteral("intermediate destination")));
        turnStop.announce(atTurn, moving);
        QCOMPARE(recordedTurn.size(), 2);
        const auto recordedCommands = recordedTurn.first().at(1).toList();
        QCOMPARE(recordedCommands.size(), 2);
        QCOMPARE(recordedCommands.at(0).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
        QCOMPARE(recordedCommands.at(1).toMap().value(QStringLiteral("name")).toString(), QStringLiteral("and_arrive_intermediate"));
        QVERIFY(recordedTurn.first().first().toString().contains(QStringLiteral("intermediate destination")));
        QTemporaryDir voiceDirectory;
        QVERIFY(voiceDirectory.isValid());
        QVERIFY(MapDownloadFixtures::writeFile(voiceDirectory.filePath(QStringLiteral("en_0.voice.zip")),
            MapDownloadFixtures::archiveBytes({
                {"en_tts.js", "function setMode(m){} function setMetricConst(m){} "
                              "function turn(){return 'turn.ogg';} "
                              "function and_arrive_intermediate(){return 'missing.ogg';}"},
                {"turn.ogg", "audio"}})));
        RecordedVoice voice(voiceDirectory.path());
        QSignalSpy started(&voice, &RecordedVoice::clipStarted);
        const bool dispatched = voice.dispatchCommands(turnStop.voiceProvider(), false, false,
                                                        UnitFormatter::KilometersMeters, recordedCommands);
        QVERIFY(!dispatched);
        QVERIFY(started.isEmpty());
        // main.cpp speaks the supplied text when dispatchCommands rejects.
        const auto fallbackText = dispatched ? QString() : recordedTurn.first().first().toString();
        QVERIFY(fallbackText.contains(QStringLiteral("Turn left")));
        QVERIFY(fallbackText.contains(QStringLiteral("intermediate destination")));
        turnStop.announce(atTurn, moving);
        QCOMPARE(recordedTurn.size(), 2);

        // Unknown recorded maneuver falls back to complete text, including arrival.
        turnStop.m_result.m_route.steps[0].turn = QStringLiteral("unsupported");
        turnStop.m_progressSession.matcher().reset(turnStop.m_result.m_route, {{0.0045, 0}});
        turnStop.m_announcements.reset();
        QSignalSpy fallbackSpeech(&turnStop, &RoutePlanner::speak);
        turnStop.announce(turnStop.m_progressSession.matcher().advance(moving, turnStop.m_result.m_route, 12), moving);
        QCOMPARE(fallbackSpeech.size(), 1);
        QVERIFY(fallbackSpeech.first().first().toString().contains(QStringLiteral("intermediate destination")));
    }
    // Neither projected arrival nor a measured off-route fix consumes the stop.
    {
        RoutePlanner projected;
        projected.m_result.m_route = route;
        projected.m_planning.targets.m_stops = {{0.003, 0}};
        projected.m_state = RoutePlanner::Ready;
        projected.setVoiceMuted(true);
        projected.setOffRouteRecalculation(false);
        projected.setWrongDirectionRecalculation(false);
        QSignalSpy intermediate(&projected, &RoutePlanner::intermediateArrived);
        projected.startGuidance();
        projected.updatePosition(progressFix(0.003, 0.001, 0), true);
        QCOMPARE(projected.stops(), QList<QPointF>({{0.003, 0}}));
        QVERIFY(intermediate.isEmpty());
        const auto away = progressFix(0.003, 0.02, 0);
        projected.updatePosition(away);
        QCOMPARE(projected.m_progressSession.latestFix(), away);
        QVERIFY(projected.m_progressSession.latest().offRoute);
        QCOMPARE(projected.stops(), QList<QPointF>({{0.003, 0}}));
        QVERIFY(intermediate.isEmpty());
        projected.updatePosition(progressFix(0.003, 0.001, 0));
        QVERIFY(projected.stops().isEmpty());
        QCOMPARE(intermediate.count(), 1);
    }
    // Each accepted replacement reports progress relative to its own route.
    {
        RoutePlanner rerouted;
        rerouted.m_result.m_route.points = {{0, 0}, {0.003, 0}, {0.006, 0}, {0.009, 0}, {0.012, 0}};
        rerouted.m_result.m_route.stopIndices = {1, 2, 3};
        rerouted.m_planning.targets.m_stops = {{0.003, 0}, {0.006, 0}, {0.009, 0}};
        rerouted.m_state = RoutePlanner::Ready;
        rerouted.setVoiceMuted(true);
        rerouted.setOffRouteRecalculation(false);
        rerouted.setWrongDirectionRecalculation(false);
        rerouted.startGuidance();
        rerouted.updatePosition(progressFix(0.003, 0, 90));
        QCOMPARE(rerouted.stops(), QList<QPointF>({{0.006, 0}, {0.009, 0}}));
        QVERIFY(rerouted.m_calculationLifecycle.reroute.begin(false, true, true, false, false, false, rerouted.m_calculationLifecycle.scheduler));
        rerouted.m_calculationLifecycle.reroute.captureRequest(rerouted.m_progressSession.passed());
        auto replacement = rerouted.m_result.m_route;
        replacement.points = {{0.003, 0}, {0.006, 0}, {0.009, 0}, {0.012, 0}};
        replacement.stopIndices = {1, 2};
        rerouted.finishReroute(replacement);
        QCOMPARE(rerouted.stops(), QList<QPointF>({{0.006, 0}, {0.009, 0}}));
        rerouted.updatePosition(progressFix(0.006, 0, 90));
        QCOMPARE(rerouted.stops(), QList<QPointF>({{0.009, 0}}));
        rerouted.pauseGuidance();
        QCOMPARE(rerouted.stops(), QList<QPointF>({{0.009, 0}}));
        rerouted.startGuidance();
        QCOMPARE(rerouted.stops(), QList<QPointF>({{0.009, 0}}));
        rerouted.m_calculationLifecycle.reroute.resetRetry();
        QVERIFY(rerouted.m_calculationLifecycle.reroute.begin(false, true, true, false, false, false, rerouted.m_calculationLifecycle.scheduler));
        rerouted.m_calculationLifecycle.reroute.captureRequest(rerouted.m_progressSession.passed());
        replacement.points = {{0.006, 0}, {0.009, 0}, {0.012, 0}};
        replacement.stopIndices = {1};
        rerouted.finishReroute(replacement);
        rerouted.updatePosition(progressFix(0.009, 0, 90));
        QVERIFY(rerouted.stops().isEmpty());
    }
    RoutePlanner planner;
    planner.setSettings(navigationSettings);
    planner.m_result.m_route = route;
    planner.m_planning.targets.m_stops = {{0.003, 0}};
    planner.m_profileTransaction.m_router = QStringLiteral("pedestrian");
    planner.m_planning.targets.m_end = {0.003, 0.003};
    planner.m_planning.targets.m_destinationSet = true;
    planner.m_state = RoutePlanner::Ready;
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    QSignalSpy stopped(&planner, &RoutePlanner::stopSpeaking);
    QSignalSpy intermediate(&planner, &RoutePlanner::intermediateArrived);
    planner.startGuidance();
    QStringList arrivalEvents;
    connect(&planner, &RoutePlanner::nextTargetChanged, &planner, [&] { arrivalEvents << QStringLiteral("target"); });
    connect(&planner, &RoutePlanner::stopsChanged, &planner, [&] { arrivalEvents << QStringLiteral("stops"); });
    connect(&planner, &RoutePlanner::intermediateArrived, &planner, [&] { arrivalEvents << QStringLiteral("intermediate"); });
    connect(&planner, &RoutePlanner::speak, &planner, [&](const QString &) { arrivalEvents << QStringLiteral("speech"); });
    planner.updatePosition(progressFix(0.003, 0.001, 0));
    QCOMPARE(arrivalEvents, QStringList({QStringLiteral("target"), QStringLiteral("target"),
                                        QStringLiteral("stops"), QStringLiteral("intermediate"),
                                        QStringLiteral("speech"), QStringLiteral("target")}));
    QCOMPARE(speech.count(), 1);
    QCOMPARE(speech.last().first().toString(), QStringLiteral("Intermediate destination reached."));
    QVERIFY(planner.guiding());
    QCOMPARE(intermediate.count(), 1);
    QVERIFY(planner.stops().isEmpty());
    QVERIFY(navigationSettings.value(QStringLiteral("navigation/activeRoute")).toMap()
                .value(QStringLiteral("stops")).toList().isEmpty());
    QCOMPARE(planner.nextTarget(), QGeoCoordinate(0.003, 0.003));
    {
        // Resume without an offline-map fixture, while preserving the saved stops.
        auto saved = navigationSettings.value(QStringLiteral("navigation/activeRoute")).toMap();
        saved.insert(QStringLiteral("profile"), RouteProvider::aircraftProfile);
        navigationSettings.setValue(QStringLiteral("navigation/activeRoute"), saved);
        RoutePlanner reopened;
        reopened.setSettings(navigationSettings);
        QVERIFY(reopened.resumePending());
        reopened.restoreNavigation(nullptr, progressFix(0.003, 0.001, 0));
        QTRY_VERIFY(reopened.guiding());
        QVERIFY(reopened.stops().isEmpty());
        QCOMPARE(reopened.nextTarget(), QGeoCoordinate(0.003, 0.003));
    }
    planner.updatePosition(progressFix(0.003, 0.0011, 0));
    QCOMPARE(intermediate.count(), 1);
    QCOMPARE(speech.count(), 1);
    planner.updatePosition(progressFix(0.003, 0.003, 0));
    QCOMPARE(speech.count(), 2);
    QCOMPARE(speech.last().first().toString(), QStringLiteral("You have arrived."));
    QVERIFY(!navigationSettings.contains(QStringLiteral("navigation/activeRoute")));
    QCOMPARE(stopped.count(), 2); // Start and destination; no stop after arrival speech.
    planner.updatePosition(progressFix(0.003, 0.00295, 0));
    QCOMPARE(speech.count(), 2);
    planner.finishArrival();
    QCOMPARE(speech.count(), 2);

    RoutePlanner muted;
    muted.m_result.m_route = route;
    muted.m_planning.targets.m_stops = {{0.003, 0}};
    muted.m_planning.targets.m_destinationSet = true;
    muted.m_state = RoutePlanner::Ready;
    muted.setVoiceMuted(true);
    QSignalSpy mutedSpeech(&muted, &RoutePlanner::speak);
    muted.startGuidance();
    muted.updatePosition(progressFix(0.003, 0.001, 0));
    muted.updatePosition(progressFix(0.003, 0.00295, 0));
    QCOMPARE(mutedSpeech.count(), 0);
    QVERIFY(!muted.guiding());

    RoutePlanner disabled;
    disabled.m_result.m_route = route;
    disabled.m_planning.targets.m_stops = {{0.003, 0}};
    disabled.m_planning.targets.m_destinationSet = true;
    disabled.m_state = RoutePlanner::Ready;
    disabled.setVoiceProvider(QStringLiteral("disabled"));
    QSignalSpy disabledSpeech(&disabled, &RoutePlanner::speak);
    disabled.startGuidance();
    disabled.updatePosition(progressFix(0.003, 0.001, 0));
    disabled.updatePosition(progressFix(0.003, 0.00295, 0));
    QCOMPARE(disabledSpeech.count(), 0);
    QVERIFY(disabled.arrivalPending());

    // Pausing or stopping during progress publication supersedes the outer
    // update, which must not republish its old navigation and guidance.
    for (const bool pause : {false, true}) {
        RoutePlanner reentrant;
        reentrant.m_result.m_route = route;
        reentrant.m_state = RoutePlanner::Ready;
        reentrant.setOffRouteRecalculation(false);
        reentrant.setWrongDirectionRecalculation(false);
        reentrant.setVoiceMuted(true);
        reentrant.startGuidance();
        reentrant.updatePosition(progressFix(0.001, 0, 90));
        QVERIFY(!reentrant.navigation().isEmpty());
        QStringList events;
        connect(&reentrant, &RoutePlanner::navigationChanged, &reentrant, [&] {
            events << (reentrant.navigation().isEmpty() ? QStringLiteral("empty") : QStringLiteral("populated"));
        });
        connect(&reentrant, &RoutePlanner::guidanceChanged, &reentrant, [&] { events << QStringLiteral("guidance"); });
        connect(&reentrant, &RoutePlanner::measuredRouteProgress, &reentrant, [&] {
            events << QStringLiteral("progress");
            if (pause)
                reentrant.pauseGuidance();
            else
                reentrant.stopGuidance();
        });
        reentrant.updatePosition(progressFix(0.0015, 0, 90));
        QCOMPARE(events, QStringList({QStringLiteral("progress"), QStringLiteral("empty"),
                                      QStringLiteral("guidance")}));
        QVERIFY(!reentrant.guiding());
        QCOMPARE(reentrant.guidancePaused(), pause);
        QVERIFY(reentrant.navigation().isEmpty());
        QCOMPARE(reentrant.guidance(), pause ? QStringLiteral("Navigation paused") : QString());
    }

    // finishReroute resets the live progress and advances the replacement
    // route inside the callback, before the original update resumes.
    {
        RoutePlanner reentrant;
        reentrant.m_result.m_route = route;
        reentrant.m_state = RoutePlanner::Ready;
        reentrant.setOffRouteRecalculation(false);
        reentrant.setWrongDirectionRecalculation(false);
        reentrant.setVoiceMuted(true);
        reentrant.startGuidance();
        reentrant.updatePosition(progressFix(0.001, 0, 90));
        QStringList events;
        bool nested = false;
        double outerRemaining = 0;
        QVariantMap nestedNavigation;
        auto replacement = route;
        replacement.steps[1].instruction = QStringLiteral("Replacement turn");
        replacement.points[2] = {0.003, 0.006};
        QStringList routeEvents;
        connect(&reentrant, &RoutePlanner::routeChanged, &reentrant, [&] { routeEvents << QStringLiteral("route"); });
        connect(&reentrant, &RoutePlanner::navigationChanged, &reentrant, [&] { events << QStringLiteral("navigation"); });
        connect(&reentrant, &RoutePlanner::measuredRouteProgress, &reentrant, [&] {
            events << QStringLiteral("progress");
            if (!nested) {
                nested = true;
                outerRemaining = reentrant.m_progressSession.latest().remaining;
                reentrant.finishReroute(replacement);
                nestedNavigation = reentrant.navigation();
            }
        });
        reentrant.updatePosition(progressFix(0.0015, 0, 90));
        QCOMPARE(events, QStringList({QStringLiteral("progress"), QStringLiteral("progress"),
                                      QStringLiteral("navigation")}));
        QCOMPARE(reentrant.navigation().value(QStringLiteral("instruction")).toString(),
                 QStringLiteral("Replacement turn"));
        QCOMPARE(routeEvents, QStringList({QStringLiteral("route")}));
        QVERIFY(reentrant.m_progressSession.latest().remaining > outerRemaining);
        QCOMPARE(reentrant.navigation(), nestedNavigation);
    }
}
