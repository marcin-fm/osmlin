#include "TrackTargetTest.h"
#include "routing/RoutePlanner.h"
#include "routing/quick-actions/RouteQuickAction.h"
#include "tracks/Tracks.h"

#include <QDateTime>
#include <QFile>
#include <QGeoPositionInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <limits>

namespace {
const auto activeRoute = QStringLiteral("navigation/activeRoute");
const QByteArray trackGpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
    <trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.02"/></trkseg></trk></gpx>)";
}

void TrackTargetTest::quickActionRetargetAfterPassingStop()
{
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    const QPointF passed(0.01, 0.005), remaining(0.02, 0.01);
    QVERIFY(planner.beginThrough({{0, 0}, passed, remaining, {0.03, 0.015}}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    planner.updatePosition(QGeoPositionInfo(QGeoCoordinate(passed.y(), passed.x()), QDateTime::currentDateTimeUtc()));
    QVERIFY(planner.guiding());
    QCOMPARE(planner.stops(), (QList<QPointF>{remaining}));
    const QPointF added(0.025, 0.012);
    QVERIFY(planner.quickActionPoint(added, 3));
    QCOMPARE(planner.stops(), (QList<QPointF>{added, remaining}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.nextTarget(), QGeoCoordinate(added.y(), added.x()));
}

void TrackTargetTest::trackApproachModesAndStartChanges()
{
    TrackApproachState state;
    const QGeoPositionInfo start(QGeoCoordinate(1, 2), QDateTime::currentDateTimeUtc());
    const QGeoPositionInfo latest(QGeoCoordinate(3, 4), QDateTime::currentDateTimeUtc());
    state.replaceStart(start);
    state.checkpoint(123);
    const auto ordinary = state.approach(latest, false, false, true, false);
    QCOMPARE(ordinary.position, start);
    QCOMPARE(ordinary.previousDistanceToFinish, -1.0);
    QVERIFY(ordinary.fromBeginning);
    QVERIFY(!ordinary.routeConnections);
    const auto resuming = state.approach(latest, false, true, false, true);
    QCOMPARE(resuming.position, start);
    QCOMPARE(resuming.previousDistanceToFinish, 123.0);
    const auto rerouting = state.approach(latest, true, false, false, true);
    QCOMPARE(rerouting.position, latest);
    QCOMPARE(rerouting.previousDistanceToFinish, 123.0);
    state.replaceStart(latest);
    QCOMPARE(state.remaining(), 123.0);
    state.restartFrom(start);
    QCOMPARE(state.start(), start);
    QCOMPARE(state.remaining(), -1.0);
    RouteTargets targets;
    state.checkpoint(80);
    targets.retargetStart(RouteQuickAction::StartSource::CurrentFix, {}, latest, &state);
    QCOMPARE(targets.start(), QPointF(4, 3));
    QCOMPARE(state.start(), latest);
    QCOMPARE(state.remaining(), 80.0);
    targets.retargetStart(RouteQuickAction::StartSource::Point, {6, 5}, latest, &state);
    QCOMPARE(targets.start(), QPointF(6, 5));
    QCOMPARE(state.start().coordinate(), QGeoCoordinate(5, 6));
    QVERIFY(state.start().timestamp().isValid());
    QCOMPARE(state.remaining(), -1.0);
    state.checkpoint(99);
    state.clear();
    QVERIFY(!state.start().isValid());
    QCOMPARE(state.remaining(), -1.0);
    QCOMPARE(rerouting.previousDistanceToFinish, 123.0); // returned approach is a copy
}

void TrackTargetTest::trackApproachSavedCheckpoint()
{
    TrackApproachState state;
    for (const QVariant &invalid : {QVariant(), QVariant(QStringLiteral("not a number")),
                                    QVariant(-1.0), QVariant(std::numeric_limits<double>::infinity()),
                                    QVariant(std::numeric_limits<double>::quiet_NaN())}) {
        state.restoreRemaining(invalid);
        QCOMPARE(state.remaining(), -1.0);
        QVERIFY(!state.savedRemaining());
    }
    state.restoreRemaining(0.0);
    QVERIFY(state.savedRemaining());
    QCOMPARE(*state.savedRemaining(), 0.0);
    state.restoreRemaining(42.5);
    QVERIFY(state.savedRemaining());
    QCOMPARE(*state.savedRemaining(), 42.5);
    state.checkpoint(std::numeric_limits<double>::infinity());
    QVERIFY(!state.savedRemaining());
}

void TrackTargetTest::quickActionSignalOrderForPendingStart()
{
    RoutePlanner planner;
    planner.beginTo({5, 0}, {});
    QCOMPARE(planner.state(), RoutePlanner::PickStart);
    QStringList events;
    connect(&planner, &RoutePlanner::stopsChanged, &planner, [&] { events.append("stops"); });
    connect(&planner, &RoutePlanner::nextTargetChanged, &planner, [&] { events.append("next"); });
    connect(&planner, &RoutePlanner::navigationTargetSelected, &planner,
            [&](const QPointF &, const QString &, bool) { events.append("selected"); });
    QVERIFY(planner.quickActionPoint({3, 0}, 3));
    // The planner's earlier stopsChanged connection emits nextTargetChanged first.
    QCOMPARE(events, (QStringList{"next", "stops", "next", "selected"}));
    events.clear();
    QVERIFY(!planner.quickActionPoint({3, 0}, 3));
    QVERIFY(events.isEmpty());
    QVERIFY(planner.quickActionPoint({3, 0}, 1));
    QCOMPARE(events, (QStringList{"selected", "next"}));
}

void TrackTargetTest::restoresTrackNavigationTargets()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(directory.filePath(QStringLiteral("track.gpx")));
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write(trackGpx), trackGpx.size());
    source.close();
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    const QPointF destination(0.03, 0);
    const QPointF stop(0.01, 0);
    {
        RoutePlanner planner;
        planner.setSettings(settings);
        planner.setProfile(RouteProvider::aircraftProfile);
        QVERIFY(planner.followTrack(&tracks, 0, 0, -1, fix));
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        QVERIFY(planner.quickActionPoint(destination, 1));
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        QVERIFY(planner.quickActionPoint(stop, 3));
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        QCOMPARE(planner.stops(), QList<QPointF>{stop});
        planner.startGuidance();
        QVERIFY(planner.guiding());
        planner.pauseGuidance();
        QVERIFY(planner.guidancePaused());
        const auto saved = settings.value(activeRoute).toMap();
        QCOMPARE(saved.value(QStringLiteral("track")).toString(), tracks.fileName(0));
        QCOMPARE(saved.value(QStringLiteral("trackTargets")).toBool(), true);
        QCOMPARE(saved.value(QStringLiteral("destination")).toPointF(), destination);
        QCOMPARE(saved.value(QStringLiteral("stops")).toList(), QVariantList{stop});
    }
    {
        RoutePlanner restored;
        restored.setSettings(settings);
        QVERIFY(restored.resumePending());
        restored.restoreNavigation(&tracks, fix);
        QTRY_VERIFY(restored.guidancePaused());
        QVERIFY(restored.followingTrack());
        QCOMPARE(restored.stops(), QList<QPointF>{stop});
        QCOMPARE(restored.navigationTargets(), (QList<QPointF>{stop, destination}));
    }
}

void TrackTargetTest::rejectsMalformedSavedTrackStop()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const QVariantMap saved{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                            {QStringLiteral("track"), QStringLiteral("missing.gpx")},
                            {QStringLiteral("segment"), 0}, {QStringLiteral("route"), -1},
                            {QStringLiteral("trackTargets"), true},
                            {QStringLiteral("destination"), QPointF(0.02, 0)},
                            {QStringLiteral("stops"), QVariantList{QPointF(0, 100)}}};
    settings.setValue(activeRoute, saved);
    RoutePlanner planner;
    planner.setSettings(settings);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    planner.restoreNavigation(nullptr, fix);
    QVERIFY(planner.resumePending());
    QCOMPARE(planner.resumeProblem(), QStringLiteral("Saved navigation data is invalid."));
    QCOMPARE(settings.value(activeRoute).toMap(), saved);
    QVERIFY(!planner.guiding());

    auto valid = saved;
    valid.insert(QStringLiteral("stops"), QVariantList{QPointF(0.01, 0)});
    settings.setValue(activeRoute, valid);
    RoutePlanner fallback;
    fallback.setSettings(settings);
    fallback.restoreNavigation(nullptr, fix);
    QTRY_VERIFY(fallback.guiding());
    QVERIFY(!fallback.followingTrack());
    QCOMPARE(fallback.navigationTargets(), (QList<QPointF>{QPointF(0.01, 0), QPointF(0.02, 0)}));
}
