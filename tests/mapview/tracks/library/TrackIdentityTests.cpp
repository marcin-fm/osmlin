#include "mapview/tracks/appearance/OpenTrackAppearance.h"
#include "TrackLibraryChangeTest.h"
#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "tracks/Tracks.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QByteArray>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

using namespace MapViewTestSupport;

static void staleTrackConfirmationDoesNotChangeNextTrack(bool rename, bool removeBeforeOpen = false)
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.001"/></trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("a.gpx"), gpx));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("b.gpx"), gpx));
    Tracks tracks(directory.path());
    QVERIFY(tracks.setBatchAppearance({"b.gpx"}, {{"width", "thin"}}));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::ActiveMaximized);
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    openTrackAppearance(window, touch, QStringLiteral("a.gpx"));
    if (QTest::currentTestFailed())
        return;
    auto *overview = sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage"));
    QVERIFY(overview);
    QCOMPARE(overview->property("entryIdentity").toString(), tracks.entryIdentity(tracks.rowForFile("a.gpx")));
    QTest::keyClick(window, Qt::Key_Escape);
    if (removeBeforeOpen)
        QVERIFY(tracks.removeTrack(tracks.rowForFile("a.gpx")));
    auto *action = window->findChild<QObject *>(rename ? QStringLiteral("renameTrackAction")
                                                       : QStringLiteral("deleteTrackAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    auto *button = sceneItem(window->contentItem(), rename ? QStringLiteral("confirmTrackRename")
                                                           : QStringLiteral("confirmTrackDelete"));
    QTRY_VERIFY(button && button->isVisible());
    auto *dialog = window->findChild<QObject *>(rename ? QStringLiteral("renameTrackDialog")
                                                       : QStringLiteral("deleteTrackDialog"));
    QVERIFY(dialog);
    QCOMPARE(dialog->property("entryIdentity").toString(), overview->property("entryIdentity").toString());
    auto *error = sceneItem(window->contentItem(), rename ? QStringLiteral("renameTrackError")
                                                         : QStringLiteral("deleteTrackError"));
    QVERIFY(error);
    QVERIFY(tracks.error().isEmpty());
    QVERIFY(!error->isVisible());
    if (rename) {
        auto *name = sceneItem(window->contentItem(), QStringLiteral("newTrackName"));
        QVERIFY(name);
        name->setProperty("text", QStringLiteral("changed"));
    }
    if (!removeBeforeOpen) {
        QCOMPARE(tracks.rowForFile("a.gpx"), 0);
        QVERIFY(tracks.removeTrack(0));
    }
    QCOMPARE(tracks.rowForFile("b.gpx"), 0);
    const auto appearance = tracks.appearance(0);
    QFile settings(directory.filePath("selection.ini"));
    QVERIFY(settings.open(QIODevice::ReadOnly));
    const auto settingsBefore = settings.readAll();
    settings.close();
    QFile survivor(directory.filePath("b.gpx"));
    QVERIFY(survivor.open(QIODevice::ReadOnly));
    const auto bytesBefore = survivor.readAll();
    survivor.close();
    QVERIFY(CheckedTouch::tapControl(window, touch, button));
    const auto unavailable = QStringLiteral("The saved GPX track is no longer available.");
    QTRY_VERIFY(error->isVisible());
    QCOMPARE(error->property("text").toString(), unavailable);
    QCOMPARE(tracks.error(), rename ? QString() : unavailable);
    QVERIFY(dialog->property("visible").toBool());
    QCOMPARE(tracks.rowForFile("b.gpx"), 0);
    QCOMPARE(tracks.appearance(0), appearance);
    QVERIFY(settings.open(QIODevice::ReadOnly));
    QCOMPARE(settings.readAll(), settingsBefore);
    settings.close();
    QVERIFY(survivor.open(QIODevice::ReadOnly));
    QCOMPARE(survivor.readAll(), bytesBefore);
    survivor.close();
    QVERIFY(!QFile::exists(directory.filePath("changed.gpx")));
    Tracks reopened(directory.path());
    QCOMPARE(reopened.appearance(reopened.rowForFile("b.gpx")), appearance);
}

void MapViewTest::staleTrackRenameDoesNotChangeNextTrack()
{
    staleTrackConfirmationDoesNotChangeNextTrack(true);
}

void MapViewTest::staleTrackDeleteDoesNotChangeNextTrack()
{
    staleTrackConfirmationDoesNotChangeNextTrack(false);
}

void MapViewTest::staleTrackBeforeDialogDoesNotChangeNextTrack()
{
    staleTrackConfirmationDoesNotChangeNextTrack(true, true);
    if (!QTest::currentTestFailed())
        staleTrackConfirmationDoesNotChangeNextTrack(false, true);
}

void MapViewTest::staleTrackDoesNotDismissPlacePanel()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.001"/></trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("a.gpx"), gpx));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("b.gpx"), gpx));
    Tracks tracks(directory.path());
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::ActiveMaximized);
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    openTrackAppearance(window, touch, QStringLiteral("a.gpx"));
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(window, Qt::Key_Escape);
    auto *overview = sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage"));
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(overview && panel);
    QCOMPARE(overview->property("entryIdentity").toString(), tracks.entryIdentity(tracks.rowForFile("a.gpx")));
    QVERIFY(panel->setProperty("opened", true));
    QVERIFY(tracks.removeTrack(tracks.rowForFile("a.gpx")));
    QVERIFY(QMetaObject::invokeMethod(overview, "showOnMap"));
    QVERIFY(panel->property("opened").toBool());
    QCOMPARE(tracks.rowForFile("b.gpx"), 0);
}

void MapViewTest::trackRemovedDuringPlaceDismissalDoesNotShowNextTrack()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.001"/></trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("a.gpx"), gpx));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("b.gpx"), gpx));
    Tracks tracks(directory.path());
    tracks.setShown(tracks.rowForFile("b.gpx"), false);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::ActiveMaximized);
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    openTrackAppearance(window, touch, QStringLiteral("a.gpx"));
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(window, Qt::Key_Escape);
    auto *overview = sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage"));
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(overview && panel);
    QCOMPARE(overview->property("entryIdentity").toString(), tracks.entryIdentity(tracks.rowForFile("a.gpx")));
    QQmlComponent observer(&engine);
    observer.setData(R"(
        import QtQuick
        QtObject {
            required property var panel
            required property var tracks
            property bool fired: false
            property Connections connection: Connections {
                target: panel
                function onClosed() {
                    fired = true
                    tracks.removeTrack(tracks.rowForFile("a.gpx"))
                }
            }
        }
    )", QUrl());
    QScopedPointer<QObject> connection(observer.createWithInitialProperties({
        {QStringLiteral("panel"), QVariant::fromValue(panel)},
        {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}}));
    QVERIFY2(connection, qPrintable(observer.errorString()));
    QVERIFY(panel->setProperty("opened", true));
    QVERIFY(QMetaObject::invokeMethod(overview, "showOnMap"));
    QVERIFY(connection->property("fired").toBool());
    QCOMPARE(tracks.rowForFile("a.gpx"), -1);
    QCOMPARE(tracks.rowForFile("b.gpx"), 0);
    QVERIFY(!tracks.isShown(0));
    QVERIFY(!panel->property("opened").toBool());
    QVERIFY(sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage")));
}

void MapViewTest::trackOverviewClosedDuringPlaceDismissal()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.001"/></trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("a.gpx"), gpx));
    Tracks tracks(directory.path());
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::ActiveMaximized);
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    openTrackAppearance(window, touch, QStringLiteral("a.gpx"));
    if (QTest::currentTestFailed())
        return;
    QTest::keyClick(window, Qt::Key_Escape);
    auto *overview = sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage"));
    auto *panel = sceneItem(window->contentItem(), QStringLiteral("placePanel"));
    QVERIFY(overview && panel);
    tracks.setShown(tracks.rowForFile("a.gpx"), false);
    QVERIFY(!tracks.isShown(tracks.rowForFile("a.gpx")));
    QQmlComponent observer(&engine);
    observer.setData(R"(
        import QtQuick
        QtObject {
            required property var panel
            required property var overview
            required property var window
            property bool fired: false
            property bool removed: false
            property Connections connection: Connections {
                target: panel
                function onClosed() {
                    fired = true
                    overview.closeRequested()
                    removed = window.pageStack.layers.currentItem !== overview
                }
            }
        }
    )", QUrl());
    QScopedPointer<QObject> connection(observer.createWithInitialProperties({
        {QStringLiteral("panel"), QVariant::fromValue(panel)},
        {QStringLiteral("overview"), QVariant::fromValue(overview)},
        {QStringLiteral("window"), QVariant::fromValue(window)}}));
    QVERIFY2(connection, qPrintable(observer.errorString()));
    QVERIFY(panel->setProperty("opened", true));
    QVERIFY(QMetaObject::invokeMethod(overview, "showOnMap"));
    QVERIFY(connection->property("fired").toBool());
    QVERIFY(connection->property("removed").toBool());
    QVERIFY(!tracks.isShown(tracks.rowForFile("a.gpx")));
}

void TrackLibraryChangeTest::staleTrackAppearanceDoesNotChangeNextTrack()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.001"/></trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("a.gpx"), gpx));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("b.gpx"), gpx));
    Tracks tracks(directory.path());
    QCOMPARE(tracks.rowForFile("a.gpx"), 0);
    QCOMPARE(tracks.rowForFile("b.gpx"), 1);
    QVERIFY(tracks.setBatchAppearance({"a.gpx"}, {{"width", "bold"}, {"showArrows", true}}));
    QVERIFY(tracks.setBatchAppearance({"b.gpx"}, {{"width", "thin"}, {"showArrows", false}}));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 800},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::ActiveMaximized);
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    openTrackAppearance(window, touch, QStringLiteral("a.gpx"));
    if (QTest::currentTestFailed())
        return;
    auto *page = sceneItem(window->contentItem(), QStringLiteral("trackOverviewPage"));
    QVERIFY(page);
    QCOMPARE(page->property("trackRow").toInt(), 0);
    const auto untouchedB = tracks.appearance(1);
    QCOMPARE(tracks.appearance(0).value("showArrows").toBool(), true);
    QVERIFY(tracks.addWaypoint("a.gpx", QPointF(0.0005, 0), "point", {}, {}));
    auto *arrows = sceneItem(window->contentItem(), QStringLiteral("trackShowArrows"));
    QVERIFY(arrows);
    QVERIFY(CheckedTouch::tapControl(window, touch, arrows));
    auto *scroll = sceneItem(window->contentItem(), QStringLiteral("trackAppearanceScroll"));
    QVERIFY(scroll);
    auto *flick = scroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(flick);
    flick->setProperty("contentY", flick->property("contentHeight").toReal() - flick->height());
    auto *save = sceneItem(window->contentItem(), QStringLiteral("saveTrackAppearance"));
    QTRY_VERIFY(save && save->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, save));
    QTRY_VERIFY(!scroll->isVisible());
    QCOMPARE(tracks.appearance(0).value("width").toString(), QStringLiteral("bold"));
    QCOMPARE(tracks.appearance(0).value("showArrows").toBool(), false);
    QCOMPARE(tracks.appearance(1), untouchedB);
    Tracks reopenedAfterEdit(directory.path());
    QCOMPARE(reopenedAfterEdit.appearance(reopenedAfterEdit.rowForFile("a.gpx"))
                 .value("showArrows").toBool(), false);
    auto *open = sceneItem(window->contentItem(), QStringLiteral("trackAppearance"));
    QVERIFY(CheckedTouch::tapControl(window, touch, open));
    QTRY_VERIFY(scroll->isVisible());
    QCOMPARE(tracks.appearance(0).value("showArrows").toBool(), false);
    QVERIFY(CheckedTouch::tapControl(window, touch, arrows));
    QVERIFY(tracks.removeTrack(0));
    QCOMPARE(tracks.rowForFile("b.gpx"), 0);
    const auto appearance = tracks.appearance(0);
    QFile settings(directory.filePath("selection.ini"));
    QVERIFY(settings.open(QIODevice::ReadOnly));
    const auto settingsAfterDeletion = settings.readAll();
    settings.close();
    QFile survivor(directory.filePath("b.gpx"));
    QVERIFY(survivor.open(QIODevice::ReadOnly));
    const auto bytes = survivor.readAll();
    survivor.close();
    flick->setProperty("contentY", flick->property("contentHeight").toReal() - flick->height());
    QTRY_VERIFY(save && save->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, save));
    QCOMPARE(tracks.appearance(0), appearance);
    QVERIFY(settings.open(QIODevice::ReadOnly));
    QCOMPARE(settings.readAll(), settingsAfterDeletion);
    settings.close();
    QVERIFY(survivor.open(QIODevice::ReadOnly));
    QCOMPARE(survivor.readAll(), bytes);
    survivor.close();
    Tracks reopened(directory.path());
    QCOMPARE(reopened.appearance(reopened.rowForFile("b.gpx")), appearance);

    // A notified same-path download is a new entry, even though its row is unchanged.
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!scroll->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, open));
    QTRY_VERIFY(scroll->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, arrows));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("b.gpx"), gpx));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(directory.filePath("b.gpx")));
    const auto replacementAppearance = tracks.appearance(tracks.rowForFile("b.gpx"));
    QVERIFY(settings.open(QIODevice::ReadOnly));
    const auto settingsAfterReplacement = settings.readAll();
    settings.close();
    QVERIFY(survivor.open(QIODevice::ReadOnly));
    const auto replacementBytes = survivor.readAll();
    survivor.close();
    flick->setProperty("contentY", flick->property("contentHeight").toReal() - flick->height());
    QTRY_VERIFY(save && save->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, save));
    QCOMPARE(tracks.appearance(tracks.rowForFile("b.gpx")), replacementAppearance);
    QVERIFY(settings.open(QIODevice::ReadOnly));
    QCOMPARE(settings.readAll(), settingsAfterReplacement);
    settings.close();
    QVERIFY(survivor.open(QIODevice::ReadOnly));
    QCOMPARE(survivor.readAll(), replacementBytes);
    survivor.close();
    Tracks reopenedReplacement(directory.path());
    QCOMPARE(reopenedReplacement.appearance(reopenedReplacement.rowForFile("b.gpx")), replacementAppearance);

    // An unannounced external write cannot invalidate an identity the application still owns.
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!scroll->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, open));
    QTRY_VERIFY(scroll->isVisible());
    const bool oldArrows = tracks.appearance(0).value("showArrows").toBool();
    QVERIFY(CheckedTouch::tapControl(window, touch, arrows));
    const QByteArray externalGpx = gpx + "\n";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("b.gpx"), externalGpx));
    flick->setProperty("contentY", flick->property("contentHeight").toReal() - flick->height());
    QTRY_VERIFY(save && save->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, save));
    QTRY_VERIFY(!scroll->isVisible());
    QCOMPARE(tracks.appearance(0).value("showArrows").toBool(), !oldArrows);
    QVERIFY(survivor.open(QIODevice::ReadOnly));
    QCOMPARE(survivor.readAll(), externalGpx);
    survivor.close();
    Tracks reopenedExternal(directory.path());
    QCOMPARE(reopenedExternal.appearance(reopenedExternal.rowForFile("b.gpx")), tracks.appearance(0));

    // An unloadable notified replacement also invalidates the open dialog.
    QVERIFY(CheckedTouch::tapControl(window, touch, open));
    QTRY_VERIFY(scroll->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, arrows));
    const auto oldIdentity = tracks.entryIdentity(0);
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("b.gpx"), QByteArray("<gpx><broken")));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(directory.filePath("b.gpx")));
    QCOMPARE(tracks.rowForIdentity(oldIdentity), -1);
    const auto malformedAppearance = tracks.appearance(0);
    QVERIFY(settings.open(QIODevice::ReadOnly));
    const auto malformedSettings = settings.readAll();
    settings.close();
    flick->setProperty("contentY", flick->property("contentHeight").toReal() - flick->height());
    QTRY_VERIFY(save && save->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, save));
    QCOMPARE(tracks.appearance(0), malformedAppearance);
    QVERIFY(settings.open(QIODevice::ReadOnly));
    QCOMPARE(settings.readAll(), malformedSettings);
    settings.close();
    QVERIFY(survivor.open(QIODevice::ReadOnly));
    QCOMPARE(survivor.readAll(), QByteArray("<gpx><broken"));
}

void TrackLibraryChangeTest::trackIdentityFollowsMovesAndRejectsReplacements()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QByteArray gpx = R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"/><trkpt lat="0" lon="0.001"/></trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("a.gpx"), gpx));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("b.gpx"), gpx));
    Tracks tracks(directory.path());
    const auto a = tracks.entryIdentity(tracks.rowForFile("a.gpx"));
    const auto b = tracks.entryIdentity(tracks.rowForFile("b.gpx"));
    QVERIFY(!a.isEmpty() && !b.isEmpty() && a != b);
    QVERIFY(tracks.addWaypoint("a.gpx", QPointF(0.0005, 0), "point", {}, {}));
    QCOMPARE(tracks.rowForIdentity(a), tracks.rowForFile("a.gpx"));
    QCOMPARE(tracks.renameTrack(tracks.rowForIdentity(a), "renamed"), QStringLiteral("renamed"));
    QVERIFY(tracks.createFolder({}, "folder"));
    QVERIFY(tracks.moveTrack("renamed.gpx", "folder"));
    QCOMPARE(tracks.rowForIdentity(a), tracks.rowForFile("folder/renamed.gpx"));
    QVERIFY(tracks.setAppearanceForIdentity(a, {{"width", "bold"}}));
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("b.gpx"), gpx));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(directory.filePath("b.gpx")));
    QCOMPARE(tracks.rowForIdentity(b), -1);
    QVERIFY(!tracks.setAppearanceForIdentity(b, {{"width", "bold"}}));
    const auto replacement = tracks.entryIdentity(tracks.rowForFile("b.gpx"));
    QVERIFY(!replacement.isEmpty() && replacement != b);
    QVERIFY(MapDownloadFixtures::writeFile(directory.filePath("folder/b.gpx"), gpx));
    Tracks replacing(directory.path());
    const auto source = replacing.entryIdentity(replacing.rowForFile("folder/b.gpx"));
    const auto target = replacing.entryIdentity(replacing.rowForFile("b.gpx"));
    QVERIFY(replacing.moveTrack("folder/b.gpx", {}, Tracks::ReplaceTrack));
    QCOMPARE(replacing.rowForIdentity(target), -1);
    QCOMPARE(replacing.rowForIdentity(source), replacing.rowForFile("b.gpx"));
}
