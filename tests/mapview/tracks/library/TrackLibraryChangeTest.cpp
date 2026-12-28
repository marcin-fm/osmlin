#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/GpxDocument.h>

#include "TrackLibraryChangeTest.h"
#include "backup/PlaceBackup.h"
#include "fixtures/MapDownloadFixtures.h"
#include "fixtures/WaypointGroup.h"
#include "location/MapLocation.h"
#include "map/MapView.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "tracks/library/TrackLibraryPublication.h"

#include <QAbstractItemModelTester>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJSValue>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStorageInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>
#include <sys/stat.h>
#include <utility>

namespace {
struct Library {
    QTemporaryDir directory;
    QString root = directory.filePath("tracks");
    Tracks tracks{root};
    QAbstractItemModelTester tester{&tracks, QAbstractItemModelTester::FailureReportingMode::QtTest};

    QUrl source(const QString &name)
    {
        const auto path = directory.filePath(name);
        if (!MapDownloadFixtures::writeFile(path, MapViewTestSupport::waypointGroupGpx))
            return {};
        return QUrl::fromLocalFile(path);
    }
};
}

void TrackLibraryChangeTest::exportProtectsInsertingTrack()
{
    Library library;
    auto &tracks = library.tracks;
    QVERIFY(tracks.importGpx(library.source("Source.gpx")));
    const auto path = library.directory.filePath("Trip.gpx");
    const QByteArray contents = R"(<gpx version="1.1"><wpt lat="3" lon="4"/></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(path, contents));
    const auto target = QUrl::fromLocalFile(QDir(library.root).filePath("Trip.gpx"));
    QObject context;
    int calls = 0;
    const auto checkExport = [&] {
        ++calls;
        QVERIFY(!tracks.exportGpx("Source.gpx", target));
        QVERIFY(!tracks.exportBackupGpx("Source.gpx", target));
        QFile saved(target.toLocalFile());
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(saved.readAll(), contents);
    };
    connect(&tracks, &Tracks::rowsAboutToBeInserted, &context, checkExport);
    connect(&tracks, &Tracks::rowsInserted, &context, checkExport);
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(path)));
    checkExport();
    QCOMPARE(calls, 3);
}

void TrackLibraryChangeTest::exportResolvesManagedDirectoryAlias()
{
    Library library;
    auto &tracks = library.tracks;
    QVERIFY(tracks.importGpx(library.source("Source.gpx")));
    const auto path = library.directory.filePath("Trip.gpx");
    const QByteArray contents = R"(<gpx version="1.1"><wpt lat="3" lon="4"/></gpx>)";
    QVERIFY(MapDownloadFixtures::writeFile(path, contents));
    QVERIFY(tracks.importGpx(QUrl::fromLocalFile(path)));
    const auto alias = library.directory.filePath("alias");
    QVERIFY(QFile::link(library.root, alias));
    QVERIFY(!tracks.exportGpx("Source.gpx", QUrl::fromLocalFile(alias + "/Trip.gpx")));
    QFile existing(QDir(library.root).filePath("Trip.gpx"));
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), contents);
    QVERIFY(tracks.exportGpx("Source.gpx", QUrl::fromLocalFile(alias + "/New.gpx")));
    QVERIFY(Tracks::canImportGpx(QDir(library.root).filePath("New.gpx")));
    QFile copy(QDir(library.root).filePath("New.gpx"));
    QVERIFY(copy.open(QIODevice::ReadOnly));
    QCOMPARE(copy.readAll(), MapViewTestSupport::waypointGroupGpx);
    QCOMPARE(tracks.rowForFile("New.gpx"), -1);
    Tracks reopened(library.root);
    QVERIFY(reopened.rowForFile("New.gpx") >= 0);
}

void TrackLibraryChangeTest::exportRespectsMissingIndexedFile()
{
    Library library;
    auto &tracks = library.tracks;
    QVERIFY(tracks.importGpx(library.source("Source.gpx")));
    QVERIFY(tracks.importGpx(library.source("Trip.gpx")));
    const auto target = QUrl::fromLocalFile(QDir(library.root).filePath("Trip.gpx"));
    // A missing file can still have an owner in the live model.
    QVERIFY(QFile::remove(target.toLocalFile()));
    QVERIFY(tracks.rowForFile("Trip.gpx") >= 0);
    QVERIFY(!tracks.exportGpx("Source.gpx", target));
    QVERIFY(!tracks.exportBackupGpx("Source.gpx", target));
    QVERIFY(!QFileInfo::exists(target.toLocalFile()));
}

void TrackLibraryChangeTest::exportRejectsSourceLink()
{
    Library library;
    auto &tracks = library.tracks;
    QVERIFY(tracks.importGpx(library.source("Source.gpx")));
    const auto managedLink = library.directory.filePath("managed.gpx");
    QVERIFY(QFile::link(library.directory.filePath("tracks/Source.gpx"), managedLink));
    QVERIFY(!tracks.exportGpx("Source.gpx", QUrl::fromLocalFile(managedLink)));
    QVERIFY(!tracks.error().isEmpty());
    QVERIFY(QFileInfo(managedLink).isSymLink());
    QFile original(managedLink);
    QVERIFY(original.open(QIODevice::ReadOnly));
    QCOMPARE(original.readAll(), MapViewTestSupport::waypointGroupGpx);
}

void TrackLibraryChangeTest::exportRejectsDanglingLink()
{
    Library library;
    auto &tracks = library.tracks;
    QVERIFY(tracks.importGpx(library.source("Source.gpx")));
    const auto missing = library.directory.filePath("missing.gpx");
    const auto dangling = library.directory.filePath("dangling.gpx");
    QVERIFY(QFile::link(missing, dangling));
    QVERIFY(!tracks.exportGpx("Source.gpx", QUrl::fromLocalFile(dangling)));
    QVERIFY(!QFileInfo::exists(missing));
    QVERIFY(QFileInfo(dangling).isSymLink());
}

void TrackLibraryChangeTest::exportToExternalFile_data()
{
    QTest::addColumn<QString>("action");
    for (const auto *name : {"create", "overwrite", "through-link"})
        QTest::newRow(name) << QString::fromLatin1(name);
}

void TrackLibraryChangeTest::exportToExternalFile()
{
    QFETCH(QString, action);
    Library library;
    auto &tracks = library.tracks;
    QVERIFY(tracks.importGpx(library.source("Source.gpx")));
    const auto outside = library.directory.filePath("outside.gpx");
    const auto externalLink = library.directory.filePath("tracks/external.gpx");
    if (action == "through-link") {
        QVERIFY(MapDownloadFixtures::writeFile(outside, "old"));
        QVERIFY(QFile::link(outside, externalLink));
        QVERIFY(tracks.exportGpx("Source.gpx", QUrl::fromLocalFile(externalLink)));
        QVERIFY(QFileInfo(externalLink).isSymLink());
        QCOMPARE(QFileInfo(externalLink).canonicalFilePath(), QFileInfo(outside).canonicalFilePath());
    } else {
        if (action == "overwrite")
            QVERIFY(MapDownloadFixtures::writeFile(outside, "old again"));
        else
            QVERIFY(!QFileInfo::exists(outside));
        QVERIFY(tracks.exportGpx("Source.gpx", QUrl::fromLocalFile(outside)));
    }
    QFile file(outside);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), MapViewTestSupport::waypointGroupGpx);
    QVERIFY(Tracks::canImportGpx(outside));
}

void TrackLibraryChangeTest::newExportPreservesLateArrival()
{
    Library library;
    QVERIFY(QDir().mkpath(library.root));
    const QDir root(library.root);
    const auto target = root.filePath("New.gpx");
    const auto entries = [&] { return root.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot); };
    const auto mode = QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup;
    const auto write = [&](const QString &path) {
        return MapDownloadFixtures::writeFile(path, "export") && QFile::setPermissions(path, mode);
    };
    bool collided = false;
    QVERIFY(!TrackLibraryPublication::publishNewExport(target, [&](const QString &path) {
        collided = write(path) && MapDownloadFixtures::writeFile(target, "arrival");
        return collided;
    }));
    QVERIFY(collided);
    QCOMPARE(entries(), QStringList{"New.gpx"});
    QFile file(target);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("arrival"));
    file.close();
    QVERIFY(file.remove());
}

void TrackLibraryChangeTest::failedExportRemovesPartialFile()
{
    Library library;
    QVERIFY(QDir().mkpath(library.root));
    const QDir root(library.root);
    const auto target = root.filePath("New.gpx");
    const auto entries = [&] { return root.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot); };
    bool partial = false;
    QVERIFY(!TrackLibraryPublication::publishNewExport(target, [&](const QString &path) {
        partial = MapDownloadFixtures::writeFile(path, "export")
            && QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup);
        return false;
    }));
    QVERIFY(partial);
    QVERIFY(entries().isEmpty());
}

void TrackLibraryChangeTest::newExportPreservesPermissions()
{
    Library library;
    QVERIFY(QDir().mkpath(library.root));
    const QDir root(library.root);
    const auto target = root.filePath("New.gpx");
    const auto entries = [&] { return root.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot); };
    const auto mode = QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup;
    const auto write = [&](const QString &path) {
        return MapDownloadFixtures::writeFile(path, "export") && QFile::setPermissions(path, mode);
    };
    QFile file(target);
    QVERIFY(TrackLibraryPublication::publishNewExport(target, write));
    QCOMPARE(entries(), QStringList{"New.gpx"});
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("export"));
    struct stat status {};
    QCOMPARE(::fstat(file.handle(), &status), 0);
    QCOMPARE(int(status.st_mode & 0777), 0640);
    qInfo() << "New export filesystem:" << QStorageInfo(library.root).fileSystemType();
}

void TrackLibraryChangeTest::exportPicker_data()
{
    QTest::addColumn<QString>("action");
    for (const auto *name : {"retry", "selection-error", "later-operation", "nested-error", "renamed", "replaced", "removed",
                             "newer-success", "newer-failure", "same-text", "newer-removed", "cancel", "cancel-newer"})
        QTest::newRow(name) << QString::fromLatin1(name);
}

namespace {
struct ExportPicker
{
    explicit ExportPicker(Library &input) : library(input) {}

    Library &library;
    Tracks &tracks = library.tracks;
    Favorites favorites{library.directory.filePath("favorites.gpx")};
    PlaceBackup backup{favorites, tracks};
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    QObject *picker = nullptr;
    QQuickItem *message = nullptr;
    QQuickItem *page = nullptr;
    QObject *archive = nullptr;
    int source = -1;
    QString identity;
    const QString empty = PlaceBackup::tr("Select tracks to export.");
    const QString badFile = PlaceBackup::tr("Choose a local .osf backup file.");

    const QString copy = library.directory.filePath("copy.gpx");
    const QString collision = QDir(library.root).filePath("Keep.gpx");
    const QString refused = Tracks::tr("Choose a different file for the exported track.");
    const QString invalid = Tracks::tr("Choose a valid track interval.");

    void open()
    {
        using namespace MapViewTestSupport;
        window = loadMainWindow(engine, {{"width", 390}, {"height", 720},
                                        {"placeBackup", QVariant::fromValue(&backup)},
                                        {"tracks", QVariant::fromValue(&tracks)}});
        QVERIFY(window);
        auto *open = window->findChild<QObject *>("tracksAction");
        QVERIFY(open && QMetaObject::invokeMethod(open, "trigger"));
        waitForLayers(window);
        picker = window->findChild<QObject *>("exportTrackPicker");
        message = sceneItem(window->contentItem(), "tracksError");
        QVERIFY(picker && message);
        page = sceneItem(window->contentItem(), "tracksPage");
        QVERIFY(page);
        source = tracks.rowForFile("Source.gpx");
        identity = tracks.entryIdentity(source);
        QVERIFY(!identity.isEmpty());
        archive = window->findChild<QObject *>("exportSelectedTracksPicker");
        QVERIFY(archive);
    }

    void archiveFailure(bool noFiles)
    {
        const QStringList files = noFiles ? QStringList{} : QStringList{"Keep.gpx"};
        QVERIFY(archive->setProperty("sourceFiles", files));
        QVERIFY(archive->setProperty("selectedFile", QUrl::fromLocalFile(library.directory.filePath("wrong.gpx"))));
        QSignalSpy results(&backup, &PlaceBackup::resultChanged);
        QVERIFY(QMetaObject::invokeMethod(archive, "accepted"));
        QCOMPARE(results.size(), 1);
        QCOMPARE(backup.error(), noFiles ? empty : badFile);
        QCOMPARE(page->property("selectionError").toString(), backup.error());
        QCOMPARE(message->property("text").toString(), backup.error());
    }

    void selectSource()
    {
        QVERIFY(QMetaObject::invokeMethod(picker, "selectSource", Q_ARG(QString, QStringLiteral("Source.gpx"))));
        const auto request = picker->property("request").value<QJSValue>();
        QVERIFY(request.isObject());
        QCOMPARE(request.property("identity").toString(), identity);
    }

    void accept(const QString &path)
    {
        const auto url = QUrl::fromLocalFile(path);
        QVERIFY(picker->setProperty("selectedFile", url));
        QCOMPARE(picker->property("selectedFile").toUrl(), url);
        QVERIFY(QMetaObject::invokeMethod(picker, "accepted"));
    }

    void verifyArchivePrecedence(const QString &action)
    {
        // Simulate overlapping completions without assuming a modal picker allows it.
        archiveFailure(true);
        if (QTest::currentTestFailed())
            return;
        selectSource();
        if (QTest::currentTestFailed())
            return;
        if (action != "cancel") {
            archiveFailure(action == "same-text");
            if (QTest::currentTestFailed())
                return;
        }
        const auto expected = action == "cancel" || action == "same-text" ? empty : badFile;
        if (action.startsWith("cancel")) {
            QVERIFY(!tracks.setSplitOptions(source, "invalid", -1));
            QSignalSpy changes(&tracks, &Tracks::errorChanged);
            QVERIFY(QMetaObject::invokeMethod(picker, "rejected"));
            // A late acceptance without another source selection must be inert.
            accept(copy);
            if (QTest::currentTestFailed())
                return;
            QCOMPARE(changes.size(), 0);
            QCOMPARE(tracks.error(), invalid);
            QVERIFY(!QFileInfo::exists(copy));
        } else if (action == "newer-removed") {
            QVERIFY(tracks.removeTrack(source));
            QCOMPARE(tracks.rowForIdentity(identity), -1);
            accept(copy);
            if (QTest::currentTestFailed())
                return;
            QVERIFY(!QFileInfo::exists(copy));
            QCOMPARE(tracks.error(), Tracks::tr("The saved GPX track is no longer available."));
        } else if (action == "newer-success") {
            accept(copy);
            if (QTest::currentTestFailed())
                return;
            QFile saved(copy);
            QVERIFY(saved.open(QIODevice::ReadOnly));
            QCOMPARE(saved.readAll(), MapViewTestSupport::waypointGroupGpx);
            QVERIFY(tracks.error().isEmpty());
        } else {
            accept(collision);
            if (QTest::currentTestFailed())
                return;
            QCOMPARE(tracks.error(), refused);
        }
        QCOMPARE(page->property("selectionError").toString(), expected);
        QTRY_VERIFY(message->isVisible());
        QCOMPARE(message->property("text").toString(), expected);
        // Once the selection workflow clears its message, expose the live model result.
        auto *select = window->findChild<QObject *>("selectTracksAction");
        QVERIFY(select && QMetaObject::invokeMethod(select, "trigger"));
        QTRY_VERIFY(page->property("selecting").toBool());
        QVERIFY(page->property("selectionError").toString().isEmpty());
        QCOMPARE(message->property("text").toString(), tracks.error());
        QCOMPARE(message->isVisible(), !tracks.error().isEmpty());
    }

    void verifyOperationErrors(const QString &action)
    {
        QObject context;
        QString firstError;
        QObject::connect(&tracks, &Tracks::errorChanged, &context, [&] {
            if (!firstError.isEmpty())
                return;
            firstError = tracks.error();
            if (action == "nested-error")
                QVERIFY(!tracks.setSplitOptions(source, "invalid", -1));
        });
        accept(collision);
        if (QTest::currentTestFailed())
            return;
        QCOMPARE(firstError, refused);
        QVERIFY(page->property("selectionError").toString().isEmpty());
        if (action == "later-operation") {
            QCOMPARE(message->property("text").toString(), refused);
            QVERIFY(tracks.importGpx(library.source("Another.gpx")));
            QVERIFY(tracks.error().isEmpty());
            QTRY_VERIFY(!message->isVisible());
            QVERIFY(!tracks.setSplitOptions(source, "invalid", -1));
        }
        QCOMPARE(tracks.error(), invalid);
        QTRY_VERIFY(message->isVisible());
        QCOMPARE(message->property("text").toString(), invalid);
    }
};
}

void TrackLibraryChangeTest::exportPicker()
{
    QFETCH(QString, action);
    Library library;
    QVERIFY(library.tracks.importGpx(library.source("Source.gpx")));
    QVERIFY(library.tracks.importGpx(library.source("Keep.gpx")));
    ExportPicker fixture{library};
    fixture.open();
    if (QTest::currentTestFailed())
        return;
    if (action.startsWith("newer-") || action.startsWith("cancel") || action == "same-text") {
        fixture.verifyArchivePrecedence(action);
        return;
    }
    fixture.selectSource();
    if (QTest::currentTestFailed())
        return;
    if (action == "later-operation" || action == "nested-error") {
        fixture.verifyOperationErrors(action);
        return;
    }
    const auto &copy = fixture.copy;
    const auto &collision = fixture.collision;
    const auto &refused = fixture.refused;
    if (action == "renamed") {
        QCOMPARE(fixture.tracks.renameTrack(fixture.source, "Moved"), QStringLiteral("Moved"));
        QCOMPARE(fixture.tracks.fileName(fixture.tracks.rowForIdentity(fixture.identity)), QStringLiteral("Moved.gpx"));
    } else if (action == "replaced" || action == "removed") {
        if (action == "replaced") {
            const auto path = QDir(fixture.library.root).filePath("Source.gpx");
            QVERIFY(MapDownloadFixtures::writeFile(path, R"(<gpx version="1.1"><wpt lat="3" lon="4"/></gpx>)"));
            fixture.tracks.refreshDownloadedTrack(QUrl::fromLocalFile(path));
            QVERIFY(fixture.tracks.rowForFile("Source.gpx") >= 0);
        } else {
            QVERIFY(fixture.tracks.removeTrack(fixture.source));
        }
        QCOMPARE(fixture.tracks.rowForIdentity(fixture.identity), -1);
        fixture.accept(copy);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(!QFileInfo::exists(copy));
        QTRY_VERIFY(fixture.message->isVisible());
        QCOMPARE(fixture.message->property("text").toString(), Tracks::tr("The saved GPX track is no longer available."));
        return;
    } else {
        const auto missing = fixture.library.directory.filePath("missing.gpx");
        const auto alias = fixture.library.directory.filePath("alias.gpx");
        QVERIFY(QFile::link(missing, alias));
        for (const auto &path : {collision, alias}) {
            if (action == "selection-error") {
                fixture.archiveFailure(true);
                if (QTest::currentTestFailed())
                    return;
            }
            fixture.selectSource();
            if (QTest::currentTestFailed())
                return;
            fixture.accept(path);
            if (QTest::currentTestFailed())
                return;
            QTRY_VERIFY(fixture.message->isVisible());
            QCOMPARE(fixture.message->property("text").toString(), refused);
        }
        QVERIFY(!QFileInfo::exists(missing));
        fixture.selectSource();
        if (QTest::currentTestFailed())
            return;
    }
    fixture.accept(copy);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QFileInfo::exists(copy));
    QFile saved(copy);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), MapViewTestSupport::waypointGroupGpx);
    QVERIFY(fixture.page->property("selectionError").toString().isEmpty());
    QTRY_VERIFY(!fixture.message->isVisible());
}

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
