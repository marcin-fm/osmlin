#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>

#include "mapview/routing/TrackTargetTest.h"
#include "routing/RoutePlanner.h"
#include "tracks/Tracks.h"

#include <QDateTime>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

namespace {

bool importDiagnosticTrack(Tracks &tracks, const QString &path, const QByteArray &points)
{
    QFile source(path);
    if (!source.open(QIODevice::WriteOnly))
        return false;
    const QByteArray gpx = QByteArrayLiteral(
        "<gpx version=\"1.1\" xmlns=\"http://www.topografix.com/GPX/1/1\"><trk><trkseg>")
        + points + QByteArrayLiteral("</trkseg></trk></gpx>");
    if (source.write(gpx) != gpx.size())
        return false;
    source.close();
    return tracks.importGpx(QUrl::fromLocalFile(path));
}

}

void TrackTargetTest::savedTrackSelectionPublishesFileIdentity()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importDiagnosticTrack(tracks, directory.filePath(QStringLiteral("a.gpx")),
        QByteArrayLiteral("<trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.01\"/>")));
    const auto file = tracks.fileName(0);
    QVERIFY(!file.isEmpty());
    QSettings settings(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setProfile(RouteProvider::aircraftProfile);

    QStringList boundaries;
    QStringList files;
    const auto observe = [&](const QString &boundary) {
        boundaries.append(boundary);
        files.append(planner.trackFollowingState().file());
    };
    connect(&planner, &RoutePlanner::trackSelectionChanged, this, [&] { observe(QStringLiteral("selection")); });
    connect(&planner, &RoutePlanner::trackChanged, this, [&] { observe(QStringLiteral("track")); });
    connect(&planner, &RoutePlanner::trackConnectRoutePointsStraightChanged, this, [&] { observe(QStringLiteral("straight")); });
    QVERIFY(planner.followTrack(&tracks, 0, -1, -1, {}));
    QCOMPARE(boundaries, (QStringList{QStringLiteral("selection"), QStringLiteral("track"), QStringLiteral("straight")}));
    QCOMPARE(files, (QStringList{file, file, file}));
    QCOMPARE(planner.trackFollowingState().file(), file);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    QVERIFY(planner.guiding());
    QCOMPARE(settings.value(QStringLiteral("navigation/activeRoute")).toMap().value(QStringLiteral("track")).toString(), file);
}

void TrackTargetTest::recoveryTrackSelectionPublishesPolicyAndIdentityInOrder()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importDiagnosticTrack(tracks, directory.filePath(QStringLiteral("saved.gpx")),
        QByteArrayLiteral("<trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.01\"/>")));
    const auto file = tracks.fileName(0);
    QVERIFY(!file.isEmpty());
    QSettings settings(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("navigation/activeRoute"),
        QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                    {QStringLiteral("track"), file},
                    {QStringLiteral("segment"), -1}, {QStringLiteral("route"), -1},
                    {QStringLiteral("paused"), true},
                    {QStringLiteral("fromBeginning"), true},
                    {QStringLiteral("routeConnections"), false}});
    RoutePlanner planner;
    planner.setSettings(settings);

    QStringList boundaries;
    QStringList files;
    const auto observe = [&](const QString &boundary) {
        boundaries.append(boundary);
        files.append(planner.trackFollowingState().file());
    };
    connect(&planner, &RoutePlanner::trackFromBeginningChanged, this,
            [&] { observe(QStringLiteral("from-beginning")); });
    connect(&planner, &RoutePlanner::trackRouteConnectionsChanged, this,
            [&] { observe(QStringLiteral("route-connections")); });
    connect(&planner, &RoutePlanner::trackSelectionChanged, this,
            [&] { observe(QStringLiteral("selection")); });
    connect(&planner, &RoutePlanner::trackChanged, this,
            [&] { observe(QStringLiteral("track")); });
    connect(&planner, &RoutePlanner::trackConnectRoutePointsStraightChanged, this,
            [&] { observe(QStringLiteral("straight")); });

    planner.restoreNavigation(&tracks,
        QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
    QCOMPARE(boundaries, (QStringList{QStringLiteral("from-beginning"),
                                      QStringLiteral("route-connections"),
                                      QStringLiteral("selection"),
                                      QStringLiteral("track"),
                                      QStringLiteral("straight")}));
    QCOMPARE(files, (QStringList{QString(), QString(), file, file, file}));
    QVERIFY(planner.followingTrack());
    QCOMPARE(planner.trackFollowingState().file(), file);
    QVERIFY(planner.trackFromBeginning());
    QVERIFY(!planner.trackRouteConnections());
    QTRY_VERIFY(planner.guidancePaused());
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
}

void TrackTargetTest::recoverySettingsReplacementAtPolicyNotificationStopsInstallation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importDiagnosticTrack(tracks, directory.filePath(QStringLiteral("saved.gpx")),
        QByteArrayLiteral("<trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.01\"/>")));
    const auto file = tracks.fileName(0);
    QVERIFY(!file.isEmpty());
    QSettings settings(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("navigation/activeRoute"),
        QVariantMap{{QStringLiteral("profile"), RouteProvider::aircraftProfile},
                    {QStringLiteral("track"), file},
                    {QStringLiteral("segment"), -1}, {QStringLiteral("route"), -1},
                    {QStringLiteral("paused"), true}});
    QSettings replacement(directory.filePath(QStringLiteral("replacement.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    int selectionSignals = 0;
    bool settingsReloaded = false;
    connect(&planner, &RoutePlanner::trackFromBeginningChanged, this, [&] {
        if (settingsReloaded)
            return;
        settingsReloaded = true;
        planner.setSettings(replacement);
    });
    connect(&planner, &RoutePlanner::trackSelectionChanged, this, [&] { ++selectionSignals; });

    planner.restoreNavigation(&tracks,
        QGeoPositionInfo(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
    QVERIFY(settingsReloaded);
    QCOMPARE(selectionSignals, 0);
    QVERIFY(!planner.followingTrack());
    QVERIFY(planner.trackFollowingState().file().isEmpty());
    QVERIFY(!planner.resumePending());
}

void TrackTargetTest::inMemoryTrackSelectionDoesNotPersistIdentity()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importDiagnosticTrack(tracks, directory.filePath(QStringLiteral("a.gpx")),
        QByteArrayLiteral("<trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.01\"/>")));
    const auto document = tracks.document(0);
    QVERIFY(document);
    QSettings settings(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(planner.followTrack({document}, {}));
    QVERIFY(planner.trackFollowingState().file().isEmpty());
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    planner.startGuidance();
    QVERIFY(planner.guiding());
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));
}

void TrackTargetTest::nestedTrackSelectionKeepsReplacementIdentity_data()
{
    QTest::addColumn<bool>("savedReplacement");
    QTest::addColumn<int>("boundary");
    QTest::newRow("selection-saved") << true << 0;
    QTest::newRow("selection-memory") << false << 0;
    QTest::newRow("track-saved") << true << 1;
    QTest::newRow("track-memory") << false << 1;
    QTest::newRow("straight-saved") << true << 2;
    QTest::newRow("straight-memory") << false << 2;
}

void TrackTargetTest::nestedTrackSelectionKeepsReplacementIdentity()
{
    QFETCH(bool, savedReplacement);
    QFETCH(int, boundary);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks outerTracks(directory.filePath(QStringLiteral("outer")));
    Tracks replacementTracks(directory.filePath(QStringLiteral("replacement")));
    QVERIFY(importDiagnosticTrack(outerTracks, directory.filePath(QStringLiteral("a.gpx")),
        QByteArrayLiteral("<trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.01\"/>")));
    QVERIFY(importDiagnosticTrack(replacementTracks, directory.filePath(QStringLiteral("b.gpx")),
        QByteArrayLiteral("<trkpt lat=\"1\" lon=\"1\"/><trkpt lat=\"1\" lon=\"1.02\"/>")));
    const auto outerFile = outerTracks.fileName(0);
    const auto replacementFile = replacementTracks.fileName(0);
    QVERIFY(!outerFile.isEmpty());
    QVERIFY(!replacementFile.isEmpty());
    QVERIFY(outerFile != replacementFile);
    const auto replacementDocument = replacementTracks.document(0);
    QVERIFY(replacementDocument);
    QSettings settings(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    planner.setProfile(RouteProvider::aircraftProfile);

    bool entered = false, nestedAccepted = false, nestedReturned = false;
    int laterTrackSignals = 0, laterStraightSignals = 0;
    QString fileAtOuterNotification, fileAfterNested;
    connect(&planner, &RoutePlanner::trackChanged, this, [&] {
        if (nestedReturned)
            ++laterTrackSignals;
    });
    connect(&planner, &RoutePlanner::trackConnectRoutePointsStraightChanged, this, [&] {
        if (nestedReturned)
            ++laterStraightSignals;
    });
    const auto replace = [&](int observed) {
        if (entered || boundary != observed || !planner.followingTrack())
            return;
        entered = true;
        fileAtOuterNotification = planner.trackFollowingState().file();
        nestedAccepted = savedReplacement
            ? planner.followTrack(&replacementTracks, 0, -1, -1, {})
            : planner.followTrack({replacementDocument}, {});
        fileAfterNested = planner.trackFollowingState().file();
        nestedReturned = true;
    };
    connect(&planner, &RoutePlanner::trackSelectionChanged, this, [&] { replace(0); });
    connect(&planner, &RoutePlanner::trackChanged, this, [&] { replace(1); });
    connect(&planner, &RoutePlanner::trackConnectRoutePointsStraightChanged, this, [&] { replace(2); });
    const bool outerAccepted = planner.followTrack(&outerTracks, 0, -1, -1, {});
    QVERIFY(entered);
    QVERIFY(nestedAccepted);
    QVERIFY(outerAccepted);
    QCOMPARE(laterTrackSignals, 0);
    QCOMPARE(laterStraightSignals, 0);
    QCOMPARE(fileAtOuterNotification, outerFile);
    QCOMPARE(fileAfterNested, savedReplacement ? replacementFile : QString());
    QCOMPARE(planner.trackFollowingState().file(), savedReplacement ? replacementFile : QString());
    QVERIFY(planner.followingTrack());
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.m_result.m_route.points.constLast(), QPointF(1.02, 1));
    planner.startGuidance();
    QVERIFY(planner.guiding());
    settings.sync();
    if (savedReplacement)
        QCOMPARE(settings.value(QStringLiteral("navigation/activeRoute")).toMap().value(QStringLiteral("track")).toString(), replacementFile);
    else
        QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));

    QSettings reopened(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    RoutePlanner restored;
    restored.setSettings(reopened);
    restored.restoreNavigation(&replacementTracks, QGeoPositionInfo(QGeoCoordinate(1, 1), QDateTime::currentDateTimeUtc()));
    if (savedReplacement) {
        QTRY_VERIFY(restored.guiding());
        QVERIFY(restored.followingTrack());
        QCOMPARE(restored.m_result.m_route.points.constLast(), QPointF(1.02, 1));
    } else {
        QVERIFY(!restored.guiding());
        QVERIFY(!restored.followingTrack());
    }
}

void TrackTargetTest::trackPolicyReentryKeepsSelectionNotifications_data()
{
    QTest::addColumn<int>("boundary");
    QTest::addColumn<int>("policy");
    for (int boundary = 0; boundary != 3; ++boundary) {
        for (int policy = 0; policy != 3; ++policy) {
            const auto name = QByteArray::number(boundary) + '-' + QByteArray::number(policy);
            QTest::newRow(name.constData()) << boundary << policy;
        }
    }
}

void TrackTargetTest::trackPolicyReentryKeepsSelectionNotifications()
{
    QFETCH(int, boundary);
    QFETCH(int, policy);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importDiagnosticTrack(tracks, directory.filePath(QStringLiteral("a.gpx")),
        QByteArrayLiteral("<trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.01\"/>")));
    const auto file = tracks.fileName(0);
    QVERIFY(!file.isEmpty());
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    bool entered = false, inPolicy = false;
    int selectionSignals = 0, trackSignals = 0, straightSignals = 0, routeSignals = 0;
    int routeSignalsAfterPolicy = -1;
    QString fileAtPolicy;
    const auto changePolicy = [&](int observed) {
        if (entered || boundary != observed || !planner.followingTrack())
            return;
        entered = true;
        fileAtPolicy = planner.trackFollowingState().file();
        inPolicy = true;
        if (policy == 0)
            planner.setTrackFromBeginning(true);
        else if (policy == 1)
            planner.setTrackRouteConnections(false);
        else
            planner.setTrackConnectRoutePointsStraight(true);
        inPolicy = false;
        routeSignalsAfterPolicy = routeSignals;
    };
    connect(&planner, &RoutePlanner::routeChanged, this, [&] { ++routeSignals; });
    connect(&planner, &RoutePlanner::trackSelectionChanged, this, [&] {
        if (!planner.followingTrack()) return;
        ++selectionSignals;
        changePolicy(0);
    });
    connect(&planner, &RoutePlanner::trackChanged, this, [&] {
        if (!planner.followingTrack()) return;
        ++trackSignals;
        changePolicy(1);
    });
    connect(&planner, &RoutePlanner::trackConnectRoutePointsStraightChanged, this, [&] {
        if (!planner.followingTrack() || inPolicy) return;
        ++straightSignals;
        changePolicy(2);
    });
    QVERIFY(planner.followTrack(&tracks, 0, -1, -1, {}));
    QVERIFY(entered);
    QCOMPARE(fileAtPolicy, file);
    QCOMPARE(planner.trackFollowingState().file(), file);
    QCOMPARE(selectionSignals, 1);
    QCOMPARE(trackSignals, 1);
    QCOMPARE(straightSignals, 1);
    QVERIFY(routeSignalsAfterPolicy > 0);
    QCOMPARE(routeSignals, routeSignalsAfterPolicy + 1);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.m_result.m_route.points.constLast(), QPointF(0.01, 0));
}

void TrackTargetTest::trackSelectionClearStopsOuterPublication_data()
{
    QTest::addColumn<int>("boundary");
    QTest::newRow("selection") << 0;
    QTest::newRow("track") << 1;
    QTest::newRow("straight") << 2;
}

void TrackTargetTest::trackSelectionClearStopsOuterPublication()
{
    QFETCH(int, boundary);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importDiagnosticTrack(tracks, directory.filePath(QStringLiteral("a.gpx")),
        QByteArrayLiteral("<trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.01\"/>")));
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    bool entered = false, returned = false;
    int laterTrack = 0, laterStraight = 0, laterRoute = 0;
    const auto cancel = [&](int observed) {
        if (entered || boundary != observed || !planner.followingTrack())
            return;
        entered = true;
        planner.clear();
        returned = true;
    };
    connect(&planner, &RoutePlanner::trackSelectionChanged, this, [&] { cancel(0); });
    connect(&planner, &RoutePlanner::trackChanged, this, [&] {
        if (returned) ++laterTrack;
        cancel(1);
    });
    connect(&planner, &RoutePlanner::trackConnectRoutePointsStraightChanged, this, [&] {
        if (returned) ++laterStraight;
        cancel(2);
    });
    connect(&planner, &RoutePlanner::routeChanged, this, [&] {
        if (returned) ++laterRoute;
    });
    QVERIFY(planner.followTrack(&tracks, 0, -1, -1, {}));
    QVERIFY(entered);
    QVERIFY(!planner.followingTrack());
    QVERIFY(planner.trackFollowingState().file().isEmpty());
    QCOMPARE(laterTrack, 0);
    QCOMPARE(laterStraight, 0);
    QCOMPARE(laterRoute, 0);
}

void TrackTargetTest::stopDuringTrackSelectionStillCalculates_data()
{
    QTest::addColumn<int>("boundary");
    QTest::newRow("selection") << 0;
    QTest::newRow("track") << 1;
    QTest::newRow("straight") << 2;
}

void TrackTargetTest::stopDuringTrackSelectionStillCalculates()
{
    QFETCH(int, boundary);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importDiagnosticTrack(tracks, directory.filePath(QStringLiteral("a.gpx")),
        QByteArrayLiteral("<trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.01\"/>")));
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    const auto file = tracks.fileName(0);
    bool entered = false;
    int selectionSignals = 0, trackSignals = 0, straightSignals = 0;
    const auto stop = [&](int observed) {
        if (entered || boundary != observed || !planner.followingTrack())
            return;
        entered = true;
        planner.stopGuidance();
    };
    connect(&planner, &RoutePlanner::trackSelectionChanged, this, [&] {
        if (planner.followingTrack()) ++selectionSignals;
        stop(0);
    });
    connect(&planner, &RoutePlanner::trackChanged, this, [&] {
        if (planner.followingTrack()) ++trackSignals;
        stop(1);
    });
    connect(&planner, &RoutePlanner::trackConnectRoutePointsStraightChanged, this, [&] {
        if (planner.followingTrack()) ++straightSignals;
        stop(2);
    });
    QVERIFY(planner.followTrack(&tracks, 0, -1, -1, {}));
    QVERIFY(entered);
    QCOMPARE(selectionSignals, 1);
    QCOMPARE(trackSignals, 1);
    QCOMPARE(straightSignals, 1);
    QCOMPARE(planner.trackFollowingState().file(), file);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.m_result.m_route.points.constLast(), QPointF(0.01, 0));
}

void TrackTargetTest::trackSettingsReloadAfterNestedCalculation()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importDiagnosticTrack(tracks, directory.filePath(QStringLiteral("a.gpx")),
        QByteArrayLiteral("<trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.01\"/>"
                          "<trkpt lat=\"0\" lon=\"0.02\"/><trkpt lat=\"0\" lon=\"0.03\"/>")));
    QSettings settings(directory.filePath(QStringLiteral("route.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("routing/gpxPassWholeRoute"), false);
    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    bool policyChanged = false, settingsReloaded = false;
    connect(&planner, &RoutePlanner::trackSelectionChanged, this, [&] {
        if (!planner.followingTrack() || policyChanged) return;
        policyChanged = true;
        planner.setTrackFromBeginning(true);
    });
    connect(&planner, &RoutePlanner::trackChanged, this, [&] {
        if (!planner.followingTrack() || settingsReloaded) return;
        settingsReloaded = true;
        planner.setSettings(settings);
    });
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0.02), QDateTime::currentDateTimeUtc());
    QVERIFY(planner.followTrack(&tracks, 0, -1, -1, fix));
    QVERIFY(policyChanged);
    QVERIFY(settingsReloaded);
    QVERIFY(!planner.trackFromBeginning());
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QVERIFY(!planner.m_result.m_route.points.contains(QPointF(0, 0)));
    QCOMPARE(planner.m_result.m_route.points.constLast(), QPointF(0.03, 0));
}

void TrackTargetTest::transitProfileStopDuringTrackSelection()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(importDiagnosticTrack(tracks, directory.filePath(QStringLiteral("a.gpx")),
        QByteArrayLiteral("<trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.01\"/>")));
    RoutePlanner planner;
    planner.setProfile(RouteProvider::transitProfile);
    QCOMPARE(planner.profile(), RouteProvider::transitProfile);
    bool stopped = false;
    connect(&planner, &RoutePlanner::profileChanged, this, [&] {
        if (stopped) return;
        stopped = true;
        planner.stopGuidance();
    });
    QVERIFY(planner.followTrack(&tracks, 0, -1, -1, {}));
    QVERIFY(stopped);
    QCOMPARE(planner.profile(), QStringLiteral("pedestrian"));
    QVERIFY(planner.followingTrack());
    QCOMPARE(planner.trackFollowingState().file(), tracks.fileName(0));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
}

void TrackTargetTest::transitVoiceCatalogReentry_data()
{
    QTest::addColumn<int>("action");
    QTest::newRow("saved-replacement") << 0;
    QTest::newRow("memory-replacement") << 1;
    QTest::newRow("clear") << 2;
    QTest::newRow("settings-reload") << 3;
}

void TrackTargetTest::transitVoiceCatalogReentry()
{
    QFETCH(int, action);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks outer(directory.filePath(QStringLiteral("outer")));
    Tracks replacement(directory.filePath(QStringLiteral("replacement")));
    QVERIFY(importDiagnosticTrack(outer, directory.filePath(QStringLiteral("a.gpx")),
        QByteArrayLiteral("<trkpt lat=\"0\" lon=\"0\"/><trkpt lat=\"0\" lon=\"0.01\"/>")));
    QVERIFY(importDiagnosticTrack(replacement, directory.filePath(QStringLiteral("b.gpx")),
        QByteArrayLiteral("<trkpt lat=\"1\" lon=\"1\"/><trkpt lat=\"1\" lon=\"1.02\"/>")));
    const auto outerFile = outer.fileName(0);
    const auto replacementFile = replacement.fileName(0);
    const auto document = replacement.document(0);
    QVERIFY(!outerFile.isEmpty());
    QVERIFY(!replacementFile.isEmpty());
    QVERIFY(document);
    QSettings settings(directory.filePath(QStringLiteral("route.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("routing/gpxPassWholeRoute"), true);
    RoutePlanner planner;
    planner.setProfile(RouteProvider::transitProfile);
    QCOMPARE(planner.profile(), RouteProvider::transitProfile);
    bool entered = false, nestedAccepted = false, sawPedestrian = false;
    connect(&planner, &RoutePlanner::voiceProvidersChanged, this, [&] {
        if (entered) return;
        entered = true;
        sawPedestrian = planner.profile() == QStringLiteral("pedestrian");
        if (action == 0)
            nestedAccepted = planner.followTrack(&replacement, 0, -1, -1, {});
        else if (action == 1)
            nestedAccepted = planner.followTrack({document}, {});
        else if (action == 2)
            planner.clear();
        else
            planner.setSettings(settings);
    });
    const bool outerAccepted = planner.followTrack(&outer, 0, -1, -1, {});
    QVERIFY(entered);
    QVERIFY(sawPedestrian);
    if (action == 0 || action == 1) {
        QVERIFY(nestedAccepted);
        QVERIFY(!outerAccepted);
        QVERIFY(planner.followingTrack());
        QCOMPARE(planner.trackFollowingState().file(), action == 0 ? replacementFile : QString());
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        QCOMPARE(planner.m_result.m_route.points.constLast(), QPointF(1.02, 1));
    } else if (action == 2) {
        QVERIFY(!outerAccepted);
        QVERIFY(!planner.followingTrack());
        QVERIFY(planner.trackFollowingState().file().isEmpty());
    } else {
        QVERIFY(outerAccepted);
        QVERIFY(planner.followingTrack());
        QCOMPARE(planner.trackFollowingState().file(), outerFile);
        QVERIFY(planner.trackFromBeginning());
        QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
        QCOMPARE(planner.m_result.m_route.points.constLast(), QPointF(0.01, 0));
    }
}
