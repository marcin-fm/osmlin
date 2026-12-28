#include "MapViewTest.h"
#include "mapview/tracks/library/TrackLibraryChangeTest.h"
#include "backup/PlaceBackup.h"
#include "fixtures/MapDownloadFixtures.h"
#include "fixtures/WaypointGroup.h"
#include "places/Favorites.h"
#include "places/MapMarkers.h"
#include "tracks/TrackList.h"
#include "tracks/Tracks.h"
#include "settings/UnitFormatter.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

using MapViewTestSupport::waypointGroupGpx;

namespace {
void preservesReentrantTrackFolderSortAfterSaveFailure();

struct RelocationNotifications {
    QStringList events;
    QMap<QString, QString> paths;
    QObject context;

    explicit RelocationNotifications(Tracks &tracks)
    {
        QObject::connect(&tracks, &Tracks::tracksRelocated, &context, [this](const QMap<QString, QString> &mapping) {
            events.append("relocated");
            paths = mapping;
        });
        QObject::connect(&tracks, &Tracks::dataChanged, &context, [this] { events.append("data"); });
        QObject::connect(&tracks, &Tracks::foldersChanged, &context, [this] { events.append("folders"); });
        QObject::connect(&tracks, &Tracks::sortModeChanged, &context, [this] { events.append("sort"); });
    }
};
}

void MapViewTest::relocatesTrackFolders()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.filePath("tracks"));
    const auto source = directory.filePath("River.gpx");
    QVERIFY(MapDownloadFixtures::writeFile(source, waypointGroupGpx));
    Tracks tracks(root.path());
    QVERIFY(tracks.createFolder({}, "Trips"));
    QVERIFY(tracks.createFolder("Trips", "Spring"));
    QVERIFY(tracks.createFolder({}, "Trips extra"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source), "Trips/Spring"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source), "Trips extra"));
    QVERIFY(tracks.setFolderSortMode("Trips", Tracks::NameDescending));
    QVERIFY(tracks.setFolderSortMode("Trips/Spring", Tracks::DurationAscending));
    QVERIFY(tracks.setFolderSortMode("Trips extra", Tracks::DurationAscending));
    RelocationNotifications notifications(tracks);
    QVERIFY(tracks.renameFolder("Trips", " Trips "));
    QVERIFY(notifications.events.isEmpty());
    QVERIFY(tracks.renameFolder("Trips", "Journeys"));
    QCOMPARE(notifications.events, (QStringList{"relocated", "data", "folders", "sort"}));
    QCOMPARE(notifications.paths, (QMap<QString, QString>{{"Trips/Spring/River.gpx", "Journeys/Spring/River.gpx"}}));
    QVERIFY(root.exists("Journeys/Spring/River.gpx"));
    QVERIFY(!root.exists("Trips"));
    QVERIFY(tracks.rowForFile("Journeys/Spring/River.gpx") >= 0);
    QVERIFY(tracks.rowForFile("Trips extra/River.gpx") >= 0);
    QCOMPARE(tracks.folderSortMode("Journeys"), Tracks::NameDescending);
    QCOMPARE(tracks.folderSortMode("Journeys/Spring"), Tracks::DurationAscending);
    QCOMPARE(tracks.folderSortMode("Trips extra"), Tracks::DurationAscending);
    Tracks reopened(root.path());
    QCOMPARE(reopened.rowCount(), 2);
    QCOMPARE(reopened.folderSortMode("Journeys"), Tracks::NameDescending);
    QCOMPARE(reopened.folderSortMode("Journeys/Spring"), Tracks::DurationAscending);
    QCOMPARE(reopened.folderSortMode("Trips extra"), Tracks::DurationAscending);
}

void MapViewTest::rollsBackTrackFolderRelocation()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.filePath("tracks"));
    const auto source = directory.filePath("River.gpx");
    QVERIFY(MapDownloadFixtures::writeFile(source, waypointGroupGpx));
    Tracks tracks(root.path());
    QVERIFY(tracks.createFolder({}, "Old"));
    QVERIFY(tracks.createFolder("Old", "Nested"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source), "Old/Nested"));
    QVERIFY(tracks.setFolderSortMode("Old/Nested", Tracks::DurationAscending));
    const auto settings = root.filePath("selection.ini");
    QVERIFY(QFile::rename(settings, settings + ".saved"));
    QVERIFY(QDir().mkdir(settings));
    RelocationNotifications notifications(tracks);
    QCOMPARE(tracks.rowForFile("Old/Nested/River.gpx"), 0);
    int provisionalRow = -1;
    connect(&tracks, &Tracks::errorChanged, &tracks, [&] {
        provisionalRow = tracks.rowForFile("New/Nested/River.gpx");
    });
    QVERIFY(!tracks.renameFolder("Old", "New"));
    QCOMPARE(provisionalRow, 0);
    QCOMPARE(tracks.rowForFile("New/Nested/River.gpx"), -1);
    QVERIFY(!tracks.error().isEmpty());
    QVERIFY(notifications.events.isEmpty());
    QVERIFY(root.exists("Old/Nested/River.gpx"));
    QVERIFY(!root.exists("New"));
    QVERIFY(tracks.rowForFile("Old/Nested/River.gpx") >= 0);
    QCOMPARE(tracks.folderSortMode("Old/Nested"), Tracks::DurationAscending);
    QVERIFY(tracks.folders().contains("Old/Nested"));

    QStringList events;
    connect(&tracks, &Tracks::trackRemoved, &tracks, [&](const QString &file) {
        events.append("removed:" + file);
    });
    connect(&tracks, &Tracks::errorChanged, &tracks, [&] { events.append("error"); });
    connect(&tracks, &Tracks::visibilityChanged, &tracks, [&] { events.append("visibility"); });
    connect(&tracks, &Tracks::foldersChanged, &tracks, [&] { events.append("folders"); });
    // The failed save leaves the same error in place; deletion still publishes.
    QVERIFY(!tracks.removeFolder("Old"));
    QCOMPARE(events, (QStringList{"removed:Old/Nested/River.gpx", "visibility", "folders"}));
    QVERIFY(!tracks.error().isEmpty());
    QVERIFY(!root.exists("Old"));
    QCOMPARE(tracks.rowForFile("Old/Nested/River.gpx"), -1);
    QVERIFY(!tracks.folders().contains("Old"));
}

void MapViewTest::publishesTrackFolderWhenRollbackFails()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.filePath("tracks"));
    const auto source = directory.filePath("River.gpx");
    QVERIFY(MapDownloadFixtures::writeFile(source, waypointGroupGpx));
    Tracks tracks(root.path());
    QVERIFY(tracks.createFolder({}, "Old"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source), "Old"));
    QVERIFY(tracks.setFolderSortMode("Old", Tracks::NameDescending));
    const auto settings = root.filePath("selection.ini");
    QVERIFY(QFile::rename(settings, settings + ".saved"));
    QVERIFY(QDir().mkdir(settings));
    bool blockedRollback = false;
    RelocationNotifications notifications(tracks);
    QObject::connect(&tracks, &Tracks::errorChanged, &notifications.context, [&] {
        if (!tracks.error().isEmpty())
            blockedRollback = QDir().mkdir(root.filePath("Old"));
    });
    QVERIFY(!tracks.renameFolder("Old", "New"));
    QVERIFY(blockedRollback);
    QVERIFY(!tracks.error().isEmpty());
    QVERIFY(root.exists("New/River.gpx"));
    QVERIFY(tracks.rowForFile("New/River.gpx") >= 0);
    QVERIFY(tracks.folders().contains("New"));
    QCOMPARE(tracks.folderSortMode("New"), Tracks::NameDescending);
    QCOMPARE(notifications.paths, (QMap<QString, QString>{{"Old/River.gpx", "New/River.gpx"}}));
    QCOMPARE(notifications.events, (QStringList{"relocated", "data", "folders", "sort"}));
}

void MapViewTest::rollsBackTrackSortModesWhenSettingsCannotBeSaved()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.filePath("tracks"));
    Tracks tracks(root.path());
    QVERIFY(tracks.createFolder({}, "Trips"));
    QVERIFY(tracks.createFolder("Trips", "Spring"));
    QVERIFY(tracks.setFolderSortMode("Trips", Tracks::NameDescending));
    QVERIFY(tracks.setFolderSortMode("Trips/Spring", Tracks::DurationAscending));

    QSignalSpy sortModeChanged(&tracks, &Tracks::sortModeChanged);
    QVERIFY(sortModeChanged.isValid());
    const auto settings = root.filePath("selection.ini");
    QVERIFY(QFile::rename(settings, settings + ".saved"));
    QVERIFY(QDir().mkdir(settings));
    QVERIFY(QFileInfo(settings + ".saved").isFile());
    QVERIFY(QFileInfo(settings).isDir());

    QVERIFY(!tracks.setFolderSortMode("Trips", Tracks::NameAscending));
    QVERIFY(QFileInfo(settings).isDir());
    QCOMPARE(tracks.folderSortMode("Trips"), Tracks::NameDescending);
    QCOMPARE(tracks.folderSortMode("Trips/Spring"), Tracks::DurationAscending);
    QCOMPARE(sortModeChanged.size(), 0);

    QVERIFY(!tracks.setSubfolderSortMode("Trips", Tracks::NameAscending));
    QVERIFY(QFileInfo(settings).isDir());
    QCOMPARE(tracks.folderSortMode("Trips"), Tracks::NameDescending);
    QCOMPARE(tracks.folderSortMode("Trips/Spring"), Tracks::DurationAscending);
    QCOMPARE(sortModeChanged.size(), 0);
    preservesReentrantTrackFolderSortAfterSaveFailure();
}

namespace {
void preservesReentrantTrackFolderSortAfterSaveFailure()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.filePath("tracks"));
    Tracks tracks(root.path());
    QVERIFY(tracks.createFolder({}, "Trips"));
    QVERIFY(tracks.createFolder({}, "Archive"));
    QVERIFY(tracks.setFolderSortMode("Trips", Tracks::NameDescending));
    const auto settings = root.filePath("selection.ini");
    QVERIFY(QFile::rename(settings, settings + ".saved"));
    QVERIFY(QDir().mkdir(settings));

    bool observedFailure = false;
    bool restoredSettings = false;
    bool createdFolder = false;
    bool sawRollback = false;
    bool savedOtherSort = false;
    QObject::connect(&tracks, &Tracks::errorChanged, &tracks, [&] {
        if (tracks.error().isEmpty() || observedFailure)
            return;
        observedFailure = true;
        sawRollback = tracks.folderSortMode("Trips") == Tracks::NameDescending;
        restoredSettings = QDir().rmdir(settings) && QFile::rename(settings + ".saved", settings);
        createdFolder = tracks.createFolder({}, "Unrelated");
        savedOtherSort = tracks.setFolderSortMode("Archive", Tracks::DurationAscending)
                         && tracks.setFolderSortMode("Trips", Tracks::DurationAscending);
    });
    QVERIFY(!tracks.setFolderSortMode("Trips", Tracks::NameAscending));
    QVERIFY(observedFailure);
    QVERIFY(restoredSettings);
    QVERIFY(createdFolder);
    QVERIFY(sawRollback);
    QVERIFY(savedOtherSort);
    QVERIFY(tracks.error().isEmpty());
    QCOMPARE(tracks.folderSortMode("Trips"), Tracks::DurationAscending);
    QCOMPARE(tracks.folderSortMode("Archive"), Tracks::DurationAscending);
    QVERIFY(root.exists("Unrelated"));
    Tracks reopened(root.path());
    QCOMPARE(reopened.folderSortMode("Trips"), Tracks::DurationAscending);
    QCOMPARE(reopened.folderSortMode("Archive"), Tracks::DurationAscending);

    QPointer<Tracks> doomed = new Tracks(root.path());
    QVERIFY(QFile::rename(settings, settings + ".saved"));
    QVERIFY(QDir().mkdir(settings));
    QObject::connect(doomed.data(), &Tracks::errorChanged, [&] { delete doomed.data(); });
    QVERIFY(!doomed->setFolderSortMode("Trips", Tracks::NameAscending));
    QVERIFY(doomed.isNull());

    QVERIFY(QDir().rmdir(settings));
    QVERIFY(QFile::rename(settings + ".saved", settings));
    QPointer<Tracks> cleared = new Tracks(root.path());
    QVERIFY(!cleared->createFolder({}, "Trips"));
    QVERIFY(!cleared->error().isEmpty());
    QObject::connect(cleared.data(), &Tracks::errorChanged, [&] { delete cleared.data(); });
    QVERIFY(cleared->setFolderSortMode("Trips", Tracks::NameAscending));
    QVERIFY(cleared.isNull());
}
}

void MapViewTest::managesPhysicalTrackFolders()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.filePath(QStringLiteral("tracks")));
    const auto source = directory.filePath(QStringLiteral("River.gpx"));
    QVERIFY(writeFile(source, waypointGroupGpx));
    Tracks tracks(root.path());
    QVERIFY(tracks.createFolder({}, QStringLiteral("Trips")));
    QVERIFY(tracks.createFolder(QStringLiteral("Trips"), QStringLiteral("Spring")));
    QVERIFY(tracks.createFolder({}, QStringLiteral("Archive")));
    QVERIFY(!tracks.createFolder({}, QStringLiteral("Trips")));
    QVERIFY(!tracks.createFolder({}, QStringLiteral("../escape")));
    QVERIFY(!tracks.createFolder(QStringLiteral("Trips/"), QStringLiteral("Invalid parent")));
    QVERIFY(!tracks.importGpx(QUrl::fromLocalFile(source), QStringLiteral("../escape")));
    QVERIFY(QFile::link(directory.path(), root.filePath(QStringLiteral("Alias"))));
    QVERIFY(!tracks.importGpx(QUrl::fromLocalFile(source), QStringLiteral("Alias")));
    QVERIFY(!tracks.removeFolder(QStringLiteral("Alias")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source), QStringLiteral("Trips/Spring")));
    QCOMPARE(tracks.countInFolder(QStringLiteral("Trips")), 1);
    TrackList list;
    list.setTracks(&tracks);
    QAbstractItemModelTester tester(&list, QAbstractItemModelTester::FailureReportingMode::QtTest);
    QCOMPARE(list.rowCount(), 1);
    list.setFolder(QStringLiteral("Trips"));
    QCOMPARE(list.rowCount(), 0);
    list.setFolder(QStringLiteral("Trips/Spring"));
    QCOMPARE(list.rowCount(), 1);
    QCOMPARE(list.sortMode(), Tracks::NameAscending);
    QVERIFY(tracks.setSubfolderSortMode(QStringLiteral("Trips"), Tracks::DurationAscending));
    QCOMPARE(list.sortMode(), Tracks::DurationAscending);
    QCOMPARE(tracks.folderSortMode("Trips"), Tracks::NameAscending);
    QCOMPARE(tracks.folderSortMode("Archive"), Tracks::NameAscending);
    QCOMPARE(tracks.folderSortMode("rec"), Tracks::LastModified);
    QCOMPARE(tracks.folderSortMode("import"), Tracks::LastModified);
    QVERIFY(!tracks.setSubfolderSortMode("Trips", Tracks::ValueDescending));
    QVERIFY(tracks.setFolderSortMode(QStringLiteral("Trips/Spring"), Tracks::DurationAscending));
    QCOMPARE(list.sortMode(), Tracks::DurationAscending);
    QCOMPARE(tracks.sortMode(), Tracks::LastModified);

    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")), nullptr, &tracks);
    const QString original = QStringLiteral("Trips/Spring/River.gpx");
    const int row = tracks.rowForFile(original);
    QVERIFY(row >= 0);
    QVERIFY(tracks.setAppearance(row, QStringLiteral("#ff123456"), QStringLiteral("12")));
    QVERIFY(tracks.setSplitOptions(row, QStringLiteral("distance"), 200));
    QVERIFY(markers.setWaypointCategories(original, {QStringLiteral("Walks")}));
    QCOMPARE(markers.rowCount(), 1);
    const auto activeColor = markers.activeMarkers().constFirst().color;
    QVERIFY(!tracks.moveFolder(QStringLiteral("Trips"), QStringLiteral("Trips/Spring")));
    QVERIFY(!tracks.moveTrack(original, {}));
    QVERIFY(!tracks.renameFolder(QStringLiteral("Trips"), QStringLiteral("Archive")));
    QVERIFY(root.exists(QStringLiteral("Trips/Spring/River.gpx")));
    QVERIFY(root.exists(QStringLiteral("Archive")));
    QCOMPARE(tracks.fileName(row), original);
    QCOMPARE(markers.selectedWaypointCategories(original), QStringList{QStringLiteral("Walks")});
    QVERIFY(tracks.renameFolder(QStringLiteral("Trips"), QStringLiteral("Journeys")));
    QCOMPARE(list.rowCount(), 0);
    QCOMPARE(tracks.fileName(row), QStringLiteral("Journeys/Spring/River.gpx"));
    QVERIFY(tracks.moveFolder(QStringLiteral("Journeys"), QStringLiteral("Archive")));
    const auto folder = QStringLiteral("Archive/Journeys/Spring");
    const auto moved = folder + QStringLiteral("/River.gpx");
    QCOMPARE(tracks.fileName(row), moved);
    QCOMPARE(markers.selectedWaypointCategories(moved), QStringList{QStringLiteral("Walks")});
    QCOMPARE(markers.activeMarkers().constFirst().color, activeColor);
    QVERIFY(tracks.document(row));
    tracks.setShown(row, false);
    QCOMPARE(markers.rowCount(), 0);
    QCOMPARE(tracks.renameTrack(row, QStringLiteral("Bridge")), QStringLiteral("Bridge"));
    const auto renamed = folder + QStringLiteral("/Bridge.gpx");
    QCOMPARE(tracks.fileName(row), renamed);
    QCOMPARE(tracks.rowForFile(moved), -1);
    QCOMPARE(tracks.rowForFile(renamed), row);
    QVERIFY(tracks.moveTrack(renamed, QStringLiteral("Archive")));
    QCOMPARE(tracks.fileName(row), QStringLiteral("Archive/Bridge.gpx"));
    {
        Tracks reopened(root.path());
        QCOMPARE(reopened.folders(), (QStringList{"Archive", "Archive/Journeys", folder}));
        QCOMPARE(reopened.rowCount(), 2);
        QCOMPARE(reopened.folderSortMode(folder), Tracks::DurationAscending);
        const int reopenedRow = reopened.rowForFile(QStringLiteral("Archive/Bridge.gpx"));
        QVERIFY(reopenedRow >= 0);
        QVERIFY(!reopened.isShown(reopenedRow));
        QCOMPARE(reopened.appearance(reopenedRow), tracks.appearance(row));
        QCOMPARE(reopened.splitOptions(reopenedRow), tracks.splitOptions(row));
        MapMarkers restored(directory.filePath(QStringLiteral("markers.json")), nullptr, &reopened);
        QCOMPARE(restored.selectedWaypointCategories(reopened.fileName(reopenedRow)),
                 QStringList{QStringLiteral("Walks")});
    }

    const auto settings = root.filePath(QStringLiteral("selection.ini"));
    QVERIFY(QFile::rename(settings, settings + QStringLiteral(".saved")));
    QVERIFY(QDir().mkdir(settings));
    QVERIFY(!tracks.renameFolder(QStringLiteral("Archive"), QStringLiteral("Blocked")));
    QVERIFY(root.exists(QStringLiteral("Archive/Bridge.gpx")));
    QVERIFY(!root.exists(QStringLiteral("Blocked")));
    QCOMPARE(tracks.fileName(row), QStringLiteral("Archive/Bridge.gpx"));
    QVERIFY(tracks.folders().contains(folder));
    QCOMPARE(tracks.folderSortMode(folder), Tracks::DurationAscending);
    QVERIFY(!tracks.moveTrack(tracks.fileName(row), {}));
    QVERIFY(root.exists(QStringLiteral("Archive/Bridge.gpx")));
    QVERIFY(QDir().rmdir(settings));
    QVERIFY(QFile::rename(settings + QStringLiteral(".saved"), settings));
    QVERIFY(tracks.setShown(row, true));
    QCOMPARE(tracks.countInFolder(QStringLiteral("Archive")), 1);
    QSignalSpy visibility(&tracks, &Tracks::visibilityChanged);
    QSignalSpy removed(&tracks, &Tracks::trackRemoved);
    QVERIFY(tracks.removeFolder(QStringLiteral("Archive")));
    QCOMPARE(visibility.size(), 1);
    QCOMPARE(removed.size(), 1);
    QCOMPARE(removed.first().first().toString(), QStringLiteral("Archive/Bridge.gpx"));
    QVERIFY(!tracks.shownFiles().contains(QStringLiteral("Archive/Bridge.gpx")));
    QVERIFY(tracks.folders().isEmpty());
    QCOMPARE(tracks.rowCount(), 1);
    QVERIFY(!root.exists(QStringLiteral("Archive")));
    QVERIFY(root.exists(QStringLiteral("River.gpx")));
    QVERIFY(markers.selectedWaypointCategories(QStringLiteral("Archive/Bridge.gpx")).isEmpty());
    QVERIFY(!tracks.removeFolder({}));
    Tracks reopened(root.path());
    QCOMPARE(reopened.rowCount(), 1);
    QVERIFY(!reopened.shownFiles().contains(QStringLiteral("Archive/Bridge.gpx")));
}

void TrackLibraryChangeTest::reportsRemovedFolderWhenSelectionSaveFails()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.filePath(QStringLiteral("tracks")));
    const auto source = directory.filePath(QStringLiteral("River.gpx"));
    QVERIFY(writeFile(source, waypointGroupGpx));
    Tracks tracks(root.path());
    const auto settings = root.filePath(QStringLiteral("selection.ini"));
    QVERIFY(tracks.createFolder({}, QStringLiteral("Blocked")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source), QStringLiteral("Blocked")));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(source)));
    const auto sibling = QStringLiteral("River.gpx");
    QVERIFY(tracks.shownFiles().contains(sibling));
    QVERIFY(tracks.setShown(tracks.rowForFile(sibling), false));
    QVERIFY(tracks.shownFiles().contains(QStringLiteral("Blocked/River.gpx")));
    QVERIFY(QFileInfo(settings).isFile());
    QVERIFY(QFile::rename(settings, settings + QStringLiteral(".saved")));
    QVERIFY(QDir().mkdir(settings));
    {
        QSignalSpy failedRemoved(&tracks, &Tracks::trackRemoved);
        QSignalSpy failedVisibility(&tracks, &Tracks::visibilityChanged);
        QSignalSpy failedFolders(&tracks, &Tracks::foldersChanged);
        QVERIFY(!tracks.removeFolder(QStringLiteral("Blocked")));
        QVERIFY(!tracks.error().isEmpty());
        QCOMPARE(failedRemoved.size(), 1);
        QCOMPARE(failedRemoved.first().first().toString(), QStringLiteral("Blocked/River.gpx"));
        QCOMPARE(failedVisibility.size(), 1);
        QCOMPARE(failedFolders.size(), 1);
        QVERIFY(!root.exists(QStringLiteral("Blocked")));
        QCOMPARE(tracks.rowForFile(QStringLiteral("Blocked/River.gpx")), -1);
    }
    QVERIFY(root.exists(sibling));
    QVERIFY(tracks.rowForFile(sibling) >= 0);
    QVERIFY(!tracks.shownFiles().contains(sibling));
    QVERIFY(QDir().rmdir(settings));
    QVERIFY(QFile::rename(settings + QStringLiteral(".saved"), settings));
}

void TrackLibraryChangeTest::retainsFolderFailureAcrossErrorCallbacks()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.filePath("tracks"));
    Tracks tracks(root.path());
    QVERIFY(tracks.createFolder({}, "Old"));
    QVERIFY(tracks.setFolderSortMode("Old", Tracks::NameDescending));
    const auto settings = root.filePath("selection.ini");
    QVERIFY(QFile::rename(settings, settings + ".saved"));
    QVERIFY(QDir().mkdir(settings));
    bool cleared = false;
    QObject::connect(&tracks, &Tracks::errorChanged, &tracks, [&] {
        if (!tracks.error().isEmpty())
            cleared = tracks.createFolder({}, "Unrelated");
    });
    QVERIFY(!tracks.removeFolder("Old"));
    QVERIFY(cleared);
    QVERIFY(tracks.error().isEmpty());
    QVERIFY(!root.exists("Old"));
    QVERIFY(QDir().rmdir(settings));
    QVERIFY(QFile::rename(settings + ".saved", settings));

    QPointer<Tracks> failed = new Tracks(root.path());
    QVERIFY(failed->createFolder({}, "Failed"));
    QVERIFY(QFile::rename(settings, settings + ".saved"));
    QVERIFY(QDir().mkdir(settings));
    QObject::connect(failed.data(), &Tracks::errorChanged, [&] { delete failed.data(); });
    QVERIFY(!failed->removeFolder("Failed"));
    QVERIFY(failed.isNull());
    QVERIFY(!root.exists("Failed"));

    QVERIFY(QDir().rmdir(settings));
    QVERIFY(QFile::rename(settings + ".saved", settings));
    QPointer<Tracks> succeeded = new Tracks(root.path());
    QVERIFY(succeeded->createFolder({}, "Succeeded"));
    QVERIFY(!succeeded->createFolder({}, "Succeeded"));
    QVERIFY(!succeeded->error().isEmpty());
    QObject::connect(succeeded.data(), &Tracks::errorChanged, [&] { delete succeeded.data(); });
    QVERIFY(succeeded->removeFolder("Succeeded"));
    QVERIFY(succeeded.isNull());
    QVERIFY(!root.exists("Succeeded"));
}

void MapViewTest::summarizesTrackFolders()
{
    using MapDownloadFixtures::writeFile;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto recorded = directory.filePath("Recorded.gpx");
    const auto waypoint = directory.filePath("Waypoint.gpx");
    QVERIFY(writeFile(recorded, R"(<gpx><trk><trkseg>
        <trkpt lat="56" lon="24"><ele>100</ele><time>2024-06-02T12:00:00Z</time></trkpt>
        <trkpt lat="56" lon="24.003"><ele>115</ele></trkpt>
        <trkpt lat="56" lon="24.006"><ele>130</ele></trkpt>
        <trkpt lat="56" lon="24.01"><ele>150</ele><time>2024-06-02T13:02:03.6Z</time></trkpt>
        </trkseg></trk></gpx>)"));
    QVERIFY(writeFile(waypoint, R"(<gpx><wpt lat="56" lon="24"/></gpx>)"));

    Tracks tracks(directory.filePath("tracks"));
    QVERIFY(tracks.createFolder({}, "Trips"));
    QVERIFY(tracks.createFolder("Trips", "Spring"));
    QVERIFY(tracks.createFolder({}, "Archive"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(recorded), "Trips/Spring"));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(waypoint)));
    QVERIFY(tracks.setShownFiles({}));
    TrackList list;
    list.setTracks(&tracks);
    QCOMPARE(list.statistics().value("count").toInt(), 2);
    QCOMPARE(list.statistics().value("fileSize").toLongLong(), QFileInfo(recorded).size() + QFileInfo(waypoint).size());

    list.setFolder("Trips");
    QCOMPARE(list.rowCount(), 0);
    const auto summary = list.statistics();
    QCOMPARE(summary.value("count").toInt(), 1);
    const auto distance = summary.value("distance").toDouble();
    QVERIFY(distance > 600 && distance < 650);
    QCOMPARE(summary.value("uphill").toDouble(), 50.0);
    QCOMPARE(summary.value("downhill").toDouble(), 0.0);
    QCOMPARE(summary.value("duration").toLongLong(), 3724);
    QCOMPARE(summary.value("fileSize").toLongLong(), QFileInfo(recorded).size());
    QCOMPARE(UnitFormatter::digitalDuration(3724), QStringLiteral("1:02:04"));
    QCOMPARE(UnitFormatter::digitalDuration(4), QStringLiteral("0:04"));

    QSignalSpy changed(&list, &TrackList::statisticsChanged);
    QVERIFY(tracks.moveTrack("Trips/Spring/Recorded.gpx", "Archive"));
    QVERIFY(!changed.isEmpty());
    QVERIFY(list.statistics().isEmpty());
    list.setFolder("Archive");
    QCOMPARE(list.statistics(), summary);

    list.setSearching(true);
    QVERIFY(list.statistics().isEmpty());
    list.setSmartFolder("Outdoors");
    list.setCriteria({{"name", "Recorded"}});
    list.setOrganization({{"type", "ACTIVITY"}});
    QCOMPARE(list.statistics(), summary);
    list.setGroup("-");
    QCOMPARE(list.statistics(), summary);
    list.setCriteria({{"visible", true}});
    QVERIFY(list.statistics().isEmpty());
    QVERIFY(tracks.setShown(tracks.rowForFile("Archive/Recorded.gpx"), true));
    QCOMPARE(list.statistics(), summary);
}

static void importExportCandidates(const QTemporaryDir &directory, Favorites &favorites, Tracks &tracks)
{
    QVERIFY(favorites.add("Old bridge", "Walks", {24.15, 56.93}));
    QVERIFY(tracks.smartFolders()->save({}, "Walks", {{"name", "River"}}));
    QVERIFY(tracks.createFolder({}, "Walks"));
    QVERIFY(tracks.createFolder("Walks", "Spring"));
    QVERIFY(tracks.createFolder({}, "Walks archive"));
    const auto source = QUrl::fromLocalFile(directory.filePath("River.gpx"));
    QVERIFY(MapDownloadFixtures::writeFile(source.toLocalFile(), waypointGroupGpx));
    QVERIFY(tracks.importGpx(source));
    QVERIFY(tracks.importGpx(source, "Walks/Spring"));
    QVERIFY(tracks.importGpx(source, "Walks archive"));
}

void MapViewTest::exportsSelectedTracks()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    PlaceBackup backup(favorites, tracks);
    importExportCandidates(directory, favorites, tracks);
    if (QTest::currentTestFailed())
        return;
    const QString nested = QStringLiteral("Walks/Spring/River.gpx");
    QCOMPARE(tracks.filesInFolders({}), QStringList{});
    const QStringList allFiles{
        QStringLiteral("River.gpx"),
        nested,
        QStringLiteral("Walks archive/River.gpx")
    };
    QCOMPARE(tracks.filesInFolders({QString()}), allFiles);
    QCOMPARE(tracks.countInFolder(QString()), 3);
    QCOMPARE(tracks.filesInFolders({"Walks", "Walks/Spring"}), QStringList{nested});
    QCOMPARE(tracks.filesInFolders({"Walks archive", "Walks", "Walks"}),
             (QStringList{nested, "Walks archive/River.gpx"}));
    QCOMPARE(tracks.filesInFolders({"Walks/Spring", QString()}), allFiles);
    QVERIFY(tracks.filesInFolders({"Walk", "Walks/Spr", "River.gpx"}).isEmpty());
    QVERIFY(tracks.setAppearance(tracks.rowForFile(nested), "#80665544", "12"));
    QVERIFY(tracks.setShownFiles({"Walks archive/River.gpx"}));
    QVERIFY(!tracks.showFiles({nested, "Missing.gpx"}));
    QCOMPARE(tracks.shownFiles(), QStringList{"Walks archive/River.gpx"});
    QVERIFY(tracks.showFiles({nested, nested}));
    QCOMPARE(tracks.shownFiles(), (QStringList{nested, "Walks archive/River.gpx"}));

    TrackList list;
    list.setTracks(&tracks);
    list.setSearching(true);
    list.setOrganization({{"type", "ACTIVITY"}});
    QCOMPARE(list.groups().size(), 1);
    const auto key = list.groups().first().toMap().value("key").toString();
    QCOMPARE(list.filesInGroups({key, key}), list.fileNames());
    QVERIFY(list.filesInGroups({"missing group"}).isEmpty());

    const auto target = QUrl::fromLocalFile(directory.filePath("selected.osf"));
    QVERIFY(!backup.exportTracks({}, target));
    QVERIFY(!QFile::exists(target.toLocalFile()));
    QVERIFY2(backup.exportTracks({"River.gpx", nested, nested}, target), qPrintable(backup.error()));
    QVERIFY(!backup.exportTracks({nested, "Missing.gpx"}, target));
    Favorites restoredFavorites(directory.filePath("restored/favorites.gpx"));
    Tracks restoredTracks(directory.filePath("restored/tracks"));
    PlaceBackup restored(restoredFavorites, restoredTracks);
    QVERIFY2(restored.importArchive(target), qPrintable(restored.error()));
    QCOMPARE(restoredFavorites.rowCount(), 0);
    QVERIFY(restoredTracks.smartFolders()->names().isEmpty());
    QCOMPARE(restoredTracks.rowCount(), 2);
    QVERIFY(restoredTracks.rowForFile("River.gpx") >= 0);
    QVERIFY(restoredTracks.rowForFile("Walks archive/River.gpx") < 0);
    const int nestedRow = restoredTracks.rowForFile(nested);
    QVERIFY(nestedRow >= 0);
    QCOMPARE(restoredTracks.appearance(nestedRow), tracks.appearance(tracks.rowForFile(nested)));
    QFile original(directory.filePath("tracks/" + nested));
    QFile copy(directory.filePath("restored/tracks/" + nested));
    QVERIFY(original.open(QIODevice::ReadOnly));
    QVERIFY(copy.open(QIODevice::ReadOnly));
    QCOMPARE(copy.readAll(), original.readAll());
    QVERIFY(!backup.exportTracks({nested}, QUrl::fromLocalFile(directory.path())));
    QVERIFY(!backup.error().isEmpty());
}

void MapViewTest::resolvesTrackMoveConflicts()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.filePath("tracks"));
    Tracks tracks(root.path());
    QVERIFY(tracks.createFolder({}, "Archive"));
    const auto source = QUrl::fromLocalFile(directory.filePath("River.gpx"));
    QVERIFY(writeFile(source.toLocalFile(), waypointGroupGpx));
    for (const auto &folder : QStringList{{}, "Archive"})
        QVERIFY(tracks.importGpx(source, folder));
    QVERIFY(tracks.importGpx(source, "Archive"));
    QVERIFY(!tracks.hasMoveConflict("River.gpx", {}));
    QVERIFY(tracks.hasMoveConflict("River.gpx", "Archive"));
    QVERIFY(!tracks.moveTrack("River.gpx", "Archive"));
    QVERIFY2(tracks.moveTrack("River.gpx", "Archive", Tracks::DuplicateTrack), qPrintable(tracks.error()));
    QVERIFY(root.exists("Archive/River (3).gpx"));
    QVERIFY(!root.exists("River.gpx"));

    QVERIFY(tracks.importGpx(source));
    const int row = tracks.rowForFile("River.gpx");
    QVERIFY(tracks.setAppearance(row, "#ff123456", "12"));
    QVERIFY(tracks.setShown(row, false));
    QByteArray replacement = waypointGroupGpx;
    replacement.replace("Walks", "Hikes");
    const auto destination = root.filePath("Archive/River.gpx");
    QVERIFY(writeFile(destination, replacement));
    const auto settings = root.filePath("selection.ini");
    QVERIFY(QFile::rename(settings, settings + ".saved"));
    QVERIFY(QDir().mkdir(settings));
    QVERIFY(!tracks.moveTrack("River.gpx", "Archive", Tracks::ReplaceTrack));
    QCOMPARE(tracks.rowForFile("River.gpx"), row);
    QCOMPARE(tracks.rowForFile("Archive/River.gpx"), 1);
    QVERIFY(root.exists("River.gpx"));
    QFile destinationFile(destination);
    QVERIFY(destinationFile.open(QIODevice::ReadOnly));
    QCOMPARE(destinationFile.readAll(), replacement);
    destinationFile.close();
    QVERIFY(QDir().rmdir(settings));
    QVERIFY(QFile::rename(settings + ".saved", settings));

    QSignalSpy removed(&tracks, &Tracks::trackRemoved);
    QSignalSpy relocated(&tracks, &Tracks::tracksRelocated);
    int beforeRemoval = -1;
    int afterRemoval = -1;
    connect(&tracks, &Tracks::rowsAboutToBeRemoved, &tracks, [&] {
        beforeRemoval = tracks.rowForFile("Archive/River.gpx");
    });
    connect(&tracks, &Tracks::rowsRemoved, &tracks, [&] {
        afterRemoval = tracks.rowForFile("Archive/River.gpx");
    });
    QVERIFY2(tracks.moveTrack("River.gpx", "Archive", Tracks::ReplaceTrack), qPrintable(tracks.error()));
    QCOMPARE(beforeRemoval, 1);
    QCOMPARE(afterRemoval, 2);
    QCOMPARE(removed.size(), 1);
    QCOMPARE(removed.first().first().toString(), QStringLiteral("Archive/River.gpx"));
    QCOMPARE(relocated.size(), 1);
    QCOMPARE(tracks.rowForFile("River.gpx"), -1);
    QCOMPARE(tracks.rowCount(), 3);
    Tracks reopened(root.path());
    const int moved = reopened.rowForFile("Archive/River.gpx");
    QVERIFY(moved >= 0);
    QVERIFY(!reopened.isShown(moved));
    QCOMPARE(reopened.appearance(moved), tracks.appearance(tracks.rowForFile("Archive/River.gpx")));
    QVERIFY(!reopened.removeTrackFile("Missing.gpx"));
    QCOMPARE(reopened.rowCount(), 3);
}
