#include "TrackLibraryChangeTest.h"
#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "fixtures/WaypointGroup.h"
#include "mapview/MainWindow.h"
#include "tracks/Tracks.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QAccessible>
#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>

using namespace MapViewTestSupport;

void TrackLibraryChangeTest::downloadedReplacementNotifiesIdentityChange()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath("download.gpx");
    const QByteArray first("<gpx version=\"1.1\"><trk><trkseg><trkpt lat=\"48\" lon=\"11\"/></trkseg></trk></gpx>");
    const QByteArray replacement("<gpx version=\"1.1\"><trk><trkseg><trkpt lat=\"49\" lon=\"12\"/></trkseg></trk></gpx>");
    QVERIFY(MapDownloadFixtures::writeFile(path, first));
    Tracks tracks(directory.path());
    const int row = tracks.rowForFile("download.gpx");
    QVERIFY(row >= 0);
    auto selected = tracks.entryIdentity(row);
    QVERIFY(!selected.isEmpty());
    QSignalSpy changed(&tracks, &Tracks::dataChanged);
    QList<int> selectedRows;
    QList<QString> currentIdentities;
    QObject observer;
    QObject::connect(&tracks, &Tracks::dataChanged, &observer, [&] {
        selectedRows.append(tracks.rowForIdentity(selected));
        currentIdentities.append(tracks.entryIdentity(tracks.rowForFile("download.gpx")));
    });

    QVERIFY(MapDownloadFixtures::writeFile(path, QByteArray("not a GPX file")));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(path));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(selectedRows, QList<int>{-1});
    QVERIFY(!currentIdentities.last().isEmpty());
    QVERIFY(currentIdentities.last() != selected);
    selected = currentIdentities.last();

    QVERIFY(MapDownloadFixtures::writeFile(path, replacement));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(path));
    QCOMPARE(changed.count(), 2);
    QCOMPARE(selectedRows, (QList<int>{-1, -1}));
    QVERIFY(!currentIdentities.last().isEmpty());
    QVERIFY(currentIdentities.last() != selected);
    QCOMPARE(tracks.rowForIdentity(currentIdentities.last()), row);
}

static void refreshOtherTrackAppearance(Tracks &tracks, const QString &trackDirectory,
                                        const QString &otherPath, int otherRow)
{
    const auto selectionPath = QDir(trackDirectory).filePath(QStringLiteral("selection.ini"));
    {
        QSettings visibilityWrite(selectionPath, QSettings::IniFormat);
        const auto hiddenFiles = visibilityWrite.value(QStringLiteral("hidden")).toStringList();
        const auto savedAppearances = visibilityWrite.value(QStringLiteral("appearance")).toMap();
        QVERIFY(hiddenFiles.contains(QStringLiteral("download.gpx")));
        QVERIFY(hiddenFiles.contains(QStringLiteral("other.gpx")));
        QVERIFY(savedAppearances.contains(QStringLiteral("download.gpx")));
        QCOMPARE(savedAppearances.value(QStringLiteral("download.gpx")).toMap()
                     .value(QStringLiteral("coloring")).toString(),
                 QStringLiteral("elevation"));
    }
    const QVariantMap savedSplit{{"type", "distance"}, {"interval", 1000}};
    const QVariantMap savedFilter{{"smoothing", 10}};
    {
        QSettings saved(selectionPath, QSettings::IniFormat);
        saved.setValue("joinedSegments", QStringList{"download.gpx", "gone.gpx"});
        saved.setValue("splits", QVariantMap{{"download.gpx", savedSplit}, {"gone.gpx", savedSplit}});
        saved.setValue("gpsFilters", QVariantMap{{"download.gpx", savedFilter}});
    }
    QVERIFY(tracks.setGradientAppearance(otherRow, {}, {}, QStringLiteral("speed")));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(otherPath));
    QCOMPARE(tracks.appearance(otherRow).value("coloring").toString(), QStringLiteral("speed"));
    QVERIFY(!tracks.appearance(otherRow).contains("gradientPalette"));
    {
        QSettings appearanceWrite(selectionPath, QSettings::IniFormat);
        QCOMPARE(appearanceWrite.value("joinedSegments").toStringList(), QStringList{"download.gpx"});
        QCOMPARE(appearanceWrite.value("splits").toMap(), (QVariantMap{{"download.gpx", savedSplit}}));
        QCOMPARE(appearanceWrite.value("gpsFilters").toMap(), (QVariantMap{{"download.gpx", savedFilter}}));
        const auto hiddenFiles = appearanceWrite.value(QStringLiteral("hidden")).toStringList();
        const auto savedAppearances = appearanceWrite.value(QStringLiteral("appearance")).toMap();
        QVERIFY(hiddenFiles.contains(QStringLiteral("download.gpx")));
        QVERIFY(savedAppearances.contains(QStringLiteral("download.gpx")));
        QCOMPARE(savedAppearances.value(QStringLiteral("download.gpx")).toMap()
                     .value(QStringLiteral("coloring")).toString(),
                 QStringLiteral("elevation"));
        QVERIFY(hiddenFiles.contains(QStringLiteral("other.gpx")));
        QCOMPARE(savedAppearances.value(QStringLiteral("other.gpx")).toMap()
                     .value(QStringLiteral("coloring")).toString(),
                 QStringLiteral("speed"));
    }
}

static void checkReopenedTrackStyles(const QString &trackDirectory)
{
    Tracks reopened(trackDirectory);
    const auto overlay = reopened.appearance(reopened.rowForFile("other.gpx"));
    QCOMPARE(overlay.value("coloring").toString(), QStringLiteral("speed"));
    QCOMPARE(overlay.value("gradientPalette").toString(), QStringLiteral("river"));
    QVERIFY(!reopened.shownFiles().contains(QStringLiteral("download.gpx")));
    QCOMPARE(reopened.appearance(reopened.rowForFile(QStringLiteral("download.gpx"))).value(QStringLiteral("coloring")).toString(),
             QStringLiteral("elevation"));
}

void MapViewTest::refreshesDownloadedTrack()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto trackDirectory = directory.filePath(QStringLiteral("tracks"));
    QVERIFY(QDir().mkpath(trackDirectory));
    const auto path = QDir(trackDirectory).filePath(QStringLiteral("download.gpx"));
    const QByteArray first("<gpx version=\"1.1\"><trk><trkseg><trkpt lat=\"48\" lon=\"11\"/></trkseg></trk></gpx>");
    const QByteArray replacement("<gpx version=\"1.1\"><trk><trkseg><trkpt lat=\"49\" lon=\"12\"/></trkseg></trk></gpx>");
    QVERIFY(MapDownloadFixtures::writeFile(path, first));
    Tracks tracks(trackDirectory);
    QSignalSpy removed(&tracks, &Tracks::trackRemoved);
    int row = tracks.rowForFile(QStringLiteral("download.gpx"));
    QVERIFY(row >= 0);
    QVERIFY(tracks.setShown(row, false));
    QVERIFY(tracks.setGradientAppearance(row, {}, {}, QStringLiteral("elevation")));
    QVERIFY(MapDownloadFixtures::writeFile(path, replacement));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(path));
    row = tracks.rowForFile(QStringLiteral("download.gpx"));
    QVERIFY(row >= 0);
    QVERIFY(!tracks.shownFiles().contains(QStringLiteral("download.gpx")));
    QCOMPARE(tracks.appearance(row).value(QStringLiteral("coloring")).toString(), QStringLiteral("elevation"));
    QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("maps/backup"))));
    const auto backup = directory.filePath(QStringLiteral("maps/backup/download.gpx"));
    QVERIFY(QFile::rename(path, backup));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(path));
    QCOMPARE(tracks.rowForFile(QStringLiteral("download.gpx")), -1);
    QCOMPARE(removed.size(), 0);
    const auto otherPath = QDir(trackDirectory).filePath(QStringLiteral("other.gpx"));
    QCOMPARE(tracks.rowForFile("other.gpx"), -1);
    QList<int> insertRows;
    QObject observer;
    connect(&tracks, &Tracks::rowsAboutToBeInserted, &observer, [&] {
        insertRows.append(tracks.rowForFile("other.gpx"));
    });
    connect(&tracks, &Tracks::rowsInserted, &observer, [&] {
        insertRows.append(tracks.rowForFile("other.gpx"));
    });
    const QByteArray styled = R"(<gpx version="1.1" xmlns:osmand="https://osmand.net">
        <extensions><osmand:coloring_type>altitude</osmand:coloring_type><osmand:color_palette>river</osmand:color_palette></extensions>
        <trk><trkseg><trkpt lat="48" lon="11"/><trkpt lat="48" lon="12"/></trkseg></trk></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(otherPath, styled));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(otherPath));
    QCOMPARE(insertRows, (QList<int>{-1, 0}));
    const int otherRow = tracks.rowForFile(QStringLiteral("other.gpx"));
    QVERIFY(otherRow >= 0);
    QVERIFY(!tracks.appearance(otherRow).contains("coloring"));
    QVERIFY(!tracks.appearance(otherRow).contains("gradientPalette"));
    QVERIFY(tracks.isShown(otherRow));
    QVERIFY(tracks.setShown(otherRow, false));
    refreshOtherTrackAppearance(tracks, trackDirectory, otherPath, otherRow);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QFile::rename(backup, path));
    tracks.refreshDownloadedTrack(QUrl::fromLocalFile(path));
    row = tracks.rowForFile(QStringLiteral("download.gpx"));
    QVERIFY(row >= 0);
    QVERIFY(!tracks.shownFiles().contains(QStringLiteral("download.gpx")));
    QCOMPARE(tracks.appearance(row).value(QStringLiteral("coloring")).toString(), QStringLiteral("elevation"));
    checkReopenedTrackStyles(trackDirectory);
}

static void importVisibilityTracks(const QTemporaryDir &directory, Tracks &tracks)
{
    using namespace MapDownloadFixtures;
    for (const auto &name : {QStringLiteral("River.gpx"), QStringLiteral("Coast.gpx")}) {
        const auto source = directory.filePath(name);
        QVERIFY(writeFile(source, waypointGroupGpx));
        QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    }
}

void MapViewTest::persistsTrackVisibilitySelection()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath(QStringLiteral("tracks"));
    Tracks tracks(root);
    importVisibilityTracks(directory, tracks);
    if (QTest::currentTestFailed())
        return;
    QSignalSpy changed(&tracks, &Tracks::visibilityChanged);
    QVERIFY(!tracks.setShownFiles({"missing.gpx"}));
    QCOMPARE(changed.count(), 0);
    QCOMPARE(tracks.shownFiles().size(), 2);
    const auto selection = QDir(root).filePath(QStringLiteral("selection.ini"));
    QVERIFY(QDir().mkdir(selection));
    QVERIFY(!tracks.setShownFiles({"River.gpx"}));
    QVERIFY(!tracks.error().isEmpty());
    QCOMPARE(changed.count(), 0);
    QCOMPARE(tracks.shownFiles().size(), 2);
    QVERIFY(QDir().rmdir(selection));
    QVERIFY(tracks.setShownFiles({"River.gpx", "River.gpx"}));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(tracks.shownFiles(), QStringList{"River.gpx"});
    QVERIFY(tracks.setShownFiles({"River.gpx"}));
    QCOMPARE(changed.count(), 1);
    Tracks restarted(root);
    QCOMPARE(restarted.shownFiles(), QStringList{"River.gpx"});
}

void TrackLibraryChangeTest::restoresMovedQuickSelection()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto quickRoot = directory.filePath(QStringLiteral("quick-action"));
    Tracks quickTracks(quickRoot);
    importVisibilityTracks(directory, quickTracks);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(quickTracks.createFolder({}, QStringLiteral("Hikes")));
    const auto quickSelection = QDir(quickRoot).filePath(QStringLiteral("selection.ini"));
    QVERIFY(QDir().mkdir(quickSelection));
    QVERIFY(!quickTracks.toggleAllShown());
    QCOMPARE(quickTracks.shownFiles().size(), 2);
    QVERIFY(QDir().rmdir(quickSelection));
    QVERIFY(quickTracks.toggleAllShown());
    QVERIFY(quickTracks.shownFiles().isEmpty());
    {
        QSettings settings(quickSelection, QSettings::IniFormat);
        auto backup = settings.value(QStringLiteral("quickActionBackup")).toStringList();
        std::sort(backup.begin(), backup.end());
        QCOMPARE(backup, (QStringList{QStringLiteral("Coast.gpx"), QStringLiteral("River.gpx")}));
    }

    QVERIFY(quickTracks.moveTrack(QStringLiteral("River.gpx"), QStringLiteral("Hikes")));
    QVERIFY(quickTracks.removeTrackFile(QStringLiteral("Coast.gpx")));
    {
        QSettings settings(quickSelection, QSettings::IniFormat);
        QCOMPARE(settings.value(QStringLiteral("quickActionBackup")).toStringList(),
                 QStringList{QStringLiteral("Hikes/River.gpx")});
    }

    QVERIFY(quickTracks.toggleAllShown());
    QCOMPARE(quickTracks.shownFiles(), QStringList{QStringLiteral("Hikes/River.gpx")});
    {
        QSettings settings(quickSelection, QSettings::IniFormat);
        QVERIFY(!settings.contains(QStringLiteral("quickActionBackup")));
    }

}

void MapViewTest::stagesTrackVisibilityWithTouch()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    const auto river = directory.filePath(QStringLiteral("River.gpx"));
    const auto coast = directory.filePath(QStringLiteral("Coast.gpx"));
    QVERIFY(writeFile(river, waypointGroupGpx));
    QVERIFY(writeFile(coast, waypointGroupGpx));
    QVERIFY(tracks.createFolder({}, "Hikes"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(river), "Hikes"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(coast)));
    QVERIFY(tracks.setShownFiles({"Coast.gpx"}));

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    QVERIFY(QMetaObject::invokeMethod(window->findChild<QObject *>(QStringLiteral("tracksAction")), "trigger"));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) {
        auto *control = item(name);
        if (!control || !control->isVisible() || !control->isEnabled()) {
            return false;
        }
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
        return true;
    };
    QTRY_VERIFY(item("tracksOnMap") && item("tracksOnMap")->isVisible());
    waitForLayers(window);
    QVERIFY(tap("tracksOnMap"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("trackVisibilityDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("visibilityTrackList")
                && item("visibilityTrackList")->property("count").toInt() == 1);
    QVERIFY(tap("stageAllTrackVisibility"));
    QCOMPARE(tracks.shownFiles(), QStringList{"Coast.gpx"});
    QVERIFY(tap("cancelTrackVisibility"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(tracks.shownFiles(), QStringList{"Coast.gpx"});

    QVERIFY(tap("tracksOnMap"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QVERIFY(tap("allVisibilityTracksTab"));
    QTRY_VERIFY(item("visibilityTrackList")
                && item("visibilityTrackList")->property("count").toInt() == 2);
    QTRY_VERIFY(item("stageTrackVisibility-Hikes/River.gpx"));
    auto *riverCheck = QAccessible::queryAccessibleInterface(item("stageTrackVisibility-Hikes/River.gpx"));
    auto *coastCheck = QAccessible::queryAccessibleInterface(item("stageTrackVisibility-Coast.gpx"));
    QVERIFY(riverCheck && coastCheck);
    QCOMPARE(riverCheck->role(), QAccessible::CheckBox);
    QCOMPARE(riverCheck->text(QAccessible::Name), QStringLiteral("Show track on map: Hikes/River.gpx"));
    QCOMPARE(coastCheck->role(), QAccessible::CheckBox);
    QCOMPARE(coastCheck->text(QAccessible::Name),
             QStringLiteral("Show track on map: %1").arg(item("stageTrackVisibility-Coast.gpx")->property("text").toString()));
    QVERIFY(!riverCheck->state().checked);
    QVERIFY(coastCheck->state().checked);
    QVERIFY(tap("stageTrackVisibility-Hikes/River.gpx"));
    QVERIFY(tap("stageTrackVisibility-Coast.gpx"));
    QTRY_VERIFY(riverCheck->state().checked);
    QTRY_VERIFY(!coastCheck->state().checked);
    QCOMPARE(tracks.shownFiles(), QStringList{"Coast.gpx"});
    saveScreenshot(window, QStringLiteral("phone-tracks-on-map.png"));
    const auto selection = directory.filePath(QStringLiteral("tracks/selection.ini"));
    const auto parkedSelection = directory.filePath(QStringLiteral("tracks/selection.ini.parked"));
    QVERIFY(QFile::rename(selection, parkedSelection));
    QVERIFY(QDir().mkdir(selection));
    QVERIFY(tap("applyTrackVisibility"));
    auto *visibilityError = item("trackVisibilityError");
    QTRY_VERIFY(visibilityError && visibilityError->isVisible());
    auto *accessibleVisibilityError = QAccessible::queryAccessibleInterface(visibilityError);
    QVERIFY(accessibleVisibilityError);
    QCOMPARE(accessibleVisibilityError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleVisibilityError->text(QAccessible::Name), tracks.error());
    QCOMPARE(tracks.shownFiles(), QStringList{"Coast.gpx"});
    QVERIFY(dialog->property("opened").toBool());
    QVERIFY(QDir().rmdir(selection));
    QVERIFY(QFile::rename(parkedSelection, selection));
    QVERIFY(tap("applyTrackVisibility"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(tracks.shownFiles(), QStringList{"Hikes/River.gpx"});

    QVERIFY(tracks.setShownFiles({"Coast.gpx"}));
    QVERIFY(tap("trackFolder-Hikes"));
    QVERIFY(tap("manageTrackFolders"));
    QTRY_VERIFY(item("showTrackFolderOnMap") && item("showTrackFolderOnMap")->isVisible());
    QVERIFY(tap("showTrackFolderOnMap"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("visibilityTrackList")
                && item("visibilityTrackList")->property("count").toInt() == 1);
    QTRY_VERIFY(item("stageTrackVisibility-Hikes/River.gpx")
                && item("stageTrackVisibility-Hikes/River.gpx")->property("checked").toBool());
    QCOMPARE(tracks.shownFiles(), QStringList{"Coast.gpx"});
    QVERIFY(tap("applyTrackVisibility"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(tracks.shownFiles().size(), 2);

    // Populate the scrollable list after checking the two-track interaction.
    for (int i = 0; i < 20; ++i) {
        const auto extra = directory.filePath(QStringLiteral("Track%1.gpx").arg(i, 2, 10, QLatin1Char('0')));
        QVERIFY(writeFile(extra, waypointGroupGpx));
        QVERIFY(tracks.importGpx(QUrl::fromLocalFile(extra), "Hikes"));
    }
    const QStringList shownBeforeScroll{"Coast.gpx", "Hikes/River.gpx"};
    QVERIFY(tracks.setShownFiles(shownBeforeScroll));
    const auto shownBeforeCancel = tracks.shownFiles();

    QVERIFY(tap("manageTrackFolders"));
    QTRY_VERIFY(item("showTrackFolderOnMap") && item("showTrackFolderOnMap")->isVisible());
    QVERIFY(tap("showTrackFolderOnMap"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("visibilityTrackList"));
    auto *visibilityList = item("visibilityTrackList");
    QTRY_VERIFY(visibilityList && visibilityList->property("count").toInt() == 21);
    QTRY_VERIFY(visibilityList->property("contentHeight").toReal() > visibilityList->height());
    saveScreenshot(window, QStringLiteral("track-visibility-initial.png"));

    const QPoint start = visibilityList->mapToScene(
        QPointF(visibilityList->width() / 2, visibilityList->height() * 0.8)).toPoint();
    const QPoint end = visibilityList->mapToScene(
        QPointF(visibilityList->width() / 2, visibilityList->height() * 0.2)).toPoint();
    const auto atEnd = [visibilityList] { return visibilityList->property("atYEnd").toBool(); };
    for (int swipe = 0; swipe < 12 && !atEnd(); ++swipe) {
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 8; ++step) {
            QTest::qWait(30);
            QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 8, window);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
        QTRY_VERIFY(!visibilityList->property("moving").toBool());
    }
    QVERIFY(atEnd());
    saveScreenshot(window, QStringLiteral("track-visibility-scrolled.png"));
    QVERIFY(tap("cancelTrackVisibility"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QCOMPARE(tracks.shownFiles(), shownBeforeCancel);
}
