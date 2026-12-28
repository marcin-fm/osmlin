#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "mapview/routing/TrackTargetTest.h"
#include "mapview/routing/speech/SpokenManeuverTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/TestSupport.h"
#include "fixtures/MapDownloadFixtures.h"
#include "map/MapView.h"
#include "tracks/Tracks.h"
#include "offline-maps/MapCatalog.h"
#include "routing/RouteProvider.h"
#include "routing/RouteProgress.h"
#include "routing/announcements/RecordedVoice.h"
#include "settings/ApplicationProfiles.h"
#include "tracks/TrackStartPointFinder.h"
#include "mapview/routing/TimedGpxFixture.h"

#include <QByteArray>
#include <QAccessible>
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

using CheckedTouch::tapControl;

void SpokenManeuverTest::followsSavedTurnWithStraight()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    // Saved, speakable straight directions survive real GPX import and can
    // follow a turn inside its approach window.
    QFile straightSource(directory.filePath(QStringLiteral("straight-following.gpx")));
    QVERIFY(straightSource.open(QIODevice::WriteOnly));
    const QByteArray straightGpx = R"(<gpx version="1.1" creator="OsmAndRouterV2"
        xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net">
        <trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.00225"/>
        <trkpt lat="0.00045" lon="0.00225"/><trkpt lat="0.002" lon="0.00225"/>
        <extensions><osmand:route>
        <osmand:segment startTrkptIdx="1" length="2" segmentTime="60" turnType="TL"/>
        <osmand:segment startTrkptIdx="2" length="2" segmentTime="60" turnType="C"/>
        </osmand:route></extensions></trkseg></trk></gpx>)";
    QCOMPARE(straightSource.write(straightGpx), straightGpx.size());
    straightSource.close();
    Tracks straightTracks(directory.filePath(QStringLiteral("straight-tracks")));
    QVERIFY(straightTracks.importGpx(QUrl::fromLocalFile(straightSource.fileName())));
    RoutePlanner straightPlanner;
    QVERIFY(straightPlanner.followTrack(&straightTracks, 0, -1, -1, {}));
    QTRY_COMPARE(straightPlanner.state(), RoutePlanner::Ready);
    straightPlanner.setAvailableVoiceEngines({QStringLiteral("recorded:en_0.voice.zip")});
    straightPlanner.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
    straightPlanner.m_progressSession.matcher().reset(straightPlanner.m_result.m_route);
    QGeoPositionInfo straightFix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    straightFix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
    const auto straightProgress = straightPlanner.m_progressSession.matcher().advance(straightFix, straightPlanner.m_result.m_route, 12);
    QVERIFY(straightProgress.spokenStep >= 0);
    QVERIFY(straightProgress.followingStep >= 0);
    QCOMPARE(straightPlanner.m_result.m_route.steps.at(straightProgress.spokenStep).turn, QStringLiteral("TL"));
    QCOMPARE(straightPlanner.m_result.m_route.steps.at(straightProgress.followingStep).turn, QStringLiteral("C"));
    QVERIFY(straightProgress.spokenDistance > 187.5 && straightProgress.spokenDistance < 275);
    QVERIFY(straightProgress.followingDistance > 0 && straightProgress.followingDistance < 100);
    QSignalSpy straightCommands(&straightPlanner, &RoutePlanner::speakCommands);
    QSignalSpy straightText(&straightPlanner, &RoutePlanner::speak);
    straightPlanner.announce(straightProgress, straightFix);
    QCOMPARE(straightCommands.size(), 1);
    const auto firstTurn = straightCommands.first().at(1).toList();
    QCOMPARE(firstTurn.size(), 1);
    QCOMPARE(firstTurn.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("turn"));
    QVERIFY(straightText.isEmpty());

}

void SpokenManeuverTest::readsSavedRoundaboutAngle()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile leftSource(directory.filePath(QStringLiteral("left-roundabout.gpx")));
    QVERIFY(leftSource.open(QIODevice::WriteOnly));
    const QByteArray leftGpx = R"(<gpx version="1.1" creator="OsmAndRouterV2"
        xmlns="http://www.topografix.com/GPX/1/1" xmlns:osmand="https://osmand.net">
        <trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.003"/>
        <trkpt lat="0.003" lon="0.003"/><extensions><osmand:route>
        <osmand:segment startTrkptIdx="1" length="2" segmentTime="60" turnType="RNLB2" turnAngle="-137.5"/>
        </osmand:route></extensions></trkseg></trk></gpx>)";
    QCOMPARE(leftSource.write(leftGpx), leftGpx.size());
    leftSource.close();
    Tracks leftTracks(directory.filePath(QStringLiteral("left-tracks")));
    QVERIFY(leftTracks.importGpx(QUrl::fromLocalFile(leftSource.fileName())));
    RoutePlanner leftPlanner;
    QVERIFY(leftPlanner.followTrack(&leftTracks, 0, -1, -1, {}));
    QTRY_COMPARE(leftPlanner.state(), RoutePlanner::Ready);
    auto leftStep = std::find_if(leftPlanner.m_result.m_route.steps.cbegin(), leftPlanner.m_result.m_route.steps.cend(),
                                 [](const auto &step) { return step.turn == QStringLiteral("RNLB2"); });
    QVERIFY(leftStep != leftPlanner.m_result.m_route.steps.cend());
    QCOMPARE(leftStep->turnAngle, -137.5);
    leftPlanner.setAvailableVoiceEngines({QStringLiteral("recorded:en_0.voice.zip")});
    leftPlanner.setVoiceProvider(QStringLiteral("recorded:en_0.voice.zip"));
    QSignalSpy leftCommands(&leftPlanner, &RoutePlanner::speakCommands);
    RouteProgress::Update leftProgress;
    leftProgress.spokenStep = std::distance(leftPlanner.m_result.m_route.steps.cbegin(), leftStep);
    leftProgress.spokenDistance = 10;
    QGeoPositionInfo leftFix({0, 0.0029}, QDateTime::currentDateTimeUtc());
    leftFix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
    leftPlanner.announce(leftProgress, leftFix);
    QCOMPARE(leftCommands.size(), 1);
    const auto leftCommand = leftCommands.first().at(1).toList().first().toMap();
    QCOMPARE(leftCommand.value(QStringLiteral("name")).toString(), QStringLiteral("roundabout"));
    QCOMPARE(leftCommand.value(QStringLiteral("args")).toList().at(1).toDouble(), -137.5);
    QCOMPARE(leftCommand.value(QStringLiteral("args")).toList().at(2).toInt(), 2);
    QFile defaultSource(directory.filePath(QStringLiteral("default-angle.gpx")));
    QVERIFY(defaultSource.open(QIODevice::WriteOnly));
    auto defaultGpx = leftGpx;
    defaultGpx.replace(" turnAngle=\"-137.5\"", "");
    QCOMPARE(defaultSource.write(defaultGpx), defaultGpx.size());
    defaultSource.close();
    Tracks defaultTracks(directory.filePath(QStringLiteral("default-tracks")));
    QVERIFY(defaultTracks.importGpx(QUrl::fromLocalFile(defaultSource.fileName())));
    RoutePlanner defaultPlanner;
    QVERIFY(defaultPlanner.followTrack(&defaultTracks, 0, -1, -1, {}));
    QTRY_COMPARE(defaultPlanner.state(), RoutePlanner::Ready);
    const auto defaultStep = std::find_if(defaultPlanner.m_result.m_route.steps.cbegin(), defaultPlanner.m_result.m_route.steps.cend(),
                                          [](const auto &step) { return step.turn == QStringLiteral("RNLB2"); });
    QVERIFY(defaultStep != defaultPlanner.m_result.m_route.steps.cend());
    QCOMPARE(defaultStep->turnAngle, 0.0);
}

void MapViewTest::announcesTrackTurns()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(directory.filePath(QStringLiteral("corner.gpx")));
    QVERIFY(source.open(QIODevice::WriteOnly));
    const QByteArray gpx = R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.003"/>
        <trkpt lat="0.003" lon="0.003"/></trkseg></trk></gpx>)";
    QCOMPARE(source.write(gpx), gpx.size());
    source.close();
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source.fileName())));
    QSettings settings(directory.filePath(QStringLiteral("navigation.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    QVERIFY(planner.followTrack(&tracks, 0, -1, -1, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    QSignalSpy stops(&planner, &RoutePlanner::stopSpeaking);
    const auto report = [&](double longitude, double latitude, int time) {
        QGeoPositionInfo fix({latitude, longitude}, QDateTime::fromSecsSinceEpoch(time, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
        fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
        fix.setAttribute(QGeoPositionInfo::Direction, latitude == 0 ? 90 : 0);
        planner.updatePosition(fix);
    };
    planner.startGuidance();
    QCOMPARE(speech.count(), 1);
    QVERIFY(speech.takeFirst().first().toString().startsWith(QStringLiteral("Route calculated.")));
    report(0.001, 0, 1);
    QCOMPARE(speech.count(), 1);
    QVERIFY(speech.first().first().toString().contains(QStringLiteral("Turn left")));
    QCOMPARE(planner.navigation().value(QStringLiteral("turn")).toString(), QStringLiteral("TL"));
    QVERIFY(!planner.navigation().contains(QStringLiteral("streetName")));
    QVERIFY(!planner.navigation().value(QStringLiteral("arrival")).toString().isEmpty());
    planner.setShowArrivalTime(false);
    report(0.0011, 0, 2);
    QCOMPARE(speech.count(), 1);
    planner.setVoiceMuted(true);
    QCOMPARE(stops.count(), 2);
    report(0.0025, 0, 3);
    QCOMPARE(speech.count(), 1);

    RoutePlanner restored;
    restored.setSettings(settings);
    QVERIFY(restored.voiceMuted());
    QVERIFY(!restored.showArrivalTime());
    restored.setProfile(QStringLiteral("bicycle"));
    QVERIFY(!restored.voiceMuted());
    QVERIFY(restored.showArrivalTime());

    planner.setVoiceMuted(false);
    report(0.003, 0.001, 4);
    report(0.003, 0.00295, 5);
    QVERIFY(!planner.guiding());
    QVERIFY(planner.navigation().isEmpty());
    QVERIFY(planner.arrivalPending());
    QCOMPARE(speech.last().first().toString(), QStringLiteral("You have arrived."));
    planner.continueAfterArrival();
    QVERIFY(!planner.arrivalPending());
    planner.startGuidance();
    report(0.003, 0.00295, 6);
    QVERIFY(planner.arrivalPending());
    planner.recalculateAfterArrival();
    QTRY_VERIFY(planner.guiding());
    report(0.003, 0.00295, 7);
    QVERIFY(planner.arrivalPending());
    planner.finishArrival();
    QCOMPARE(planner.state(), RoutePlanner::Idle);
}

void MapViewTest::selectsTrackPass()
{
    const QList<QPointF> path{{0, 0}, {0.005, 0}, {0.01, 0}, {0.01, 0.0001},
                              {0.005, 0.0001}, {0, 0.0001}};
    const auto fixAt = [](double lon, double lat, double bearing, double speed = 5) {
        QGeoPositionInfo fix({lat, lon}, QDateTime::currentDateTimeUtc());
        fix.setAttribute(QGeoPositionInfo::Direction, bearing);
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, speed);
        return fix;
    };
    const auto westbound = fixAt(0.005, 0.00008, 270);
    QCOMPARE(TrackStartPointFinder::find(path, westbound), 4);
    QCOMPARE(TrackStartPointFinder::find(path, fixAt(0.005, 0.00008, 90)), 1);
    QCOMPARE(TrackStartPointFinder::find(path, fixAt(0.005, 0.00008, 270, 0)), 1);
    QCOMPARE(TrackStartPointFinder::find(path, westbound, -1, true), 1);
    const auto closure = fixAt(0.00005, 0.0001, 270);
    QCOMPARE(TrackStartPointFinder::find(path, closure), 0);
    QCOMPARE(TrackStartPointFinder::find(path, closure, 50), 5);
    auto loop = std::make_shared<OsmAnd::GpxDocument>();
    auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    for (const auto &point : path) {
        auto entry = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        entry->position = {point.y(), point.x()};
        segment->points.append(entry);
    }
    track->segments.append(segment);
    loop->tracks.append(track);
    RouteProvider::TrackApproach resume{closure, 50, true, false};
    const auto remaining = RouteProvider::followTrack({loop}, {}, QStringLiteral("bicycle"), resume);
    QVERIFY(remaining.error.isEmpty());
    QVERIFY(!remaining.points.contains(path.at(1)));
    QCOMPARE(remaining.points.constLast(), path.constLast());
    QCOMPARE(TrackStartPointFinder::find({}, closure), 0);
    QCOMPARE(TrackStartPointFinder::find(path, {}), 0);
}

struct GuidanceLoop
{
    using Document = OsmAnd::GpxDocument;
    std::shared_ptr<Document> document = std::make_shared<Document>();
    std::shared_ptr<Document::TrkSegment> segment = std::make_shared<Document::TrkSegment>();
    const QList<QPointF> path{{0, 0}, {0.005, 0}, {0.01, 0}, {0.01, 0.005}, {0.01, 0.01},
                             {0.005, 0.01}, {0, 0.01}, {0, 0.005}, {0, 0.001}, {0, 0.0004}};

    void populate()
    {
        auto track = std::make_shared<Document::Track>();
        QVERIFY(QGeoCoordinate(path.constFirst().y(), path.constFirst().x()).distanceTo(
                    QGeoCoordinate(path.constLast().y(), path.constLast().x())) > 25);
        for (const auto &point : path) {
            auto entry = std::make_shared<Document::WptPt>();
            entry->position = {point.y(), point.x()};
            segment->points.append(entry);
        }
        track->segments.append(segment);
        document->tracks.append(track);
    }

    static QGeoPositionInfo fixAt(const QPointF &point, double bearing) {
        QGeoPositionInfo fix({point.y(), point.x()}, QDateTime::currentDateTimeUtc());
        fix.setAttribute(QGeoPositionInfo::Direction, bearing);
        fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
        return fix;
    }
};

void MapViewTest::rejoinsTrackWithoutRestartingLoop()
{
    GuidanceLoop loop;
    loop.populate();
    if (QTest::currentTestFailed())
        return;
    const auto &document = loop.document;
    const auto &path = loop.path;
    const auto fixAt = GuidanceLoop::fixAt;
    const auto &segment = loop.segment;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("routing.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    QVERIFY(!planner.trackFromBeginning());
    QVERIFY(planner.followTrack({document}, fixAt(path.at(3), 0)));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.points(), path.sliced(3));
    planner.setTrackFromBeginning(true);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.points().sliced(1), path);

    RoutePlanner restored;
    restored.setSettings(settings);
    QVERIFY(restored.trackFromBeginning());
    QVERIFY(restored.followTrack({document}, {}));
    QTRY_COMPARE(restored.state(), RoutePlanner::Ready);
    QCOMPARE(restored.points(), path);
    restored.startGuidance();
    restored.updatePosition(fixAt(path.constFirst(), 90));
    const auto activePoints = restored.points();
    const auto activeTarget = restored.nextTarget();
    const auto activeSaved = settings.value(QStringLiteral("navigation/activeRoute"));
    QVERIFY(!restored.followTrack({document, 999, -1}, {}));
    QVERIFY(!restored.followTrack({document, -1, 999}, {}));
    QVERIFY(!restored.followTrack({document, -2, -1}, {}));
    auto empty = std::make_shared<OsmAnd::GpxDocument>();
    QVERIFY(!restored.followTrack({empty}, {}));
    auto attached = std::make_shared<OsmAnd::GpxDocument>();
    attached->creator = QStringLiteral("OsmAndRouterV2");
    auto attachedTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto attachedSegment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    attachedSegment->points = segment->points;
    attachedSegment->routeSegments.append(std::make_shared<OsmAnd::GpxDocument::RouteSegment>());
    attachedTrack->segments.append(attachedSegment);
    attached->tracks.append(attachedTrack);
    RouteProvider::TrackSelection reversed{attached};
    reversed.reverse = true;
    QVERIFY(!RouteProvider::hasNavigableTrackSelection(reversed));
    QVERIFY(!restored.followTrack(reversed, {}));
    QVERIFY(restored.guiding());
    QCOMPARE(restored.points(), activePoints);
    QCOMPARE(restored.nextTarget(), activeTarget);
    QCOMPARE(settings.value(QStringLiteral("navigation/activeRoute")), activeSaved);
    const QPointF changedEnd(-0.02, 0.0001);
    QVERIFY(restored.quickActionPoint(changedEnd, 2));
    QTRY_COMPARE(restored.state(), RoutePlanner::Ready);
    QVERIFY(restored.guiding());
    QCOMPARE(restored.m_result.m_route.stopIndices.size(), 1);
    QCOMPARE(restored.m_result.m_route.points.at(restored.m_result.m_route.stopIndices.constFirst()), path.constLast());
    QCOMPARE(restored.nextTarget(), QGeoCoordinate(path.constLast().y(), path.constLast().x()));
    QCOMPARE(restored.points().constLast(), changedEnd);
    QVERIFY(restored.quickActionRemoveNext());
    QTRY_COMPARE(restored.state(), RoutePlanner::Ready);
    QVERIFY(restored.guiding());
    QCOMPARE(restored.nextTarget(), QGeoCoordinate(changedEnd.y(), changedEnd.x()));
    QCOMPARE(restored.points().constLast(), changedEnd);
    // Passing a followed-track intermediate advances the target, including
    // when the next recalculation starts after that point.
    QVERIFY(restored.quickActionPoint(path.at(2), 3));
    QTRY_COMPARE(restored.state(), RoutePlanner::Ready);
    QCOMPARE(restored.nextTarget(), QGeoCoordinate(path.at(2).y(), path.at(2).x()));
    restored.updatePosition(fixAt(path.at(1), 90));
    restored.updatePosition(fixAt(path.at(2), 90));
    QTRY_COMPARE(restored.nextTarget(), QGeoCoordinate(changedEnd.y(), changedEnd.x()));
    QVERIFY(restored.stops().isEmpty());
    restored.stopGuidance();
    QVERIFY(restored.followTrack({document}, {}));
    QTRY_COMPARE(restored.state(), RoutePlanner::Ready);
    restored.startGuidance();
    restored.updatePosition(fixAt(path.constFirst(), 90));
    for (int index = 1; index < 9; ++index) {
        const auto &previous = path.at(index - 1);
        const auto &point = path.at(index);
        const QGeoCoordinate from(previous.y(), previous.x());
        const QGeoCoordinate to(point.y(), point.x());
        restored.updatePosition(fixAt(point, from.azimuthTo(to)));
    }
    QVERIFY(restored.guiding());
    const QPointF detour(-0.002, 0.0002);
    restored.updatePosition(fixAt(detour, 270));
    QCOMPARE(restored.guidance(), QStringLiteral("Recalculating route…"));
    QTRY_COMPARE(restored.points().constFirst(), detour);
    QCOMPARE(restored.points().constLast(), path.constLast());
    QVERIFY(restored.points().size() <= 3);
    restored.updatePosition(fixAt(path.constLast(), 90));
    QVERIFY(!restored.guiding());
    QCOMPARE(restored.guidance(), QStringLiteral("You have arrived."));
}

void TrackTargetTest::rejectsInvalidTrackOverRouteFallback()
{
    GuidanceLoop loop;
    loop.populate();
    if (QTest::currentTestFailed())
        return;
    const auto &segment = loop.segment;
    const auto &document = loop.document;
    auto routeOnly = std::make_shared<OsmAnd::GpxDocument>();
    auto route = std::make_shared<OsmAnd::GpxDocument::Route>();
    route->points = segment->points;
    routeOnly->routes.append(route);
    QVERIFY(RouteProvider::hasNavigableTrackSelection({routeOnly}));
    QVERIFY(RouteProvider::followTrack({routeOnly}, {}, RouteProvider::aircraftProfile).error.isEmpty());
    QVERIFY(RouteProvider::hasNavigableTrackSelection({document}));
    auto invalidSegment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    auto invalidPoint = std::make_shared<OsmAnd::GpxDocument::WptPt>();
    invalidPoint->position = {999, 999};
    invalidSegment->points.append(invalidPoint);
    auto invalidTrack = std::make_shared<OsmAnd::GpxDocument::Track>();
    invalidTrack->segments.append(invalidSegment);
    routeOnly->tracks.append(invalidTrack);
    QVERIFY(!RouteProvider::hasNavigableTrackSelection({routeOnly}));
    QVERIFY(!RouteProvider::followTrack({routeOnly}, {}, RouteProvider::aircraftProfile).error.isEmpty());
}

void TrackTargetTest::replacesLoopStartDuringGuidance()
{
    GuidanceLoop loop;
    loop.populate();
    if (QTest::currentTestFailed())
        return;
    const auto &document = loop.document;
    const auto &path = loop.path;
    const auto fixAt = GuidanceLoop::fixAt;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings replacementSettings(directory.filePath(QStringLiteral("replacement.ini")), QSettings::IniFormat);
    RoutePlanner replacement;
    replacement.setSettings(replacementSettings);
    QVERIFY(replacement.followTrack({document}, {}));
    QTRY_COMPARE(replacement.state(), RoutePlanner::Ready);
    replacement.startGuidance();
    for (int index = 0; index < 9; ++index)
        replacement.updatePosition(fixAt(path.at(index), 90));
    QVERIFY(replacement.guiding());
    QVERIFY(replacement.trackFollowingState().approachState().remaining() > 0);
    QVERIFY(replacement.quickActionPoint(path.constFirst(), 0));
    QCOMPARE(replacement.trackFollowingState().approachState().remaining(), -1.0);
    QTRY_COMPARE(replacement.state(), RoutePlanner::Ready);
    QVERIFY(replacement.guiding());
    QCOMPARE(replacement.points().constFirst(), path.constFirst());
    QCOMPARE(replacement.points().constLast(), path.constLast());
    QCoreApplication::processEvents();
    QVERIFY(!replacement.arrivalPending());
    QVERIFY(replacement.guiding());
}

void MapViewTest::reversesOrdinaryTrackDestination_data()
{
    QTest::addColumn<double>("offset");
    QTest::addColumn<bool>("moves");
    QTest::newRow("near") << 0.00005 << true;
    QTest::newRow("far") << 0.00015 << false;
    QTest::newRow("just-under-10m") << 0.000089906 << true;
    QTest::newRow("just-over-10m") << 0.000089908 << false;
    QTest::newRow("exactly-10m") << (10.0 / (6372800.0 * std::acos(-1.0) / 180.0)) << false;
}

void MapViewTest::reversesOrdinaryTrackDestination()
{
    QFETCH(double, offset);
    QFETCH(bool, moves);
    using Document = OsmAnd::GpxDocument;
    auto document = std::make_shared<Document>();
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    const QPointF first(0, 0), last(0.01, 0);
    for (const auto &point : {first, QPointF(0.005, 0), last}) {
        auto entry = std::make_shared<Document::WptPt>();
        entry->position = {point.y(), point.x()};
        segment->points.append(entry);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    const QPointF destination(last.x(), offset);
    const double distance = OsmAnd::Utilities::distance(last.x(), last.y(), destination.x(), destination.y());
    if (QByteArray(QTest::currentDataTag()) == "exactly-10m")
        QCOMPARE(distance, 10.0);
    else
        QVERIFY(moves ? distance < 10 : distance > 10);

    RoutePlanner planner;
    planner.setProfile(RouteProvider::aircraftProfile);
    const QGeoPositionInfo fix({0, 0.001}, QDateTime::currentDateTimeUtc());
    QVERIFY(planner.followTrack({document}, fix));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QTRY_VERIFY(!planner.m_calculationLifecycle.scheduler.m_busy);
    QVERIFY(planner.quickActionPoint(destination, 1));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QTRY_VERIFY(!planner.m_calculationLifecycle.scheduler.m_busy);
    QCOMPARE(planner.m_planning.targets.m_end, destination);
    const auto originalStart = planner.trackFollowingState().approachState().start();
    planner.reverse();
    QCOMPARE(planner.m_planning.targets.m_end, moves ? first : destination);
    QCOMPARE(planner.trackFollowingState().approachState().start(), originalStart);
    QTRY_VERIFY(!planner.m_calculationLifecycle.scheduler.m_busy);
}

void MapViewTest::reversalYieldsToTargetObserver_data()
{
    QTest::addColumn<QString>("boundary");
    QTest::addColumn<bool>("destroy");
    for (const auto name : {"stops", "destination", "track-destination", "track"}) {
        QTest::newRow(qPrintable(QString::fromLatin1(name) + "-replace")) << QString::fromLatin1(name) << false;
        QTest::newRow(qPrintable(QString::fromLatin1(name) + "-delete")) << QString::fromLatin1(name) << true;
    }
}

void MapViewTest::reversalYieldsToTargetObserver()
{
    QFETCH(QString, boundary);
    QFETCH(bool, destroy);
    auto owner = std::make_unique<RoutePlanner>();
    auto *planner = owner.get();
    planner->m_state = RoutePlanner::Ready;
    planner->m_planning.targets.m_destinationSet = true;
    planner->m_planning.targets.m_end = {0.01, 0};
    auto signal = &RoutePlanner::nextTargetChanged;
    if (boundary.startsWith("track")) {
        using Document = OsmAnd::GpxDocument;
        auto document = std::make_shared<Document>();
        auto track = std::make_shared<Document::Track>();
        auto segment = std::make_shared<Document::TrkSegment>();
        for (const double longitude : {0.0, 0.01}) {
            auto point = std::make_shared<Document::WptPt>();
            point->position = {0, longitude};
            segment->points.append(point);
        }
        track->segments.append(segment);
        document->tracks.append(track);
        planner->trackFollowingState().setSelection({document});
        if (boundary == "track")
            signal = &RoutePlanner::trackChanged;
    } else if (boundary == "stops") {
        planner->m_planning.targets.m_stops = {{0.003, 0}, {0.006, 0}};
        signal = &RoutePlanner::stopsChanged;
    }

    bool observed = false;
    connect(planner, signal, this, [&] {
        observed = true;
        if (destroy)
            owner.reset();
        else
            planner->beginTo({4, 3}, {});
    }, Qt::SingleShotConnection);
    planner->reverse();
    QVERIFY(observed);
    if (destroy) {
        QVERIFY(!owner);
        return;
    }
    QCOMPARE(planner->state(), RoutePlanner::PickStart);
    QCOMPARE(planner->nextTarget(), QGeoCoordinate(3, 4));
    QVERIFY(!planner->followingTrack());
    QVERIFY(!planner->m_calculationLifecycle.scheduler.m_busy);
}

namespace {
struct ReversalTrack
{
    using Document = OsmAnd::GpxDocument;
    const QPointF a{0, 0}, b{0.01, 0}, c{0.02, 0}, d{0.03, 0};
    static std::shared_ptr<Document::WptPt> makePoint(const QPointF &point)
    {
        auto entry = std::make_shared<Document::WptPt>();
        entry->position = {point.y(), point.x()};
        return entry;
    }
    std::shared_ptr<Document> document = std::make_shared<Document>();
    std::shared_ptr<Document::Track> track = std::make_shared<Document::Track>();
    std::shared_ptr<Document::TrkSegment> first = std::make_shared<Document::TrkSegment>();
    std::shared_ptr<Document::TrkSegment> second = std::make_shared<Document::TrkSegment>();

    ReversalTrack()
    {
        first->points = {makePoint(a), makePoint(b)};
        second->points = {makePoint(c), makePoint(d)};
        track->segments = {first, second};
        document->tracks.append(track);
    }

    void addRoute()
    {
        auto rte = std::make_shared<Document::Route>();
        rte->points = {makePoint(a), makePoint(d)};
        document->routes.append(rte);
    }
};
}

void MapViewTest::reversesOrdinaryTrackDestinationVariants()
{
    using Document = OsmAnd::GpxDocument;
    ReversalTrack fixture;
    const auto &[a, b, c, d, document, track, first, second] = fixture;
    auto run = [&](RouteProvider::TrackSelection selection, QPointF end, bool destination,
                   QPointF expected, QList<QPointF> stops = {}) {
        RoutePlanner planner;
        planner.setProfile(RouteProvider::aircraftProfile);
        planner.trackFollowingState().setSelection(selection);
        planner.trackFollowingState().approachState().replaceStart(QGeoPositionInfo(QGeoCoordinate(1, 1), QDateTime::currentDateTimeUtc()));
        const auto start = planner.trackFollowingState().approachState().start();
        planner.m_planning.targets.m_destinationSet = destination;
        planner.m_planning.targets.m_end = end;
        planner.m_planning.targets.m_stops = stops;
        planner.m_state = RoutePlanner::Ready;
        planner.reverse();
        QCOMPARE(planner.m_planning.targets.m_end, expected);
        QCOMPARE(planner.m_planning.targets.m_destinationSet, destination);
        QCOMPARE(planner.trackFollowingState().approachState().start(), start);
        QCOMPARE(planner.m_planning.targets.m_stops, stops);
        QTRY_VERIFY(!planner.m_calculationLifecycle.scheduler.m_busy);
    };
    run({document}, d, true, a, {b, c}); // whole track; explicit intermediates
    run({document, 1}, d, true, c);       // selected non-empty segment
    run({document, -1, -1, true}, a, true, d); // reverse back
    run({document}, d, false, d);         // default route destination remains implicit
    track->segments.prepend(std::make_shared<Document::TrkSegment>());
    run({document, 1}, b, true, b);       // Android and osmlin indexes disagree
    track->segments.removeFirst();
    fixture.addRoute();
    run({document, -1, 0}, d, true, d);  // route point preparation excluded
    second->routeSegments.append(std::make_shared<Document::RouteSegment>());
    second->routeTypes.append(std::make_shared<Document::RouteType>());
    run({document, 0}, b, true, b);      // attached route anywhere in file
    second->routeSegments.clear();
    second->routeTypes.clear();
    document->creator = QStringLiteral("OsmAndRouterV2");
    run({document}, d, true, d);         // saved-route preparation excluded
    document->creator = QStringLiteral("cloudmade");
    run({document}, d, true, d);         // Android uses waypoint geometry
    document->creator.clear();

    {
        RoutePlanner empty;
        empty.setProfile(RouteProvider::aircraftProfile);
        empty.trackFollowingState().setSelection({std::make_shared<Document>(), 0, 0, false});
        empty.m_planning.targets.m_destinationSet = true;
        empty.m_planning.targets.m_end = b;
        empty.m_state = RoutePlanner::Ready;
        empty.reverse();
        QCOMPARE(empty.m_planning.targets.m_end, b);
        QTRY_COMPARE(empty.state(), RoutePlanner::Failed);
        QVERIFY(!empty.m_result.m_route.error.isEmpty());
        QCOMPARE(empty.m_planning.targets.m_end, b);
        QVERIFY(empty.trackFollowingState().reverse());
        QTRY_VERIFY(!empty.m_calculationLifecycle.scheduler.m_busy);
    }
}

void TrackTargetTest::reversesOrdinaryTrackWithExplicitStart()
{
    ReversalTrack fixture;
    fixture.addRoute();
    RoutePlanner explicitStart;
    explicitStart.setProfile(RouteProvider::aircraftProfile);
    QVERIFY(explicitStart.followTrack({fixture.document}, QGeoPositionInfo(
        QGeoCoordinate(0, 0.001), QDateTime::currentDateTimeUtc())));
    QTRY_COMPARE(explicitStart.state(), RoutePlanner::Ready);
    QTRY_VERIFY(!explicitStart.m_calculationLifecycle.scheduler.busy());
    explicitStart.trackFollowingState().approachState().checkpoint(321);
    QVERIFY(explicitStart.quickActionPoint(QPointF(0.004, 0.004), 0));
    QCOMPARE(explicitStart.trackFollowingState().approachState().start().coordinate(), QGeoCoordinate(0.004, 0.004));
    QCOMPARE(explicitStart.trackFollowingState().approachState().remaining(), 321.0);
    QTRY_COMPARE(explicitStart.state(), RoutePlanner::Ready);
    QTRY_VERIFY(!explicitStart.m_calculationLifecycle.scheduler.busy());
    QVERIFY(explicitStart.quickActionPoint(fixture.d, 1));
    QTRY_COMPARE(explicitStart.state(), RoutePlanner::Ready);
    QTRY_VERIFY(!explicitStart.m_calculationLifecycle.scheduler.busy());
    const auto explicitPosition = explicitStart.trackFollowingState().approachState().start();
    explicitStart.reverse();
    QCOMPARE(explicitStart.m_planning.targets.m_end, fixture.a);
    QCOMPARE(explicitStart.trackFollowingState().approachState().start(), explicitPosition); // outside 10m of old start
    QTRY_VERIFY(!explicitStart.m_calculationLifecycle.scheduler.busy());
}

namespace {
std::shared_ptr<OsmAnd::GpxDocument> splitTrackAt(double longitude)
{
    using Document = OsmAnd::GpxDocument;
    auto split = std::make_shared<Document>();
    auto splitTrack = std::make_shared<Document::Track>();
    for (const QList<QPointF> points : {QList<QPointF>{{0, 0}}, QList<QPointF>{{longitude, 0}, {0.003, 0}}}) {
        auto part = std::make_shared<Document::TrkSegment>();
        for (const auto &point : points) {
            auto entry = std::make_shared<Document::WptPt>();
            entry->position = {point.y(), point.x()};
            part->points.append(entry);
        }
        splitTrack->segments.append(part);
    }
    split->tracks.append(splitTrack);
    return split;
}
}

void MapViewTest::joinsSavedGpxRouteAhead()
{
    using Document = OsmAnd::GpxDocument;
    auto waypointDocument = std::make_shared<Document>();
    auto waypointRoute = std::make_shared<Document::Route>();
    for (const QPointF point : {QPointF(0, 0), QPointF(0.001, 0), QPointF(0.002, 0)}) {
        auto entry = std::make_shared<Document::WptPt>();
        entry->position = {point.y(), point.x()};
        waypointRoute->points.append(entry);
    }
    waypointDocument->routes.append(waypointRoute);
    RouteProvider::TrackSelection waypointSelection{waypointDocument};
    waypointSelection.connectRoutePointsStraight = true;
    const auto straight = RouteProvider::followTrack(waypointSelection, {}, QStringLiteral("car"));
    QVERIFY2(straight.error.isEmpty(), qPrintable(straight.error));
    QCOMPARE(straight.points, (QList<QPointF>{{0, 0}, {0.001, 0}, {0.002, 0}}));
    QVERIFY(straight.stopIndices.isEmpty());
    RouteProgress progress;
    progress.reset(straight);
    const QGeoPositionInfo middleFix({0, 0.001}, QDateTime::currentDateTimeUtc());
    const auto middleProgress = progress.advance(middleFix, straight, 10);
    QCOMPARE(middleProgress.passedStops, 0);
    QVERIFY(!middleProgress.arrived);

    // An initial midpoint join has no prior guidance progress.
    const QPointF midpointStart(0.0011, 0);
    RouteProvider::TrackApproach midpointApproach;
    midpointApproach.position = {{midpointStart.y(), midpointStart.x()}, QDateTime::currentDateTimeUtc()};
    midpointApproach.fromBeginning = false;
    const auto midpointJoin = RouteProvider::followTrack(waypointSelection, {}, QStringLiteral("car"), midpointApproach);
    QVERIFY2(midpointJoin.error.isEmpty(), qPrintable(midpointJoin.error));
    QCOMPARE(midpointJoin.points, (QList<QPointF>{midpointStart, {0.001, 0}, {0.002, 0}}));
    QVERIFY(midpointJoin.stopIndices.isEmpty());
    midpointApproach.fromBeginning = true;
    const auto wholeWaypoints = RouteProvider::followTrack(waypointSelection, {}, QStringLiteral("car"), midpointApproach);
    QVERIFY2(wholeWaypoints.error.isEmpty(), qPrintable(wholeWaypoints.error));
    QCOMPARE(wholeWaypoints.points, (QList<QPointF>{midpointStart, {0, 0}, {0.001, 0}, {0.002, 0}}));
    QVERIFY(wholeWaypoints.stopIndices.isEmpty());

    const QPointF closeStart(0.0001, 0);
    RouteProvider::TrackApproach waypointApproach;
    waypointApproach.fromBeginning = true;
    waypointApproach.position = {{closeStart.y(), closeStart.x()}, QDateTime::currentDateTimeUtc()};
    const auto joinedWaypoints = RouteProvider::followTrack(waypointSelection, {}, QStringLiteral("car"), waypointApproach);
    QCOMPARE(joinedWaypoints.points.constFirst(), closeStart);
    QVERIFY(joinedWaypoints.stopIndices.isEmpty());

    // Recalculation from the beginning keeps all saved route points.
    waypointApproach.position = {{0, 0.0019}, QDateTime::currentDateTimeUtc()};
    waypointApproach.previousDistanceToFinish = 0;
    const auto wholeRecalculated = RouteProvider::followTrack(waypointSelection, {}, QStringLiteral("car"), waypointApproach);
    QVERIFY2(wholeRecalculated.error.isEmpty(), qPrintable(wholeRecalculated.error));
    QVERIFY(wholeRecalculated.points.contains(QPointF(0, 0)));
    waypointApproach.fromBeginning = false;
    const auto remainingWaypoints = RouteProvider::followTrack(waypointSelection, {}, QStringLiteral("car"), waypointApproach);
    QVERIFY2(remainingWaypoints.error.isEmpty(), qPrintable(remainingWaypoints.error));
    QVERIFY(!remainingWaypoints.points.contains(QPointF(0, 0)));
    waypointSelection.reverse = true;
    const auto reverse = RouteProvider::followTrack(waypointSelection, {}, QStringLiteral("car"));
    QCOMPARE(reverse.points, (QList<QPointF>{{0.002, 0}, {0.001, 0}, {0, 0}}));
    waypointSelection.connectRoutePointsStraight = false;
    QVERIFY(!RouteProvider::followTrack(waypointSelection, {}, QStringLiteral("car")).error.isEmpty());

    auto document = std::make_shared<Document>();
    document->creator = QStringLiteral("OsmAndRouterV2");
    auto track = std::make_shared<Document::Track>();
    auto segment = std::make_shared<Document::TrkSegment>();
    const QList<QPointF> path{{0, 0}, {0.003, 0}, {0.004, 0}, {0.004, 0.001},
                              {0.006, 0.001}, {0.009, 0.001}};
    for (const auto &point : path) {
        auto entry = std::make_shared<Document::WptPt>();
        entry->position = {point.y(), point.x()};
        segment->points.append(entry);
    }
    auto saved = std::make_shared<Document::RouteSegment>();
    saved->startTrackPointIndex = QStringLiteral("0");
    saved->length = QString::number(path.size());
    saved->segmentTime = QStringLiteral("120");
    saved->turnType = QStringLiteral("TL");
    saved->names = QStringLiteral("0,1,2,999,broken");
    for (const auto &[tag, value] : QList<QPair<QString, QString>>{
             {QStringLiteral("name"), QStringLiteral("Main Street")},
             {QStringLiteral("ref"), QStringLiteral("A 1")},
             {QStringLiteral("junction:ref"), QStringLiteral("12")}}) {
        auto type = std::make_shared<Document::RouteType>();
        type->tag = tag;
        type->value = value;
        segment->routeTypes.append(type);
    }
    segment->routeSegments.append(saved);
    track->segments.append(segment);
    document->tracks.append(track);
    const auto namedTrack = RouteProvider::followTrack({document}, {}, QStringLiteral("car"));
    QVERIFY2(namedTrack.error.isEmpty(), qPrintable(namedTrack.error));
    QVERIFY(!namedTrack.steps.isEmpty());
    QCOMPARE(namedTrack.steps.first().streetName, QStringLiteral("Main Street"));
    QCOMPARE(namedTrack.steps.first().streetRef, QStringLiteral("A 1"));
    QCOMPARE(namedTrack.steps.first().exitRef, QStringLiteral("12"));
    const QPointF origin(0.003, -0.00025);
    const QGeoPositionInfo fix({origin.y(), origin.x()}, QDateTime::currentDateTimeUtc());
    RouteProvider::TrackSelection selection{document};
    RouteProvider::TrackApproach approach{fix};
    const auto follow = [&] {
        return RouteProvider::followTrack(selection, {}, QStringLiteral("car"), approach);
    };

    auto route = follow();
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
    QVERIFY(!route.warning.isEmpty());
    QCOMPARE(route.points, (QList<QPointF>{origin, path.at(4), path.at(5)}));
    QCOMPARE(route.edgeTimes.size(), route.points.size() - 1);
    QVERIFY(route.duration > 0);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("routing.ini")), QSettings::IniFormat);
    RoutePlanner planner;
    planner.setSettings(settings);
    QVERIFY(planner.trackRouteConnections());
    QVERIFY(planner.followTrack(selection, fix));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QCOMPARE(planner.points(), route.points);
    planner.setTrackRouteConnections(false);
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QVERIFY(planner.routeWarning().isEmpty());
    auto expected = path.sliced(1);
    expected.prepend(origin);
    QCOMPARE(planner.points(), expected);
    RoutePlanner restored;
    restored.setSettings(settings);
    QVERIFY(!restored.trackRouteConnections());
    planner.setTrackRecalculateReverse(false);
    RoutePlanner restoredStrategy;
    restoredStrategy.setSettings(settings);
    QVERIFY(!restoredStrategy.trackRecalculateReverse());

    approach.fromBeginning = true;
    QCOMPARE(follow().points.sliced(1), path);
    approach.routeConnections = false;
    QCOMPARE(follow().points, path);

    approach.fromBeginning = false;
    approach.routeConnections = true;
    approach.position = {{0.001, 0.008}, QDateTime::currentDateTimeUtc()};
    QCOMPARE(follow().points, (QList<QPointF>{{0.008, 0.001}, path.constLast()}));

    approach.position = fix;
    selection.reverse = true;
    selection.recalculateReverseRoute = false;
    QCOMPARE(follow().points, (QList<QPointF>{path.at(1), path.at(0)}));
    selection.reverse = false;
    segment->routeSegments.clear();
    QCOMPARE(follow().points, path.sliced(1));

    const auto split = splitTrackAt(0.002);
    RouteProvider::TrackApproach whole;
    whole.fromBeginning = true;
    const auto withGap = RouteProvider::followTrack({split}, {}, QStringLiteral("car"), whole);
    QCOMPARE(withGap.points, (QList<QPointF>{{0, 0}, {0.002, 0}, {0.003, 0}}));
    QVERIFY(!withGap.warning.isEmpty());
    RouteProvider::Options online;
    online.onlineRouting = true;
    online.onlineUrl = QStringLiteral("http://127.0.0.1:1");
    const auto offlineGap = RouteProvider::followTrack({split}, {}, QStringLiteral("car"), whole, online);
    QCOMPARE(offlineGap.points, withGap.points);
    QVERIFY(!offlineGap.warning.isEmpty());
    whole.routeConnections = false;
    const auto straightGap = RouteProvider::followTrack({split}, {}, QStringLiteral("car"), whole);
    QCOMPARE(straightGap.points, withGap.points);
    QVERIFY(straightGap.warning.isEmpty());
}

void TrackTargetTest::savedRouteGapThreshold_data()
{
    QTest::addColumn<double>("longitude");
    QTest::addColumn<bool>("aboveThreshold");
    // Both Qt's spherical distance and Android's WGS84 distance place these
    // gaps on opposite sides of the 60 m intermediate connector threshold.
    QTest::newRow("below-60m") << 0.00052 << false;
    QTest::newRow("above-60m") << 0.00056 << true;
}

void TrackTargetTest::savedRouteGapThreshold()
{
    QFETCH(double, longitude);
    QFETCH(bool, aboveThreshold);
    RouteProvider::TrackApproach whole;
    whole.fromBeginning = true;
    const double distance = QGeoCoordinate(0, 0).distanceTo(QGeoCoordinate(0, longitude));
    if (aboveThreshold)
        QVERIFY(distance > 60 && distance < 65);
    else
        QVERIFY(distance > 55 && distance < 60);
    const auto boundaryDocument = splitTrackAt(longitude);
    const QList<QPointF> expected{{0, 0}, {longitude, 0}, {0.003, 0}};
    for (const bool connections : {true, false}) {
        whole.routeConnections = connections;
        // With no offline maps, a connector attempt fails and reports a
        // warning while keeping the original track as a straight fallback.
        const auto boundary = RouteProvider::followTrack({boundaryDocument}, {}, QStringLiteral("car"), whole);
        QVERIFY2(boundary.error.isEmpty(), qPrintable(boundary.error));
        QCOMPARE(boundary.points, expected);
        QCOMPARE(!boundary.warning.isEmpty(), connections && aboveThreshold);
    }
}

void MapViewTest::announcesConsecutiveTrackTurns_data()
{
    QTest::addColumn<double>("secondLatitude");
    QTest::addColumn<bool>("combined");
    QTest::newRow("close turns") << 0.0007 << true;
    QTest::newRow("separate turns") << 0.003 << false;
}

void MapViewTest::announcesConsecutiveTrackTurns()
{
    QFETCH(double, secondLatitude);
    QFETCH(bool, combined);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("two-turns.gpx"));
    const auto gpx = QStringLiteral(R"(<gpx version="1.1" xmlns="http://www.topografix.com/GPX/1/1">
        <trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.004"/>
        <trkpt lat="%1" lon="0.004"/><trkpt lat="%1" lon="0.008"/></trkseg></trk></gpx>)")
                         .arg(secondLatitude).toUtf8();
    QVERIFY(MapDownloadFixtures::writeFile(source, gpx));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));

    RoutePlanner planner;
    QVERIFY(planner.followTrack(&tracks, 0, -1, -1, {}));
    QTRY_COMPARE(planner.state(), RoutePlanner::Ready);
    QSignalSpy speech(&planner, &RoutePlanner::speak);
    const auto position = [&](double longitude, int time) {
        QGeoPositionInfo fix({0, longitude}, QDateTime::fromSecsSinceEpoch(time, QTimeZone::UTC));
        fix.setAttribute(QGeoPositionInfo::GroundSpeed, 12.5);
        fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 10);
        fix.setAttribute(QGeoPositionInfo::Direction, 90);
        planner.updatePosition(fix);
    };

    planner.startGuidance();
    QCOMPARE(speech.count(), 1);
    QVERIFY(speech.takeFirst().first().toString().startsWith(QStringLiteral("Route calculated.")));
    position(0.002, 1); // Approach, about 222 m before the first turn.
    QCOMPARE(speech.count(), 1);
    const auto approach = speech.takeFirst().first().toString();
    QVERIFY2(approach.contains(QStringLiteral("Turn left")), qPrintable(approach));
    QCOMPARE(approach.contains(QStringLiteral("Then bear right")), combined);
    position(0.0035, 2); // Turn now, about 56 m before the first turn.
    QCOMPARE(speech.count(), 1);
    const auto now = speech.takeFirst().first().toString();
    QVERIFY2(now.startsWith(QStringLiteral("Turn left")), qPrintable(now));
    QCOMPARE(now.contains(QStringLiteral("Then in ")), combined);
    QCOMPARE(now.contains(QStringLiteral("Turn right")), combined);
    position(0.0036, 3);
    QVERIFY(speech.isEmpty());
}
