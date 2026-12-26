#include <OsmAndCore/QtExtensions.h>

#include "TrackLibraryChangeTest.h"
#include "backup/PlaceBackup.h"
#include "fixtures/MapDownloadFixtures.h"
#include "fixtures/WaypointGroup.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "places/Favorites.h"
#include "tracks/Tracks.h"
#include "tracks/library/TrackLibraryPublication.h"

#include <QAbstractItemModelTester>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJSValue>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QtTest>
#include <sys/stat.h>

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

void TrackLibraryChangeTest::exportPicker()
{
    using namespace MapViewTestSupport;
    QFETCH(QString, action);
    Library library;
    auto &tracks = library.tracks;
    QVERIFY(tracks.importGpx(library.source("Source.gpx")));
    QVERIFY(tracks.importGpx(library.source("Keep.gpx")));
    Favorites favorites(library.directory.filePath("favorites.gpx"));
    PlaceBackup backup(favorites, tracks);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{"width", 390}, {"height", 720},
                                          {"placeBackup", QVariant::fromValue(&backup)},
                                          {"tracks", QVariant::fromValue(&tracks)}});
    QVERIFY(window);
    auto *open = window->findChild<QObject *>("tracksAction");
    QVERIFY(open && QMetaObject::invokeMethod(open, "trigger"));
    waitForLayers(window);
    auto *picker = window->findChild<QObject *>("exportTrackPicker");
    auto *message = sceneItem(window->contentItem(), "tracksError");
    QVERIFY(picker && message);
    auto *page = sceneItem(window->contentItem(), "tracksPage");
    QVERIFY(page);
    const auto source = tracks.rowForFile("Source.gpx");
    const auto identity = tracks.entryIdentity(source);
    QVERIFY(!identity.isEmpty());
    auto *archive = window->findChild<QObject *>("exportSelectedTracksPicker");
    QVERIFY(archive);
    const auto empty = PlaceBackup::tr("Select tracks to export.");
    const auto badFile = PlaceBackup::tr("Choose a local .osf backup file.");
    const auto archiveFailure = [&](bool noFiles) {
        const QStringList files = noFiles ? QStringList{} : QStringList{"Keep.gpx"};
        QVERIFY(archive->setProperty("sourceFiles", files));
        QVERIFY(archive->setProperty("selectedFile", QUrl::fromLocalFile(library.directory.filePath("wrong.gpx"))));
        QSignalSpy results(&backup, &PlaceBackup::resultChanged);
        QVERIFY(QMetaObject::invokeMethod(archive, "accepted"));
        QCOMPARE(results.size(), 1);
        QCOMPARE(backup.error(), noFiles ? empty : badFile);
        QCOMPARE(page->property("selectionError").toString(), backup.error());
        QCOMPARE(message->property("text").toString(), backup.error());
    };
    const auto selectSource = [&] {
        QVERIFY(QMetaObject::invokeMethod(picker, "selectSource", Q_ARG(QString, QStringLiteral("Source.gpx"))));
        const auto request = picker->property("request").value<QJSValue>();
        QVERIFY(request.isObject());
        QCOMPARE(request.property("identity").toString(), identity);
    };
    const auto accept = [&](const QString &path) {
        const auto url = QUrl::fromLocalFile(path);
        QVERIFY(picker->setProperty("selectedFile", url));
        QCOMPARE(picker->property("selectedFile").toUrl(), url);
        QVERIFY(QMetaObject::invokeMethod(picker, "accepted"));
    };
    const auto copy = library.directory.filePath("copy.gpx");
    const auto collision = QDir(library.root).filePath("Keep.gpx");
    const auto refused = Tracks::tr("Choose a different file for the exported track.");
    const auto invalid = Tracks::tr("Choose a valid track interval.");
    if (action.startsWith("newer-") || action.startsWith("cancel") || action == "same-text") {
        // Simulate overlapping completions without assuming a modal picker allows it.
        archiveFailure(true);
        selectSource();
        if (action != "cancel")
            archiveFailure(action == "same-text");
        const auto expected = action == "cancel" || action == "same-text" ? empty : badFile;
        if (action.startsWith("cancel")) {
            QVERIFY(!tracks.setSplitOptions(source, "invalid", -1));
            QSignalSpy changes(&tracks, &Tracks::errorChanged);
            QVERIFY(QMetaObject::invokeMethod(picker, "rejected"));
            // A late acceptance without another source selection must be inert.
            accept(copy);
            QCOMPARE(changes.size(), 0);
            QCOMPARE(tracks.error(), invalid);
            QVERIFY(!QFileInfo::exists(copy));
        } else if (action == "newer-removed") {
            QVERIFY(tracks.removeTrack(source));
            QCOMPARE(tracks.rowForIdentity(identity), -1);
            accept(copy);
            QVERIFY(!QFileInfo::exists(copy));
            QCOMPARE(tracks.error(), Tracks::tr("The saved GPX track is no longer available."));
        } else if (action == "newer-success") {
            accept(copy);
            QFile saved(copy);
            QVERIFY(saved.open(QIODevice::ReadOnly));
            QCOMPARE(saved.readAll(), waypointGroupGpx);
            QVERIFY(tracks.error().isEmpty());
        } else {
            accept(collision);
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
        return;
    }
    selectSource();
    if (action == "later-operation" || action == "nested-error") {
        QObject context;
        QString firstError;
        connect(&tracks, &Tracks::errorChanged, &context, [&] {
            if (!firstError.isEmpty())
                return;
            firstError = tracks.error();
            if (action == "nested-error")
                QVERIFY(!tracks.setSplitOptions(source, "invalid", -1));
        });
        accept(collision);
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
        return;
    }
    if (action == "renamed") {
        QCOMPARE(tracks.renameTrack(source, "Moved"), QStringLiteral("Moved"));
        QCOMPARE(tracks.fileName(tracks.rowForIdentity(identity)), QStringLiteral("Moved.gpx"));
    } else if (action == "replaced" || action == "removed") {
        if (action == "replaced") {
            const auto path = QDir(library.root).filePath("Source.gpx");
            QVERIFY(MapDownloadFixtures::writeFile(path, R"(<gpx version="1.1"><wpt lat="3" lon="4"/></gpx>)"));
            tracks.refreshDownloadedTrack(QUrl::fromLocalFile(path));
            QVERIFY(tracks.rowForFile("Source.gpx") >= 0);
        } else {
            QVERIFY(tracks.removeTrack(source));
        }
        QCOMPARE(tracks.rowForIdentity(identity), -1);
        accept(copy);
        QVERIFY(!QFileInfo::exists(copy));
        QTRY_VERIFY(message->isVisible());
        QCOMPARE(message->property("text").toString(), Tracks::tr("The saved GPX track is no longer available."));
        return;
    } else {
        const auto missing = library.directory.filePath("missing.gpx");
        const auto alias = library.directory.filePath("alias.gpx");
        QVERIFY(QFile::link(missing, alias));
        for (const auto &path : {collision, alias}) {
            if (action == "selection-error")
                archiveFailure(true);
            selectSource();
            accept(path);
            QTRY_VERIFY(message->isVisible());
            QCOMPARE(message->property("text").toString(), refused);
        }
        QVERIFY(!QFileInfo::exists(missing));
        selectSource();
    }
    accept(copy);
    QVERIFY(QFileInfo::exists(copy));
    QFile saved(copy);
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QCOMPARE(saved.readAll(), waypointGroupGpx);
    QVERIFY(page->property("selectionError").toString().isEmpty());
    QTRY_VERIFY(!message->isVisible());
}
