#include "MapViewTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "map/MapView.h"
#include "location/MapLocation.h"
#include "settings/ApplicationProfiles.h"
#include "places/MapMarkers.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "tracks/recording/TrackRecorder.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QAccessible>
#include <QFile>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

namespace {
template<typename Run>
void checkVisibilityRollback(QQuickWindow *window, const QTemporaryDir &directory,
                             Tracks &tracks, MapLocation &location, TrackRecorder &recorder,
                             const Run &run)
{
    QSettings blocked(directory.path(), QSettings::IniFormat);
    TrackRecorder refusingRecorder(tracks, location, directory.filePath("refusing.sqlite"), &blocked);
    QVERIFY(refusingRecorder.shown());
    const auto previousShown = tracks.shownFiles();
    QVERIFY(tracks.setShownFiles({"a.gpx", "b.gpx"}));
    {
        struct RecorderPropertyGuard
        {
            QObject *window;
            TrackRecorder *original;
            ~RecorderPropertyGuard()
            {
                if (original)
                    window->setProperty("recorder", QVariant::fromValue(original));
            }
            bool restore()
            {
                const bool restored = window->setProperty("recorder", QVariant::fromValue(original));
                if (restored)
                    original = nullptr;
                return restored;
            }
        };
        QStringList visibilityTransitions;
        QObject visibilityObserver;
        QObject::connect(&tracks, &Tracks::visibilityChanged, &visibilityObserver, [&] {
            visibilityTransitions.append(tracks.shownFiles().join(','));
        });
        const auto recorderProperty = window->metaObject()->indexOfProperty("recorder");
        QVERIFY(recorderProperty >= 0);
        QVERIFY(window->metaObject()->property(recorderProperty).isWritable());
        QCOMPARE(window->property("recorder").value<TrackRecorder *>(), &recorder);
        RecorderPropertyGuard recorderGuard{window, &recorder};
        QVERIFY(window->setProperty("recorder", QVariant::fromValue(&refusingRecorder)));
        const bool mixedToggleRan = run("tracks.showhide", QStringLiteral("Hide selected tracks"));
        QVERIFY(recorderGuard.restore());
        QObject::disconnect(&tracks, nullptr, &visibilityObserver, nullptr);
        QVERIFY(mixedToggleRan);
        QVERIFY(!refusingRecorder.error().isEmpty());
        QVERIFY(refusingRecorder.shown());
        QCOMPARE(visibilityTransitions, (QStringList{"b.gpx", "a.gpx,b.gpx"}));
        QCOMPARE(tracks.shownFiles(), (QStringList{"a.gpx", "b.gpx"}));
    }
    QVERIFY(tracks.setShownFiles(previousShown));
    QCOMPARE(tracks.shownFiles(), (QStringList{"a.gpx", "b.gpx", "c.gpx"}));
}

void checkSavedWaypoint(const QTemporaryDir &directory, Tracks &tracks, ApplicationProfiles &profiles)
{
    QFile updated(directory.filePath("a.gpx"));
    QVERIFY(updated.open(QIODevice::ReadOnly));
    const auto contents = updated.readAll();
    QVERIFY(contents.contains("Spring"));
    QVERIFY(contents.contains("Forest road"));
    QVERIFY(contents.contains("Water"));
    QVERIFY(contents.contains("Safe"));
    const auto savedPoints = tracks.overview(tracks.rowForFile("a.gpx")).value("waypoints").toList();
    QCOMPARE(savedPoints.size(), 1);
    const auto savedPoint = savedPoints.first().toMap();
    QCOMPARE(savedPoint.value("address").toString(), QStringLiteral("Forest road"));
    QVERIFY(!tracks.addWaypoint("a.gpx", QPointF(24, 56), "Invalid", {}, {},
                                {{"color", "invalid-color"}}));
    QCOMPARE(tracks.overview(tracks.rowForFile("a.gpx")).value("waypoints").toList().size(), 1);
    QVERIFY(!tracks.addWaypoint("missing.gpx", QPointF(24, 56), "Missing", {}, {}));
    QVERIFY(!tracks.setShownFiles({"missing.gpx"}));
    QVERIFY(tracks.updateWaypoint("a.gpx", savedPoint, "Spring renamed", "Water", "Safe",
                                  {{"color", "#ff0000"}, {"icon", "special_star"}, {"background", "circle"}}));
    const auto updatedPoint = tracks.overview(tracks.rowForFile("a.gpx")).value("waypoints").toList().first().toMap();
    QCOMPARE(updatedPoint.value("address").toString(), QStringLiteral("Forest road"));
    QVERIFY(tracks.updateWaypointGroup("a.gpx", "Water", {{"category", "Springs"}}));
    QCOMPARE(tracks.overview(tracks.rowForFile("a.gpx")).value("waypoints").toList().first().toMap()
                 .value("address").toString(), QStringLiteral("Forest road"));
    QCOMPARE(tracks.renameTrack(tracks.rowForFile("a.gpx"), "moved"), QStringLiteral("moved"));
    QCOMPARE(profiles.savedQuickActionOptions("gpx.add").value("track").toString(), QStringLiteral("moved.gpx"));
    QVERIFY(profiles.mapQuickActionChoices("tracks.showhide").contains("moved.gpx"));
}
}

void MapViewTest::addsFirstQuickActionWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("profiles.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setQuickActionsEnabled(true);
    QVERIFY(profiles.quickActions().isEmpty());
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{"width", 390}, {"height", 720},
                                           {"startupMaps", QVariantList{testMap()}},
                                           {"profiles", QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_VERIFY(map->mapAvailable());
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *button = item("quickActionsButton");
    QTRY_VERIFY(button && button->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, button));
    auto *menu = item("quickActionsMenu");
    QTRY_VERIFY(menu && menu->property("opened").toBool());
    auto *add = item("quickActionAddFirst");
    QTRY_VERIFY(add && add->isVisible() && add->height() > 0);
    QVERIFY(CheckedTouch::tapControl(window, touch, add));
    QTRY_VERIFY(!menu->property("opened").toBool());
    QTRY_VERIFY(item("quickActionsPage"));
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    auto *choice = item("quickActionAdd-orientation");
    QTRY_VERIFY(choice && choice->isVisible());
    auto *scroll = item("quickActionsPage")->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll);
    QTRY_VERIFY(scroll->property("contentY").toReal() > 0);
    QTRY_VERIFY(scroll->mapRectToScene(scroll->boundingRect()).contains(sceneCenter(choice)));
    QVERIFY(CheckedTouch::tapControl(window, touch, choice));
    QTRY_VERIFY(profiles.quickActions().contains("orientation"));
    ApplicationProfiles reloaded(settings);
    QVERIFY(reloaded.quickActions().contains("orientation"));
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers && QMetaObject::invokeMethod(layers, "clear"));
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    QVERIFY(CheckedTouch::tapControl(window, touch, button));
    QTRY_VERIFY(menu->property("opened").toBool());
    QTRY_VERIFY(item("quickActionRun-orientation") && item("quickActionRun-orientation")->isVisible());
    QVERIFY(!add->isVisible());
}

void MapViewTest::overlayQuickActionsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = "<gpx version=\"1.1\"><trk><trkseg>"
        "<trkpt lat=\"56\" lon=\"24\"/><trkpt lat=\"56\" lon=\"24.1\"/>"
        "</trkseg></trk></gpx>";
    for (const auto &name : {"a.gpx", "b.gpx", "c.gpx"})
        QVERIFY(MapDownloadFixtures::writeFile(directory.filePath(name), gpx));
    QSettings settings(directory.filePath("profiles.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setQuickActionsEnabled(true);
    QVERIFY(profiles.addQuickAction("favorites.showhide"));
    QVERIFY(profiles.addQuickAction("gpx.showhide"));
    QVERIFY(profiles.addQuickAction("tracks.showhide"));
    profiles.setMapQuickActionChoices("tracks.showhide", {"a.gpx", "c.gpx", "missing.gpx"});
    QVERIFY(profiles.addQuickAction("nav.voice"));
    QVERIFY(profiles.addQuickAction("add.marker"));
    QVERIFY(profiles.addQuickAction("gpx.add"));
    QVERIFY(profiles.addQuickAction("add.favorite"));
    Tracks tracks(directory.path());
    MapLocation location(new TestPositionSource);
    TrackRecorder recorder(tracks, location, directory.filePath("recording.sqlite"), &settings);
    MapMarkers markers(directory.filePath("markers.json"));
    Favorites favorites(directory.filePath("favorites.gpx"));
    connect(&tracks, &Tracks::tracksRelocated, &profiles, &ApplicationProfiles::relocateQuickActionTracks);
    QVERIFY(tracks.setShownFiles({"a.gpx", "b.gpx"}));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{"width", 390}, {"height", 720},
                                           {"startupMaps", QVariantList{testMap()}},
                                           {"profiles", QVariant::fromValue(&profiles)},
                                           {"tracks", QVariant::fromValue(&tracks)},
                                           {"recorder", QVariant::fromValue(&recorder)},
                                           {"favorites", QVariant::fromValue(&favorites)},
                                           {"markers", QVariant::fromValue(&markers)}});
    QVERIFY(window);
    window->showFullScreen();
    QTRY_COMPARE(window->visibility(), QWindow::FullScreen);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_VERIFY(map->mapAvailable());
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    auto *touch = QTest::createTouchDevice();
    auto *menu = window->findChild<QObject *>("quickActionsMenu");
    QVERIFY(menu);
    auto *profilesAction = window->findChild<QObject *>("profilesAction");
    QVERIFY(profilesAction && QMetaObject::invokeMethod(profilesAction, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), "profilesPage"));
    QVERIFY(QMetaObject::invokeMethod(sceneItem(window->contentItem(), "profilesPage"),
                                      "configureQuickActionsRequested"));
    QTRY_VERIFY(sceneItem(window->contentItem(), "quickActionTracksAsk"));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    auto *askSetting = sceneItem(window->contentItem(), "quickActionTracksAsk");
    revealControl(askSetting);
    saveScreenshot(window, QStringLiteral("phone-quick-settings-before-touch.png"));
    const auto askPoint = sceneCenter(askSetting);
    QTest::touchEvent(window, touch).press(0, askPoint, window);
    QTest::touchEvent(window, touch).release(0, askPoint, window);
    QTRY_VERIFY(profiles.savedQuickActionOptions("tracks.showhide").value("ask").toBool());
    saveScreenshot(window, QStringLiteral("phone-quick-settings-before-second-touch.png"));
    QTest::touchEvent(window, touch).press(0, askPoint, window);
    QTest::touchEvent(window, touch).release(0, askPoint, window);
    QTRY_VERIFY(!profiles.savedQuickActionOptions("tracks.showhide").value("ask").toBool());
    const auto toggleTrack = [&](const QString &name, const QStringList &expected) {
        auto *choice = sceneItem(window->contentItem(), "quickActionTrack-" + name);
        QVERIFY(choice && choice->isVisible() && choice->isEnabled());
        revealControl(choice);
        QSignalSpy clicked(choice, SIGNAL(clicked()));
        QVERIFY(clicked.isValid());
        QVERIFY(CheckedTouch::tapControl(window, touch, choice));
        QCOMPARE(clicked.count(), 1);
        QCOMPARE(profiles.mapQuickActionChoices("tracks.showhide"), expected);
    };
    const QStringList original{"a.gpx", "c.gpx", "missing.gpx"};
    QCOMPARE(profiles.mapQuickActionChoices("tracks.showhide"), original);
    toggleTrack("b.gpx", original + QStringList{"b.gpx"});
    if (QTest::currentTestFailed())
        return;
    toggleTrack("currentRecording", original + QStringList{"b.gpx", "@current-recording"});
    if (QTest::currentTestFailed())
        return;
    toggleTrack("b.gpx", original + QStringList{"@current-recording"});
    if (QTest::currentTestFailed())
        return;
    toggleTrack("currentRecording", original);
    if (QTest::currentTestFailed())
        return;
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers && QMetaObject::invokeMethod(layers, "clear"));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    int touchCapture = 0;
    const auto tap = [touch, &touchCapture](QQuickItem *target) {
        if (!target || !target->isVisible() || !target->window())
            return false;
        auto *window = target->window();
        QPointer<QQuickItem> guardedTarget(target);
        saveScreenshot(window, QStringLiteral("phone-quick-before-touch-%1.png").arg(++touchCapture, 2, 10, QLatin1Char('0')));
        return guardedTarget && guardedTarget->window() == window
            && CheckedTouch::tapControl(window, touch, guardedTarget);
    };
    const auto actionText = [menu](const QString &id) {
        auto *content = menu->property("contentItem").value<QQuickItem *>();
        auto *action = content ? sceneItem(content, "quickActionRun-" + id) : nullptr;
        return action && action->isVisible() ? action->property("text").toString() : QString();
    };
    const auto runAction = [&](const QString &id, const QString &expectedLabel) {
        QTRY_VERIFY(!menu->property("opened").toBool());
        QVERIFY(tap(sceneItem(window->contentItem(), "quickActionsButton")));
        QTRY_VERIFY(menu->property("opened").toBool());
        auto *content = menu->property("contentItem").value<QQuickItem *>();
        QTRY_VERIFY(sceneItem(content, "quickActionRun-" + id)
                    && sceneItem(content, "quickActionRun-" + id)->isVisible());
        if (!expectedLabel.isEmpty()) {
            QTRY_COMPARE(actionText(id), expectedLabel);
            auto *action = sceneItem(content, "quickActionRun-" + id);
            QVERIFY(action);
            QCOMPARE(action->property("modelData").toMap().value("name").toString(), QString());
        }
        QVERIFY(tap(sceneItem(content, "quickActionRun-" + id)));
    };
    const auto run = [&](const QString &id, const QString &expectedLabel = QString()) {
        runAction(id, expectedLabel);
        return !QTest::currentTestFailed();
    };
    QVERIFY(run("favorites.showhide"));
    QTRY_VERIFY(!profiles.showFavorites());
    QTRY_VERIFY(!map->showFavorites());
    ApplicationProfiles reloaded(settings);
    QVERIFY(!reloaded.showFavorites());
    QVERIFY(reloaded.quickActions().contains("favorites.showhide"));
    QVERIFY(reloaded.quickActions().contains("gpx.showhide"));
    reloaded.setActive("bicycle");
    QVERIFY(reloaded.showFavorites());
    QVERIFY(tap(sceneItem(window->contentItem(), "quickActionsButton")));
    QTRY_VERIFY(menu->property("opened").toBool());
    auto *content = menu->property("contentItem").value<QQuickItem *>();
    QTRY_VERIFY(sceneItem(content, "quickActionRun-tracks.showhide"));
    QTRY_COMPARE(actionText("tracks.showhide"), QStringLiteral("Show selected tracks"));
    profiles.setMapQuickActionChoices("tracks.showhide", {"b.gpx"});
    QTRY_COMPARE(actionText("tracks.showhide"), QStringLiteral("Hide selected tracks"));
    profiles.setMapQuickActionChoices("tracks.showhide", {"a.gpx", "c.gpx", "missing.gpx"});
    QTRY_COMPARE(actionText("tracks.showhide"), QStringLiteral("Show selected tracks"));
    auto *menuItem = qobject_cast<QQuickItem *>(menu);
    auto *activeFocusItem = window->activeFocusItem();
    QVERIFY(menuItem && menuItem->isVisible());
    QVERIFY(activeFocusItem
            && (activeFocusItem == menuItem || menuItem->isAncestorOf(activeFocusItem)));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menu->property("opened").toBool());
    QVERIFY(run("tracks.showhide", QStringLiteral("Show selected tracks")));
    QTRY_COMPARE(tracks.shownFiles(), (QStringList{"a.gpx", "b.gpx", "c.gpx"}));
    QVERIFY(run("tracks.showhide", QStringLiteral("Hide selected tracks")));
    QTRY_COMPARE(tracks.shownFiles(), (QStringList{"b.gpx"}));
    QVERIFY(run("tracks.showhide", QStringLiteral("Show selected tracks")));
    QTRY_COMPARE(tracks.shownFiles(), (QStringList{"a.gpx", "b.gpx", "c.gpx"}));
    profiles.setSavedQuickActionOptions("tracks.showhide", {{"ask", true}});
    QVERIFY(run("tracks.showhide", QStringLiteral("Select tracks on map")));
    auto *visibility = window->findChild<QObject *>("quickTrackVisibilityDialog");
    QTRY_VERIFY(visibility && visibility->property("opened").toBool());
    auto *cancelVisibility = sceneItem(window->contentItem(), "cancelTrackVisibility");
    QTRY_VERIFY(cancelVisibility && cancelVisibility->isVisible());
    QVERIFY(tap(cancelVisibility));
    QTRY_VERIFY(!visibility->property("opened").toBool());
    QCOMPARE(tracks.shownFiles(), (QStringList{"a.gpx", "b.gpx", "c.gpx"}));
    QVERIFY(run("tracks.showhide"));
    QTRY_VERIFY(visibility->property("opened").toBool());
    auto *recordingVisibility = sceneItem(window->contentItem(), "stageCurrentRecordingVisibility");
    QTRY_VERIFY(recordingVisibility && recordingVisibility->isVisible());
    auto *accessibleRecording = QAccessible::queryAccessibleInterface(recordingVisibility);
    QVERIFY(accessibleRecording);
    QCOMPARE(accessibleRecording->role(), QAccessible::CheckBox);
    QCOMPARE(accessibleRecording->text(QAccessible::Name), QStringLiteral("Show current track recording on map"));
    QVERIFY(accessibleRecording->state().checked);
    QVERIFY(tap(recordingVisibility));
    QTRY_VERIFY(!accessibleRecording->state().checked);
    auto *applyVisibility = sceneItem(window->contentItem(), "applyTrackVisibility");
    QTRY_VERIFY(applyVisibility && applyVisibility->isEnabled());
    QVERIFY(tap(applyVisibility));
    QTRY_VERIFY(!visibility->property("opened").toBool());
    QVERIFY(!recorder.shown());
    recorder.setShown(true);
    profiles.setSavedQuickActionOptions("tracks.showhide", {{"ask", false}});
    profiles.setMapQuickActionChoices("tracks.showhide", {"@current-recording"});
    QVERIFY(run("tracks.showhide", QStringLiteral("Hide selected tracks")));
    QTRY_VERIFY(!recorder.shown());
    QVERIFY(run("tracks.showhide", QStringLiteral("Show selected tracks")));
    QTRY_VERIFY(recorder.shown());
    profiles.setMapQuickActionChoices("tracks.showhide", {"a.gpx", "@current-recording"});
    checkVisibilityRollback(window, directory, tracks, location, recorder, run);
    if (QTest::currentTestFailed())
        return;
    profiles.setMapQuickActionChoices("tracks.showhide", {"a.gpx", "c.gpx", "missing.gpx"});
    QVERIFY(run("gpx.showhide"));
    QTRY_VERIFY(tracks.shownFiles().isEmpty());
    Tracks reopened(directory.path());
    QVERIFY(reopened.shownFiles().isEmpty());
    QVERIFY(QFile::remove(directory.filePath("b.gpx")));
    QVERIFY(reopened.toggleAllShown());
    QCOMPARE(reopened.shownFiles(), (QStringList{"a.gpx", "c.gpx"}));
    Tracks restored(directory.path());
    QCOMPARE(restored.shownFiles(), (QStringList{"a.gpx", "c.gpx"}));
    QVERIFY(restored.toggleAllShown());
    const int row = restored.rowForFile("a.gpx");
    QVERIFY(row >= 0);
    QCOMPARE(restored.renameTrack(row, "renamed"), QStringLiteral("renamed"));
    QVERIFY(restored.toggleAllShown());
    QCOMPARE(restored.shownFiles(), (QStringList{"renamed.gpx", "c.gpx"}));
    QCOMPARE(restored.renameTrack(restored.rowForFile("renamed.gpx"), "a"), QStringLiteral("a"));
    QVERIFY(run("favorites.showhide"));
    QTRY_VERIFY(profiles.showFavorites());
    const bool muted = map->routePlanner()->voiceMuted();
    QVERIFY(run("nav.voice"));
    QTRY_COMPARE(map->routePlanner()->voiceMuted(), !muted);
    QVERIFY(run("nav.voice"));
    QTRY_COMPARE(map->routePlanner()->voiceMuted(), muted);
    QVERIFY(profiles.removeQuickAction("favorites.showhide"));
    QVERIFY(profiles.removeQuickAction("gpx.showhide"));
    QVERIFY(profiles.removeQuickAction("tracks.showhide"));
    QVERIFY(profiles.removeQuickAction("nav.voice"));
    QVERIFY(run("add.marker"));
    auto *cancel = sceneItem(window->contentItem(), "navigationPointCancel");
    QTRY_VERIFY(cancel && cancel->isVisible());
    QVERIFY(tap(cancel));
    QCOMPARE(markers.rowCount(), 0);
    QVERIFY(run("add.marker"));
    auto *confirm = sceneItem(window->contentItem(), "navigationPointConfirm");
    QTRY_VERIFY(confirm && confirm->isVisible());
    QVERIFY(tap(confirm));
    QTRY_COMPARE(markers.rowCount(), 1);
    MapMarkers reopenedMarkers(directory.filePath("markers.json"));
    QCOMPARE(reopenedMarkers.rowCount(), 1);
    profiles.setSavedQuickActionOptions("add.marker", {{"manual", false}});
    QVERIFY(run("add.marker"));
    QTRY_COMPARE(markers.rowCount(), 2);
    QVERIFY(!confirm->isVisible());
    QVERIFY(run("gpx.add"));
    QTRY_VERIFY(cancel && cancel->isVisible());
    QVERIFY(tap(cancel));
    auto *waypoint = window->findChild<QObject *>("trackWaypointDialog");
    QVERIFY(waypoint);
    QVERIFY(!waypoint->property("opened").toBool());
    QVERIFY(run("gpx.add"));
    QTRY_VERIFY(confirm && confirm->isVisible());
    QVERIFY(tap(confirm));
    QTRY_VERIFY(waypoint->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-quick-waypoint.png"));
    QMetaObject::invokeMethod(waypoint, "close");
    profiles.setSavedQuickActionOptions("add.favorite", {{"name", "Camp"}, {"category", "Trips"}, {"dialog", false}});
    QVERIFY(run("add.favorite"));
    QTRY_VERIFY(confirm && confirm->isVisible());
    QVERIFY(tap(confirm));
    QTRY_COMPARE(favorites.rowCount(), 1);
    Favorites reopenedFavorites(directory.filePath("favorites.gpx"));
    QCOMPARE(reopenedFavorites.rowCount(), 1);
    profiles.setSavedQuickActionOptions("add.favorite", {{"dialog", false}, {"manual", false}});
    QVERIFY(run("add.favorite"));
    auto *addressDialog = window->findChild<QObject *>("quickAddressDialog");
    auto *favoriteDialog = window->findChild<QObject *>("addFavoriteDialog");
    QTRY_VERIFY((addressDialog && addressDialog->property("opened").toBool())
                || (favoriteDialog && favoriteDialog->property("opened").toBool())
                || favorites.rowCount() == 2);
    QTRY_VERIFY(!addressDialog->property("opened").toBool());
    if (favoriteDialog->property("opened").toBool())
        QVERIFY(QMetaObject::invokeMethod(favoriteDialog, "close"));
    else
        QCOMPARE(favorites.rowCount(), 2);
    recorder.start();
    profiles.setSavedQuickActionOptions("gpx.add", {{"track", "@current-recording"},
        {"predefined", true}, {"name", "Recording waypoint"}, {"address", "Trail"}});
    QVERIFY(run("gpx.add"));
    QTRY_VERIFY(confirm && confirm->isVisible());
    QVERIFY(tap(confirm));
    QTRY_COMPARE(recorder.waypoints().size(), 1);
    QCOMPARE(recorder.waypoints().first().toMap().value("address").toString(), QStringLiteral("Trail"));
    profiles.setSavedQuickActionOptions("gpx.add", {{"track", "a.gpx"}, {"predefined", true},
        {"name", "Spring"}, {"category", "Water"}, {"description", "Safe"},
        {"address", "Forest road"}, {"color", "#ff0000"}, {"icon", "special_star"}, {"background", "circle"}});
    QVERIFY(run("gpx.add"));
    QTRY_VERIFY(confirm && confirm->isVisible());
    QVERIFY(tap(confirm));
    checkSavedWaypoint(directory, tracks, profiles);
}
