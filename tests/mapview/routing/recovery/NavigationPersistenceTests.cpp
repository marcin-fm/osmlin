#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/routing/progress/StopProgressTestAccess.h"
#include "mapview/routing/TrackTargetTest.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProvider.h"
#include "tracks/Tracks.h"

#include <QDateTime>
#include <QFile>
#include <QPointer>
#include <QSignalSpy>
#include <QSettings>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

static QVariantMap expectedAircraftNavigation()
{
    return {{QStringLiteral("profile"), QStringLiteral("aircraft")},
        {QStringLiteral("paused"), false}, {QStringLiteral("destination"), QPointF(3, 4)},
        {QStringLiteral("stops"), QVariantList{QPointF(1, 2)}}};
}

void MapViewTest::serializesSavedNavigation()
{
    using namespace NavigationRecovery;
    SavedNavigation state;
    state.profile = QStringLiteral("aircraft");
    QVERIFY(!serialize(state));
    state.destination = QPointF(3, 4);
    state.stops = {QPointF(1, 2)};
    const auto ordinary = expectedAircraftNavigation();
    QCOMPARE(*serialize(state), ordinary);
    state.paused = true;
    auto paused = ordinary;
    paused[QStringLiteral("paused")] = true;
    QCOMPARE(*serialize(state), paused);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.m_profileTransaction.m_router = QStringLiteral("aircraft");
    planner.m_planning.targets.m_end = QPointF(3, 4);
    planner.m_planning.targets.m_destinationSet = true;
    planner.m_planning.targets.m_stops = {QPointF(0, 0), QPointF(1, 2)};
    StopProgressTestAccess::setPassed(planner.m_progressSession, 1);
    settings.setValue(activeRouteKey, QStringLiteral("unchanged"));
    planner.saveNavigation();
    QCOMPARE(settings.value(activeRouteKey).toString(), QStringLiteral("unchanged"));
    planner.m_calculationLifecycle.finishInitialization(false);
    planner.saveNavigation();
    QCOMPARE(settings.value(activeRouteKey).toMap(), ordinary);
    QSettings reopened(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    QCOMPARE(reopened.value(activeRouteKey).toMap(), ordinary);
    planner.m_calculationLifecycle.resetPresentation(true);
    planner.m_calculationLifecycle.finishInitialization(true);
    planner.saveNavigation();
    QCOMPARE(settings.value(activeRouteKey).toMap().value(QStringLiteral("paused")), QVariant(true));
    planner.m_planning.targets.m_destinationSet = false;
    planner.saveNavigation();
    QVERIFY(!settings.contains(activeRouteKey));
}

void TrackTargetTest::serializesPausedTrackTargets()
{
    using namespace NavigationRecovery;
    SavedNavigation state;
    state.profile = QStringLiteral("aircraft");
    state.destination = QPointF(3, 4);
    state.stops = {QPointF(1, 2)};
    state.followingTrack = true;
    QVERIFY(!serialize(state));
    state.trackFile = QStringLiteral("route.gpx");
    state.segment = 2;
    state.route = -1;
    state.reverse = true;
    state.fromBeginning = true;
    state.routeConnections = false;
    state.connectRoutePointsStraight = true;
    state.remaining = 12.5;
    state.paused = true;
    auto expected = expectedAircraftNavigation();
    expected[QStringLiteral("paused")] = true;
    expected.insert(QStringLiteral("track"), QStringLiteral("route.gpx"));
    expected.insert(QStringLiteral("segment"), 2);
    expected.insert(QStringLiteral("route"), -1);
    expected.insert(QStringLiteral("reverse"), true);
    expected.insert(QStringLiteral("fromBeginning"), true);
    expected.insert(QStringLiteral("routeConnections"), false);
    expected.insert(QStringLiteral("connectRoutePointsStraight"), true);
    expected.insert(QStringLiteral("remaining"), 12.5);
    expected.insert(QStringLiteral("trackTargets"), true);
    QCOMPARE(*serialize(state), expected);
    state.destination.reset();
    state.trackDestination = QPointF(9, 8);
    state.remaining.reset();
    expected.remove(QStringLiteral("trackTargets"));
    expected.remove(QStringLiteral("stops"));
    expected.remove(QStringLiteral("remaining"));
    expected[QStringLiteral("destination")] = QPointF(9, 8);
    QCOMPARE(*serialize(state), expected);
    state.trackDestination.reset();
    expected.remove(QStringLiteral("destination"));
    QCOMPARE(*serialize(state), expected);
}

static void saveActiveFlight(QSettings &settings, const QGeoPositionInfo &fix)
{
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setProfile(RouteProvider::aircraftProfile);
    planner.beginTo({0.02, 0.01}, fix);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
}

static void resumeFlightWithFix(RoutePlanner &restored, QSettings &settings, const QGeoPositionInfo &fix)
{
    restored.setSettings(settings);
    restored.restoreNavigation(nullptr, {});
    QVERIFY(!restored.guiding());
    QVERIFY(restored.resumePending());
    QVERIFY(!restored.resumeProblem().isEmpty());
    restored.restoreNavigation(nullptr, fix);
    QTRY_VERIFY(restored.guiding());
    QCOMPARE(restored.profile(), RouteProvider::aircraftProfile);
    QCOMPARE(restored.nextTarget(), QGeoCoordinate(0.01, 0.02));
    restored.stopGuidance();
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));
}

static void confirmFlightArrival(RoutePlanner &restored, const QGeoPositionInfo &arrival)
{
    // A normal route keeps its destination available for the arrival actions.
    restored.updatePosition(arrival);
    QVERIFY(!restored.guiding());
    QVERIFY(restored.arrivalPending());
    restored.continueAfterArrival();
    QVERIFY(!restored.arrivalPending());
    QCOMPARE(restored.state(), RoutePlanner::Ready);
    restored.recalculateAfterArrival(); // No pending confirmation: no action.
    QCOMPARE(restored.state(), RoutePlanner::Ready);
    restored.startGuidance();
    restored.updatePosition(arrival);
    QVERIFY(restored.arrivalPending());
}

void MapViewTest::resumesActiveNavigation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    saveActiveFlight(settings, fix);
    if (QTest::currentTestFailed())
        return;
    RoutePlanner restored;
    resumeFlightWithFix(restored, settings, fix);
    if (QTest::currentTestFailed())
        return;
    RoutePlanner stopped;
    stopped.setSettings(settings);
    stopped.restoreNavigation(nullptr, fix);
    QVERIFY(!stopped.guiding());

    restored.startGuidance();
    const QGeoPositionInfo arrival(QGeoCoordinate(0.01, 0.01995), QDateTime::currentDateTimeUtc());
    confirmFlightArrival(restored, arrival);
    if (QTest::currentTestFailed())
        return;
    // A failed continuation must leave the arrived route and its actions available.
    restored.m_profileTransaction.m_router = QStringLiteral("car");
    restored.m_maps.clear();
    const auto arrivedStart = restored.m_planning.targets.m_start;
    restored.recalculateAfterArrival();
    QTRY_VERIFY(restored.arrivalPending());
    QCOMPARE(restored.state(), RoutePlanner::Ready);
    QVERIFY(!restored.arrivalError().isEmpty());
    QCOMPARE(restored.m_planning.targets.m_start, arrivedStart);
    QCOMPARE(restored.nextTarget(), QGeoCoordinate(0.01, 0.02));
    restored.m_profileTransaction.m_router = RouteProvider::aircraftProfile;
    restored.finishArrival();
    QCOMPARE(restored.state(), RoutePlanner::Idle);
    QVERIFY(!restored.arrivalPending());
    QVERIFY(restored.arrivalError().isEmpty());

    // Recalculation always resumes, including after a prior paused restore.
    restored.beginTo({0.02, 0.01}, fix);
    QTRY_COMPARE(restored.state(), RoutePlanner::Ready);
    restored.startGuidance();
    restored.updatePosition(arrival);
    QVERIFY(restored.arrivalPending());
    restored.m_calculationLifecycle.restoreGuidance(true);
    restored.m_calculationLifecycle.rollbackGuidanceArrival();
    QVERIFY(restored.m_calculationLifecycle.guidanceIntentPaused());
    QVERIFY(!restored.m_calculationLifecycle.resumingGuidance());
    restored.recalculateAfterArrival();
    QTRY_VERIFY(restored.guiding());
    QVERIFY(!restored.guidancePaused());
    restored.updatePosition(arrival);
    QVERIFY(restored.arrivalPending());
    restored.recalculateAfterArrival();
    restored.clear();
    restored.m_calculationLifecycle.scheduler.m_worker.waitForFinished();
    QCoreApplication::processEvents();
    QCOMPARE(restored.state(), RoutePlanner::Idle);
    QVERIFY(!restored.guiding());
    QVERIFY(!restored.arrivalPending());
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));
}

static void recoveryProblemNotificationAllowsSynchronousDiscard()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), QStringLiteral("invalid")}});
    RoutePlanner planner;
    planner.setSettings(settings);
    QList<QString> observations;
    QObject::connect(&planner, &RoutePlanner::resumePendingChanged, &planner, [&] {
        observations.append(QStringLiteral("%1:%2:%3")
            .arg(planner.resumePending()).arg(planner.resumeProblem().isEmpty())
            .arg(settings.contains(QStringLiteral("navigation/activeRoute"))));
        if (planner.resumePending() && !planner.resumeProblem().isEmpty())
            planner.discardSavedNavigation();
    });

    planner.restoreNavigation(nullptr, QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));

    QCOMPARE(observations, (QList<QString>{QStringLiteral("1:0:1"), QStringLiteral("0:1:1")}));
    QVERIFY(!planner.resumePending());
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));
}

static void recoveryNotificationAllowsSynchronousDeletion(bool valid)
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), valid ? RouteProvider::aircraftProfile
                                                                     : QStringLiteral("invalid")},
                                  {QStringLiteral("destination"), QPointF(0.02, 0.01)}});
    QPointer<RoutePlanner> planner = new RoutePlanner;
    planner->setSettings(settings);
    bool notified = false;
    QObject::connect(planner, &RoutePlanner::resumePendingChanged, [&] {
        notified = true;
        delete planner.data();
    });
    planner->restoreNavigation(nullptr, QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
    QVERIFY(notified);
    QVERIFY(planner.isNull());
}

static void recoveryAcceptedNotificationDiscardDoesNotCancelAcceptedResume()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                  {QStringLiteral("destination"), QPointF(0.02, 0.01)}});
    RoutePlanner planner;
    planner.setSettings(settings);
    bool discarded = false;
    QObject::connect(&planner, &RoutePlanner::resumePendingChanged, &planner, [&] {
        if (!planner.resumePending() && !discarded) {
            discarded = true;
            planner.discardSavedNavigation();
        }
    });
    planner.restoreNavigation(nullptr, QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
    QVERIFY(discarded);
    QTRY_VERIFY(planner.guiding());
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
}

static void recoveryRetryWaitsForExplicitRequestAfterBlockedFailure()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), QStringLiteral("invalid")},
                                  {QStringLiteral("destination"), QPointF(0.02, 0.01)}});
    RoutePlanner planner;
    planner.setSettings(settings);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    planner.restoreNavigation(nullptr, fix);
    QVERIFY(planner.resumePending());
    QVERIFY(!planner.resumeProblem().isEmpty());

    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                  {QStringLiteral("destination"), QPointF(0.02, 0.01)}});
    planner.restoreNavigation(nullptr, fix);
    QVERIFY(planner.resumePending());
    QVERIFY(planner.resumeProblem().isEmpty());
    QVERIFY(!planner.guiding());
    planner.resumeSavedNavigation();
    QVERIFY(!planner.resumePending());
    QTRY_VERIFY(planner.guiding());
}

static void recoveryRetryUsesReentrantUpdatedFix()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), QStringLiteral("invalid")},
                                  {QStringLiteral("destination"), QPointF(0.02, 0.01)}});
    RoutePlanner planner;
    planner.setSettings(settings);
    const auto now = QDateTime::currentDateTimeUtc();
    const QGeoPositionInfo first(QGeoCoordinate(0, 0), now);
    const QGeoPositionInfo updated(QGeoCoordinate(0.003, 0.004), now);
    planner.restoreNavigation(nullptr, first);
    QVERIFY(!planner.resumeProblem().isEmpty());
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                  {QStringLiteral("destination"), QPointF(0.02, 0.01)}});
    bool reentered = false;
    QObject::connect(&planner, &RoutePlanner::resumePendingChanged, &planner, [&] {
        if (!reentered && planner.resumePending() && planner.resumeProblem().isEmpty()) {
            reentered = true;
            planner.restoreNavigation(nullptr, updated);
        }
    });
    planner.resumeSavedNavigation();
    QVERIFY(reentered);
    QTRY_VERIFY(planner.guiding());
    QCOMPARE(planner.routeStart(), updated.coordinate());
}

void MapViewTest::rejectsInvalidNavigationResume()
{
    recoveryProblemNotificationAllowsSynchronousDiscard();
    recoveryNotificationAllowsSynchronousDeletion(false);
    recoveryNotificationAllowsSynchronousDeletion(true);
    recoveryAcceptedNotificationDiscardDoesNotCancelAcceptedResume();
    recoveryRetryWaitsForExplicitRequestAfterBlockedFailure();
    recoveryRetryUsesReentrantUpdatedFix();
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("resume.ini")), QSettings::IniFormat);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), QStringLiteral("invalid")},
                                  {QStringLiteral("destination"), QPointF(0, 0)}});
    RoutePlanner invalid;
    invalid.setSettings(settings);
    invalid.restoreNavigation(nullptr, fix);
    QVERIFY(invalid.resumePending());
    QVERIFY(!invalid.resumeProblem().isEmpty());
    invalid.discardSavedNavigation();
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));
    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                                  {QStringLiteral("track"), QStringLiteral("missing.gpx")},
                                  {QStringLiteral("segment"), -1}, {QStringLiteral("route"), -1}});
    RoutePlanner missing;
    missing.setSettings(settings);
    missing.restoreNavigation(nullptr, fix);
    QVERIFY(!missing.guiding());
    QVERIFY(missing.resumePending());
    QVERIFY(!missing.resumeProblem().isEmpty());
    missing.resumeSavedNavigation();
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
    missing.discardSavedNavigation();
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));

    settings.setValue(QStringLiteral("navigation/activeRoute"),
                      QVariantMap{{QStringLiteral("profile"), QStringLiteral("car")},
                                  {QStringLiteral("destination"), QPointF(0.02, 0.01)}});
    RoutePlanner noMaps;
    noMaps.setSettings(settings);
    noMaps.restoreNavigation(nullptr, fix);
    QVERIFY(noMaps.resumePending());
    QVERIFY(!noMaps.resumeProblem().isEmpty());
    noMaps.resumeSavedNavigation();
    QVERIFY(!noMaps.guiding());
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
    noMaps.setMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))});
    noMaps.restoreNavigation(nullptr, fix);
    QVERIFY(noMaps.resumePending());
    noMaps.setMaps({});
    QVERIFY(settings.contains(QStringLiteral("navigation/activeRoute")));
    noMaps.discardSavedNavigation();
}
