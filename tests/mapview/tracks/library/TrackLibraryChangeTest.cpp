#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>

#include "TrackLibraryChangeTest.h"
#include "fixtures/MapDownloadFixtures.h"
#include "location/MapLocation.h"
#include "map/MapView.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "tracks/Tracks.h"

#include <QDir>
#include <QFile>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>
#include <utility>

using namespace MapViewTestSupport;

static void obstructSelectionFile(const QTemporaryDir &directory)
{
    const auto ini = directory.filePath("selection.ini");
    QVERIFY(!QFile::exists(ini) || QFile::remove(ini));
    QVERIFY(QDir().mkdir(ini));
}

void TrackLibraryChangeTest::checkWalkFit(MapView *map, int before)
{
    int fits = 0;
    for (int i = before; i < map->m_inputs.size(); ++i) {
        if (map->m_inputs.at(i).type == MapView::Input::FitBounds) {
            ++fits;
            QCOMPARE(map->m_inputs.at(i).bounds,
                     QGeoRectangle(QGeoCoordinate(56.927, 24.157), QGeoCoordinate(56.925, 24.162)));
        }
    }
    QCOMPARE(fits, 1);
}

void TrackLibraryChangeTest::showOnMapFitsWhenVisibilitySaveFails()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("walk.gpx"),
        R"(<gpx version="1.1"><trk><trkseg><trkpt lat="56.925" lon="24.157"/><trkpt lat="56.927" lon="24.162"/></trkseg></trk></gpx>)"));
    Tracks tracks(directory.path());
    QVERIFY(tracks.setShown(0, false));
    MapLocation location(new TestPositionSource);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{"width", 390}, {"height", 720},
        {"tracks", QVariant::fromValue(&tracks)}, {"location", QVariant::fromValue(&location)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map && map->location() == &location);
    auto *open = window->findChild<QObject *>("tracksAction");
    QVERIFY(open && QMetaObject::invokeMethod(open, "trigger"));
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), name); };
    QTRY_VERIFY(item("tracksPage") && item("tracksPage")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(QMetaObject::invokeMethod(item("tracksPage"), "trackChosen",
                                      Q_ARG(int, 0), Q_ARG(QString, QStringLiteral("Walk"))));
    QTRY_VERIFY(item("trackOverviewPage") && item("trackOverviewPage")->isVisible());
    QVERIFY(layersReady(window));
    auto *overview = item("trackOverviewPage");
    QSignalSpy warnings(overview, SIGNAL(notificationRequested(QString)));
    QVERIFY(warnings.isValid());
    obstructSelectionFile(directory);
    if (QTest::currentTestFailed())
        return;
    location.beginSimulation();
    QVERIFY(location.following());
    auto *timer = map->findChild<QTimer *>("autoFollowTimer");
    QVERIFY(timer);
    timer->start(60000);
    bool stoppedBeforeError = false;
    QObject context;
    connect(&tracks, &Tracks::errorChanged, &context, [&] {
        if (!tracks.error().isEmpty())
            stoppedBeforeError = !timer->isActive() && location.following();
    });
    const int before = map->m_inputs.size();
    QVERIFY(QMetaObject::invokeMethod(overview, "showOnMap"));
    QVERIFY(stoppedBeforeError);
    QVERIFY(!timer->isActive());
    QVERIFY(!location.following());
    QVERIFY(!tracks.isShown(0));
    QCOMPARE(warnings.size(), 1);
    const auto error = Tracks::tr("Could not save track settings.");
    QCOMPARE(warnings.first().first().toString(), error);
    checkWalkFit(map, before);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(!item("trackOverviewPage") || !item("trackOverviewPage")->isVisible());
    const auto visibleText = [&](const auto &self, QQuickItem *parent) -> bool {
        if (parent->isVisible() && parent->property("text").toString() == error)
            return true;
        for (auto *child : parent->childItems())
            if (self(self, child))
                return true;
        return false;
    };
    QTRY_VERIFY(visibleText(visibleText, window->contentItem()));
}

void TrackLibraryChangeTest::directionsDoesNotFitWhenVisibilitySaveFails()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("walk.gpx"),
        R"(<gpx version="1.1"><trk><trkseg><trkpt lat="56.925" lon="24.157"/><trkpt lat="56.927" lon="24.162"/></trkseg></trk></gpx>)"));
    Tracks tracks(directory.path());
    QVERIFY(tracks.setShown(0, false));
    MapLocation location(new TestPositionSource);
    MapView view;
    view.setTracks(&tracks);
    view.setLocation(&location);
    const auto selection = view.followSavedTrack(0, 0, -1);
    QVERIFY(view.routePlanner()->isCurrentTrackSelection(selection));
    obstructSelectionFile(directory);
    if (QTest::currentTestFailed())
        return;
    location.beginSimulation();
    QVERIFY(location.following());
    const int before = view.m_inputs.size();
    QVERIFY(!view.showTrack(0, selection));
    QCOMPARE(tracks.error(), Tracks::tr("Could not save track settings."));
    QVERIFY(!tracks.isShown(0));
    QVERIFY(location.following());
    QVERIFY(view.routePlanner()->isCurrentTrackSelection(selection));
    for (int i = before; i < view.m_inputs.size(); ++i)
        QVERIFY(view.m_inputs.at(i).type != MapView::Input::FitBounds);
}

void TrackLibraryChangeTest::trackDirections_data()
{
    QTest::addColumn<QString>("action");
    for (const auto *name : {"invalid-segment", "success", "removed", "reveal-failed"})
        QTest::newRow(name) << QString::fromLatin1(name);
}

void TrackLibraryChangeTest::trackDirections()
{
    QFETCH(QString, action);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("walk.gpx"),
        R"(<gpx version="1.1"><trk><trkseg><trkpt lat="56.925" lon="24.157"/><trkpt lat="56.927" lon="24.162"/></trkseg></trk></gpx>)"));
    Tracks tracks(directory.path());
    const auto identity = tracks.entryIdentity(0);
    QVERIFY(!identity.isEmpty());
    QVERIFY(tracks.setShown(0, false));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{"width", 390}, {"height", 720},
        {"tracks", QVariant::fromValue(&tracks)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    auto *open = window->findChild<QObject *>("tracksAction");
    QVERIFY(open && QMetaObject::invokeMethod(open, "trigger"));
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), name); };
    QTRY_VERIFY(item("tracksPage") && item("tracksPage")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(QMetaObject::invokeMethod(item("tracksPage"), "trackChosen", Q_ARG(int, 0), Q_ARG(QString, QStringLiteral("Walk"))));
    QTRY_VERIFY(item("trackOverviewPage") && item("trackOverviewPage")->isVisible());
    QVERIFY(layersReady(window));
    auto *overview = item("trackOverviewPage");
    QSignalSpy warnings(overview, SIGNAL(notificationRequested(QString)));
    QVERIFY(warnings.isValid());
    QVERIFY(!tracks.isShown(0));
    if (action == "invalid-segment") {
        QVERIFY(QMetaObject::invokeMethod(overview, "directionsRequested", Q_ARG(int, 1), Q_ARG(int, -1)));
        QCOMPARE(warnings.size(), 1);
        QCOMPARE(warnings.first().first().toString(), QCoreApplication::translate("Main", "Could not open the GPX track."));
        QVERIFY(!planner->followingTrack());
        QVERIFY(overview->property("visible").toBool());
        QVERIFY(!tracks.isShown(0));
        Tracks reopened(directory.path());
        QCOMPARE(reopened.rowCount(), 1);
        QVERIFY(!reopened.isShown(0));
        QVERIFY(QMetaObject::invokeMethod(overview, "closeRequested"));
        QTRY_VERIFY(item("tracksPage") && item("tracksPage")->isVisible());
        QVERIFY(layersReady(window));
        QVERIFY(!planner->followingTrack());
        QVERIFY(QMetaObject::invokeMethod(item("tracksPage"), "trackChosen",
                                          Q_ARG(int, 0), Q_ARG(QString, QStringLiteral("Walk"))));
        QTRY_VERIFY(item("trackOverviewPage") && item("trackOverviewPage")->isVisible());
        QVERIFY(layersReady(window));
        QVERIFY(QMetaObject::invokeMethod(item("trackOverviewPage"), "directionsRequested",
                                          Q_ARG(int, 0), Q_ARG(int, -1)));
        QVERIFY(planner->followingTrack());
        QVERIFY(tracks.isShown(0));
        QTRY_VERIFY(!item("trackOverviewPage") || !item("trackOverviewPage")->isVisible());
        return;
    }
    if (action == "reveal-failed") {
        obstructSelectionFile(directory);
        if (QTest::currentTestFailed())
            return;
    }
    QObject context;
    bool removed = false;
    connect(planner, &RoutePlanner::trackSelectionChanged, &context, [&] {
        if (action == "removed" && planner->followingTrack() && !removed)
            removed = tracks.removeTrackForIdentity(identity);
    });
    QVERIFY(QMetaObject::invokeMethod(overview, "directionsRequested", Q_ARG(int, 0), Q_ARG(int, -1)));
    QCOMPARE(removed, action == "removed");
    QCOMPARE(tracks.rowCount(), removed ? 0 : 1);
    QTRY_VERIFY(!item("trackOverviewPage") || !item("trackOverviewPage")->isVisible());
    QVERIFY(planner->followingTrack());
    QCOMPARE(warnings.size(), action == "reveal-failed" ? 1 : 0);
    if (action == "reveal-failed") {
        QCOMPARE(warnings.first().first().toString(), Tracks::tr("Could not save track settings."));
        QVERIFY(!tracks.isShown(0));
    } else if (!removed) {
        QVERIFY(tracks.isShown(0));
        Tracks reopened(directory.path());
        QVERIFY(reopened.isShown(0));
    }
}

void TrackLibraryChangeTest::supersededDirections_data()
{
    QTest::addColumn<bool>("replace");
    QTest::addColumn<QString>("boundary");
    QTest::newRow("nested-selection") << true << QString("selection");
    QTest::newRow("nested-clear") << false << QString("selection");
    QTest::newRow("during-visibility") << true << QString("visibility");
    QTest::newRow("during-unlink") << true << QString("unlink");
}

void TrackLibraryChangeTest::supersededDirections()
{
    QFETCH(bool, replace);
    QFETCH(QString, boundary);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("walk.gpx"),
        R"(<gpx version="1.1"><trk><trkseg><trkpt lat="56.925" lon="24.157"/><trkpt lat="56.927" lon="24.162"/></trkseg></trk></gpx>)"));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("ride.gpx"),
        R"(<gpx version="1.1"><trk><trkseg><trkpt lat="51.5" lon="-0.1"/><trkpt lat="51.6" lon="-0.2"/></trkseg></trk></gpx>)"));
    Tracks tracks(directory.path());
    const int first = tracks.rowForFile("walk.gpx");
    const int second = tracks.rowForFile("ride.gpx");
    QVERIFY(first >= 0 && second >= 0 && first != second);
    QVERIFY(tracks.setShownFiles({}));
    const auto identity = tracks.entryIdentity(first);
    QVERIFY(!identity.isEmpty());
    MapLocation location(new TestPositionSource);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{"width", 390}, {"height", 720},
        {"tracks", QVariant::fromValue(&tracks)}, {"location", QVariant::fromValue(&location)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map && map->location() == &location);
    auto *planner = map->routePlanner();
    auto *open = window->findChild<QObject *>("tracksAction");
    QVERIFY(open && QMetaObject::invokeMethod(open, "trigger"));
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), name); };
    QTRY_VERIFY(item("tracksPage") && item("tracksPage")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(QMetaObject::invokeMethod(item("tracksPage"), "trackChosen",
                                      Q_ARG(int, first), Q_ARG(QString, QStringLiteral("Walk"))));
    QTRY_VERIFY(item("trackOverviewPage") && item("trackOverviewPage")->isVisible());
    QVERIFY(layersReady(window));
    QPointer<QQuickItem> page = item("trackOverviewPage");
    QCOMPARE(page->property("entryIdentity").toString(), identity);
    QVERIFY(!tracks.isShown(first) && !tracks.isShown(second));
    location.beginSimulation();
    QVERIFY(location.following());
    QSignalSpy unlinks(&location, &MapLocation::followingChanged);
    QSignalSpy visibility(&tracks, &Tracks::visibilityChanged);
    QSignalSpy warnings(page.data(), SIGNAL(notificationRequested(QString)));
    QVERIFY(unlinks.isValid() && visibility.isValid() && warnings.isValid());
    QObject context;
    bool interrupted = false;
    const auto interrupt = [&] {
        if (interrupted || !planner->followingTrack())
            return;
        interrupted = true;
        QCOMPARE(planner->trackFollowingState().file(), "walk.gpx");
        QCOMPARE(tracks.isShown(first), boundary != "selection");
        QCOMPARE(location.following(), boundary != "unlink");
        if (replace)
            QVERIFY(map->followTrack(second, 0, -1));
        else
            planner->clear();
    };
    if (boundary == "visibility")
        connect(&tracks, &Tracks::visibilityChanged, &context, interrupt);
    else if (boundary == "unlink")
        connect(&location, &MapLocation::followingChanged, &context, interrupt);
    else
        connect(planner, &RoutePlanner::trackSelectionChanged, &context, interrupt);
    const int before = map->m_inputs.size();
    QVERIFY(QMetaObject::invokeMethod(page.data(), "directionsRequested", Q_ARG(int, 0), Q_ARG(int, -1)));
    QVERIFY(interrupted);
    for (int i = before; i < map->m_inputs.size(); ++i)
        QVERIFY(map->m_inputs.at(i).type != MapView::Input::FitBounds);
    QCOMPARE(planner->followingTrack(), replace);
    const auto document = planner->trackSelection().document;
    QCOMPARE(bool(document), replace);
    if (replace) {
        QCOMPARE(planner->trackFollowingState().file(), "ride.gpx");
        QCOMPARE(document->tracks.size(), 1);
        const auto &segments = document->tracks.first()->segments;
        QCOMPARE(segments.size(), 1);
        QCOMPARE(segments.first()->points.size(), 2);
        QCOMPARE(segments.first()->points.first()->position.latitude, 51.5);
    } else {
        QVERIFY(planner->trackFollowingState().file().isEmpty());
    }
    QCOMPARE(tracks.rowForIdentity(identity), first);
    // Earlier publications stand; the old request must not take another step.
    QCOMPARE(visibility.size(), boundary == "selection" ? 0 : 1);
    QCOMPARE(tracks.isShown(first), boundary != "selection");
    QVERIFY(!tracks.isShown(second));
    QCOMPARE(unlinks.size(), boundary == "unlink" ? 1 : 0);
    QCOMPARE(location.following(), boundary != "unlink");
    QVERIFY(layersReady(window));
    QCOMPARE(warnings.size(), 0);
    QVERIFY(page && page->isVisible() && page == item("trackOverviewPage"));
}

void TrackLibraryChangeTest::trackAcceptanceSurvivesSupersession_data()
{
    QTest::addColumn<QString>("boundary");
    for (const auto *name : {"selection", "visibility", "unlink"})
        QTest::newRow(name) << QString::fromLatin1(name);
}

void TrackLibraryChangeTest::trackAcceptanceSurvivesSupersession()
{
    QFETCH(QString, boundary);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("walk.gpx"),
        R"(<gpx version="1.1"><trk><trkseg><trkpt lat="56.925" lon="24.157"/><trkpt lat="56.927" lon="24.162"/></trkseg></trk></gpx>)"));
    Tracks tracks(directory.path());
    QVERIFY(tracks.setShown(0, false));
    MapLocation location(new TestPositionSource);
    MapView view;
    view.setTracks(&tracks);
    view.setLocation(&location);
    location.beginSimulation();
    QVERIFY(location.following());
    auto *planner = view.routePlanner();
    QObject context;
    QString accepted;
    const auto supersede = [&] {
        if (!accepted.isEmpty() || !planner->followingTrack())
            return;
        accepted = QString::number(planner->trackFollowingState().selectionRevision());
        QVERIFY(planner->isCurrentTrackSelection(accepted));
        // Even a new choice of the same GPX must invalidate the old request.
        QVERIFY(view.followTrack(0, 0, -1));
    };
    if (boundary == "selection") {
        connect(planner, &RoutePlanner::trackSelectionChanged, &context, supersede);
        QVERIFY(view.followTrack(0, 0, -1));
    } else {
        const auto token = view.followSavedTrack(0, 0, -1);
        QVERIFY(planner->isCurrentTrackSelection(token));
        if (boundary == "visibility")
            connect(&tracks, &Tracks::visibilityChanged, &context, supersede);
        else
            connect(&location, &MapLocation::followingChanged, &context, supersede);
        QVERIFY(!view.showTrack(0, token));
        QCOMPARE(accepted, token);
    }
    QVERIFY(!accepted.isEmpty());
    QVERIFY(!planner->isCurrentTrackSelection(accepted));
    QVERIFY(planner->followingTrack());
    QCOMPARE(planner->trackFollowingState().file(), "walk.gpx");
    QVERIFY(!view.showTrack(0, accepted));
    QCOMPARE(tracks.isShown(0), boundary != "selection");
    QCOMPARE(location.following(), boundary != "unlink");
    // This view has no window or renderer to consume queued camera inputs.
    const auto queuedFits = [&] {
        int count = 0;
        for (const auto &input : std::as_const(view.m_inputs))
            if (input.type == MapView::Input::FitBounds)
                ++count;
        return count;
    };
    QCOMPARE(queuedFits(), 0);
    const auto current = QString::number(planner->trackFollowingState().selectionRevision());
    QVERIFY(view.showTrack(0, current));
    QCOMPARE(queuedFits(), 1);
    QCOMPARE(view.m_inputs.last().bounds, tracks.bounds(0));
}

void TrackLibraryChangeTest::viewDestroyedDuringTrackReveal()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("walk.gpx"),
        R"(<gpx version="1.1"><trk><trkseg><trkpt lat="56.925" lon="24.157"/><trkpt lat="56.927" lon="24.162"/></trkseg></trk></gpx>)"));
    Tracks tracks(directory.path());
    QVERIFY(tracks.setShown(0, false));
    auto view = std::make_unique<MapView>();
    view->setTracks(&tracks);
    QObject context;
    connect(&tracks, &Tracks::visibilityChanged, &context, [&] { view.reset(); });
    QVERIFY(!view->showTrack(0));
    QVERIFY(!view);
    QVERIFY(tracks.isShown(0));
}

void TrackLibraryChangeTest::directionsFollowsIdentityAfterRowRemoval()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = R"(<gpx version="1.1"><trk><trkseg><trkpt lat="56.925" lon="24.157"/><trkpt lat="56.927" lon="24.162"/></trkseg></trk></gpx>)";
    for (const auto *name : {"a.gpx", "b.gpx", "c.gpx"})
        QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(name), gpx));
    Tracks tracks(directory.path());
    QVERIFY(tracks.setShownFiles({}));
    const int first = tracks.rowForFile("a.gpx");
    const int selected = tracks.rowForFile("b.gpx");
    QVERIFY(first == 0 && selected == 1 && tracks.rowForFile("c.gpx") == 2);
    const auto identity = tracks.entryIdentity(selected);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{"width", 390}, {"height", 720},
                                           {"tracks", QVariant::fromValue(&tracks)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>("tracksAction"), "trigger"));
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), name); };
    QTRY_VERIFY(item("tracksPage") && item("tracksPage")->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(QMetaObject::invokeMethod(item("tracksPage"), "trackChosen",
                                      Q_ARG(int, selected), Q_ARG(QString, QStringLiteral("B"))));
    QTRY_VERIFY(item("trackOverviewPage") && item("trackOverviewPage")->isVisible());
    QVERIFY(layersReady(window));
    QObject context;
    bool removed = false;
    connect(planner, &RoutePlanner::trackSelectionChanged, &context, [&] {
        if (!removed && planner->followingTrack()) {
            removed = true;
            QVERIFY(tracks.removeTrack(first));
        }
    });
    QVERIFY(QMetaObject::invokeMethod(item("trackOverviewPage"), "directionsRequested",
                                      Q_ARG(int, 0), Q_ARG(int, -1)));
    QVERIFY(removed);
    QCOMPARE(tracks.rowForIdentity(identity), 0);
    QCOMPARE(tracks.fileName(0), QStringLiteral("b.gpx"));
    QCOMPARE(tracks.fileName(1), QStringLiteral("c.gpx"));
    QVERIFY(tracks.isShown(0));
    QVERIFY(!tracks.isShown(1));
    QCOMPARE(planner->trackFollowingState().file(), QStringLiteral("b.gpx"));
    QTRY_VERIFY(!item("trackOverviewPage") || !item("trackOverviewPage")->isVisible());
}
