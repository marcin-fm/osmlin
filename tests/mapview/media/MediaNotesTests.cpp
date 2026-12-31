#include "mapview/media/MediaNotesTest.h"
#include "mapview/media/MediaTestSupport.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "settings/ApplicationProfiles.h"
#include "settings/FirstSetup.h"
#include "plugins/BundledPlugins.h"
#include "places/Favorites.h"
#include "map/MapView.h"
#include "media/MediaCapture.h"
#include "media/MediaNotes.h"
#include "offline-maps/MapDownloads.h"
#include "storage/StorageLocation.h"

#include <QAudioDevice>
#include <QDir>
#include <QFile>
#include <QMediaDevices>
#include <QMediaPlayer>
#include <QPointingDevice>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QtTest>

#include <limits>

using namespace MapViewTestSupport;
using namespace MediaTestSupport;

void MediaNotesTest::preservesDerivedNotesAfterDisappearance()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto config = root.filePath("config");
    const auto data = root.filePath("data/osmlin");
    QVERIFY(QDir().mkdir(config, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
    QVERIFY(QDir().mkdir(root.filePath("data")));
    DesktopActivation owner(config);
    QCOMPARE(owner.startForSetup(false, false, {}, {}, {}), DesktopActivation::StartResult::Owner);
    FirstSetup transaction(owner, config);
    QCOMPARE(transaction.createDefaults(data, [](auto, auto) { return true; }, [](auto, int) { return true; }),
             FirstSetup::Result::Completed);
    QSettings settings(config + "/settings-v1.ini", QSettings::IniFormat);
    QVERIFY(!settings.contains("storage/media"));
    ApplicationProfiles profiles(settings);
    StorageLocation location(settings, data);
    const auto library = location.mediaPath();
    QCOMPARE(library, data + "/avnotes");
    const auto saved = library + "-saved";
    const auto confirmed = inspectRecoverySelection(library);
    const auto intact = [&](const QString &path) {
        return recoverySelectionUnchanged(confirmed, inspectRecoverySelection(path));
    };
    const auto favoritesPath = root.filePath("favorites.gpx");
    Favorites favorites(favoritesPath);
    MediaNotes notes(library, settings, profiles, intact);
    notes.setFavorites(&favorites);
    const auto first = root.filePath("first.jpg");
    const auto second = root.filePath("second.jpg");
    QVERIFY(writeFixture(first, "original note"));
    QVERIFY(writeFixture(second, "new note"));
    QVERIFY2(notes.importFile(QUrl::fromLocalFile(first)), qPrintable(notes.error()));
    QCOMPARE(notes.notes().size(), 1);
    QVERIFY(favorites.add("Synthetic", "Test", QPointF(1, 2)));
    QVERIFY(notes.attachToFavorite("first.jpg", 0, favorites.favoriteDetails(0)));
    const QUrl href("osmand://media/first.jpg");
    QVERIFY(favorites.hasMediaLink(href));
    const auto read = [](const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    const auto links = read(favoritesPath);
    QVERIFY(!links.isEmpty());
    const auto cached = notes.notes();
    QVERIFY(QDir().rename(library, saved));
    for (int replacement = 0; replacement < 3; ++replacement) {
        if (replacement == 1)
            QVERIFY(QFile::link(saved, library));
        if (replacement == 2) {
            QVERIFY(QFile::remove(library));
            QVERIFY(QDir().mkdir(library));
            QVERIFY(writeFixture(library + "/first.jpg", "unrelated"));
        }
        QVERIFY(notes.renameNote("first.jpg", "renamed").isEmpty());
        QVERIFY(!notes.removeNote("first.jpg"));
        QVERIFY(favorites.hasMediaLink(href));
        QCOMPARE(read(favoritesPath), links);
        if (replacement == 2)
            QCOMPARE(read(library + "/first.jpg"), QByteArray("unrelated"));
        QVERIFY(!notes.importFile(QUrl::fromLocalFile(second)));
        QVERIFY(!notes.error().isEmpty());
        notes.refresh();
        QCOMPARE(notes.notes(), cached);
        QCOMPARE(transaction.reopen(data), FirstSetup::Result::Recovery);
        QVERIFY(!QFileInfo::exists(library + "/second.jpg"));
        QVERIFY(!QFileInfo::exists(saved + "/second.jpg"));
        if (!replacement)
            QVERIFY(!QFileInfo::exists(library));
        QFile original(saved + "/first.jpg");
        QVERIFY(original.open(QIODevice::ReadOnly));
        QCOMPARE(original.readAll(), QByteArray("original note"));
    }
    QVERIFY(QFile::remove(library + "/first.jpg"));
    QVERIFY(QDir().rmdir(library));
    QVERIFY(QDir().rename(saved, library));
    QVERIFY2(notes.importFile(QUrl::fromLocalFile(second)), qPrintable(notes.error()));
    QCOMPARE(notes.notes().size(), 2);
    QFile added(library + "/second.jpg");
    QVERIFY(added.open(QIODevice::ReadOnly));
    QCOMPARE(added.readAll(), QByteArray("new note"));
    QCOMPARE(notes.renameNote("first.jpg", "renamed"), QString("renamed.jpg"));
    const QUrl renamed("osmand://media/renamed.jpg");
    QVERIFY(!favorites.hasMediaLink(href));
    QVERIFY(favorites.hasMediaLink(renamed));
    QVERIFY(Favorites(favoritesPath).hasMediaLink(renamed));
    QVERIFY(notes.removeNote("renamed.jpg"));
    QVERIFY(!favorites.hasMediaLink(renamed));
    QVERIFY(!Favorites(favoritesPath).hasMediaLink(renamed));
    QVERIFY(!QFileInfo::exists(library + "/renamed.jpg"));
}

struct MediaLibrarySample
{
    QTemporaryDir directory;
    QSettings settings{directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat};
    const QString library = directory.filePath(QStringLiteral("avnotes"));
    ApplicationProfiles profiles{settings};
    Favorites favorites{directory.filePath(QStringLiteral("favorites.gpx"))};
    MediaNotes notes{library, settings, profiles};
    QSignalSpy updates{&notes, &MediaNotes::notesChanged};
    const QString current = QStringLiteral("River Photo_2024-02-29_09-10-11_wAAAAAAA--_2.JPG");
    const QString legacy = QStringLiteral("Wind_@AAAAAAA--.1.3gp");
    const QString withoutLocation = QStringLiteral("Video_2026-03-09_13-00-00_1.mp4");
    const QString invalidDate = QStringLiteral("Photo_2026-02-29_13-00-00_wAAAAAAA--.jpg");
    const QDateTime fileTime{QDate(2030, 1, 2), QTime(3, 4, 5), QTimeZone::UTC};

    void importRecordings()
    {
        for (const auto &name : {current, legacy, withoutLocation, invalidDate}) {
            const auto source = directory.filePath(name);
            QVERIFY(writeFixture(source, "test fixture"));
            QVERIFY2(notes.importFile(QUrl::fromLocalFile(source)), qPrintable(notes.error()));
            QCOMPARE(QFileInfo(QDir(library).filePath(name)).size(), 12);
        }
        QCOMPARE(updates.size(), 4);
        QCOMPARE(notes.notes().size(), 4);
        for (const auto &name : {current, legacy, invalidDate}) {
            QFile target(QDir(library).filePath(name));
            QVERIFY(target.open(QIODevice::ReadOnly));
            QVERIFY(target.setFileTime(fileTime, QFileDevice::FileModificationTime));
        }
        notes.refresh();
    }
};

void MediaNotesTest::readsRecordingDates()
{
    MediaLibrarySample sample;
    QVERIFY(sample.directory.isValid());
    sample.notes.setFavorites(&sample.favorites);
    sample.importRecordings();
    if (QTest::currentTestFailed())
        return;
    auto &directory = sample.directory;
    auto &library = sample.library;
    auto &notes = sample.notes;
    auto &current = sample.current;
    auto &legacy = sample.legacy;
    auto &invalidDate = sample.invalidDate;
    auto &fileTime = sample.fileTime;
    const auto invalidMtime = QFileInfo(QDir(library).filePath(invalidDate)).lastModified();
    QVERIFY(invalidMtime.isValid());
    QCOMPARE(invalidMtime, fileTime);
    QCOMPARE(notes.details(invalidDate).value(QStringLiteral("created")).toDateTime(), invalidMtime);
    const auto legacyMtime = QFileInfo(QDir(library).filePath(legacy)).lastModified();
    QVERIFY(legacyMtime.isValid());
    QCOMPARE(legacyMtime, fileTime);
    QCOMPARE(notes.details(legacy).value(QStringLiteral("created")).toDateTime(), legacyMtime);
    const auto currentMtime = QFileInfo(QDir(library).filePath(current)).lastModified();
    QVERIFY(currentMtime.isValid());
    QCOMPARE(currentMtime, fileTime);
    const QDateTime recorded(QDate(2024, 2, 29), QTime(9, 10, 11));
    QVERIFY(recorded.isValid());
    QVERIFY(recorded != currentMtime);
    QCOMPARE(notes.details(current).value(QStringLiteral("created")).toDateTime(), recorded);
    const auto invalidTime = QStringLiteral("Photo_2024-02-29_24-00-00.jpg");
    const auto invalidTimeSource = directory.filePath(invalidTime);
    QVERIFY(writeFixture(invalidTimeSource, "test fixture"));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(invalidTimeSource)));
    {
        QFile target(QDir(library).filePath(invalidTime));
        QVERIFY(target.open(QIODevice::ReadOnly));
        QVERIFY(target.setFileTime(fileTime, QFileDevice::FileModificationTime));
    }
    notes.refresh();
    const auto invalidTimeMtime = QFileInfo(QDir(library).filePath(invalidTime)).lastModified();
    QCOMPARE(invalidTimeMtime, fileTime);
    QCOMPARE(notes.details(invalidTime).value(QStringLiteral("created")).toDateTime(), invalidTimeMtime);
    QVERIFY(notes.removeNote(invalidTime));
}

void MediaNotesTest::sortsRecordingsByMetadata()
{
    MediaLibrarySample sample;
    QVERIFY(sample.directory.isValid());
    sample.notes.setFavorites(&sample.favorites);
    sample.importRecordings();
    if (QTest::currentTestFailed())
        return;
    auto &notes = sample.notes;
    auto &profiles = sample.profiles;
    auto &updates = sample.updates;
    auto &current = sample.current;
    auto &legacy = sample.legacy;
    QCOMPARE(notes.sortMode(), int(MediaNotes::NameAscending));
    QCOMPARE(notes.notes().first().toMap().value(QStringLiteral("title")).toString(),
             QStringLiteral("Photo_2026-02-29_13-00-00_wAAAAAAA--"));
    notes.setSortMode(MediaNotes::NameDescending);
    QCOMPARE(notes.notes().first().toMap().value(QStringLiteral("title")).toString(), QStringLiteral("Wind"));
    notes.setSortMode(MediaNotes::OldestFirst);
    QCOMPARE(notes.notes().first().toMap().value(QStringLiteral("id")).toString(), current);
    notes.setSortMode(MediaNotes::NewestFirst);
    QCOMPARE(notes.notes().last().toMap().value(QStringLiteral("id")).toString(), current);
    notes.setSortMode(MediaNotes::Nearest);
    notes.setSortReference(QPointF(135, 67.5));
    QCOMPARE(notes.notes().at(0).toMap().value(QStringLiteral("id")).toString(), legacy);
    QCOMPARE(notes.notes().at(1).toMap().value(QStringLiteral("id")).toString(), current);
    QVERIFY(!notes.notes().at(0).toMap().value(QStringLiteral("distanceText")).toString().isEmpty());
    QVERIFY(!notes.notes().last().toMap().contains(QStringLiteral("distanceText")));
    const auto metricDistance = notes.notes().at(1).toMap().value(QStringLiteral("distanceText")).toString();
    const auto previousUnit = profiles.distanceUnit();
    const auto unitChange = previousUnit == UnitFormatter::KilometersMeters
        ? UnitFormatter::MilesFeet : UnitFormatter::KilometersMeters;
    const auto updateCount = updates.size();
    profiles.setDistanceUnit(unitChange);
    QVERIFY(updates.size() > updateCount);
    QVERIFY(notes.notes().at(1).toMap().value(QStringLiteral("distanceText")).toString() != metricDistance);
    profiles.setDistanceUnit(previousUnit);
    notes.setSortReference(QPointF(181, 91));
    QVERIFY(!notes.notes().at(0).toMap().contains(QStringLiteral("distanceText")));
    notes.setSortReference(QPointF(135, 67.5));
    notes.setSortReference(QPointF(0, 0));
    QCOMPARE(notes.notes().at(0).toMap().value(QStringLiteral("id")).toString(), current);
    QCOMPARE(notes.notes().at(1).toMap().value(QStringLiteral("id")).toString(), legacy);
}

void MediaNotesTest::managesMediaNotes()
{
    MediaLibrarySample sample;
    QVERIFY(sample.directory.isValid());
    sample.notes.setFavorites(&sample.favorites);
    auto &directory = sample.directory;
    auto &settings = sample.settings;
    auto &library = sample.library;
    auto &profiles = sample.profiles;
    auto &notes = sample.notes;
    auto &updates = sample.updates;
    auto &current = sample.current;
    auto &legacy = sample.legacy;
    auto &withoutLocation = sample.withoutLocation;
    auto &invalidDate = sample.invalidDate;
    for (const auto &suffix : {QStringLiteral("3ga"), QStringLiteral("3gpp")}) {
        const auto source = directory.filePath(QStringLiteral("alias.") + suffix);
        QVERIFY(writeFixture(source, "test fixture"));
        QVERIFY(notes.importFile(QUrl::fromLocalFile(source)));
        QCOMPARE(notes.details(QStringLiteral("alias.") + suffix).value(QStringLiteral("format")).toString(), QStringLiteral("3GP"));
        QVERIFY(notes.removeNote(QStringLiteral("alias.") + suffix));
    }
    updates.clear();
    QVERIFY(!notes.importFile(QUrl(QStringLiteral("https://example.test/recording.wav"))));
    sample.importRecordings();
    if (QTest::currentTestFailed())
        return;
    notes.setSortMode(MediaNotes::SizeAscending);
    notes.setGrouped(true);
    notes.setSortMode(99);
    QCOMPARE(notes.sortMode(), int(MediaNotes::SizeAscending));
    const int updatesAfterSorting = updates.size();
    QCOMPARE(notes.pins().size(), 2);
    QCOMPARE(notes.details(current).value(QStringLiteral("title")).toString(), QStringLiteral("River"));
    QCOMPARE(notes.details(current).value(QStringLiteral("format")).toString(), QStringLiteral("JPEG"));
    QCOMPARE(notes.details(legacy).value(QStringLiteral("format")).toString(), QStringLiteral("3GP"));
    QCOMPARE(notes.details(withoutLocation).value(QStringLiteral("format")).toString(), QStringLiteral("MP4"));
    QCOMPARE(notes.details(current).value(QStringLiteral("size")).toLongLong(), 12);
    QCOMPARE(notes.details(current).value(QStringLiteral("location")).toPointF(), QPointF());
    QVERIFY(notes.details(current).value(QStringLiteral("hasLocation")).toBool());
    QCOMPARE(notes.details(legacy).value(QStringLiteral("title")).toString(), QStringLiteral("Wind"));
    QCOMPARE(notes.details(legacy).value(QStringLiteral("type")).toString(), QStringLiteral("Audio"));
    QCOMPARE(notes.details(legacy).value(QStringLiteral("location")).toPointF(), QPointF(135, 67.5));
    QVERIFY(!notes.details(withoutLocation).value(QStringLiteral("hasLocation")).toBool());
    QVERIFY(!notes.details(invalidDate).value(QStringLiteral("hasLocation")).toBool());

    notes.setShowOnMap(false);
    QVERIFY(notes.pins().isEmpty());
    const auto originalProfile = profiles.active();
    profiles.setActive(originalProfile == QStringLiteral("car") ? QStringLiteral("bicycle") : QStringLiteral("car"));
    QCOMPARE(notes.pins().size(), 2);
    QVERIFY(!notes.importFile(QUrl::fromLocalFile(directory.filePath(current))));
    QVERIFY(!notes.error().isEmpty());
    QVERIFY(writeFixture(directory.filePath(QStringLiteral("empty.wav")), {}));
    QVERIFY(!notes.importFile(QUrl::fromLocalFile(directory.filePath(QStringLiteral("empty.wav")))));
    QVERIFY(writeFixture(QDir(library).filePath(QStringLiteral("not-a-note.txt")), "text"));
    QVERIFY(writeFixture(QDir(library).filePath(QStringLiteral("empty.jpg")), {}));
    notes.refresh();
    QCOMPARE(updates.size(), updatesAfterSorting);
    QCOMPARE(notes.notes().size(), 4);
    QVERIFY(!notes.openFile(QStringLiteral("../outside.mp4")));
    QVERIFY(QFile::remove(QDir(library).filePath(current)));
    QVERIFY(!notes.openFile(current));
    QCOMPARE(updates.size(), updatesAfterSorting + 1);
    QCOMPARE(notes.pins().size(), 1);
    profiles.setActive(originalProfile);
    QVERIFY(!notes.showOnMap());
    QSettings reopenedSettings(settings.fileName(), QSettings::IniFormat);
    ApplicationProfiles reopenedProfiles(reopenedSettings);
    MediaNotes reopened(library, reopenedSettings, reopenedProfiles);
    QCOMPARE(reopened.sortMode(), int(MediaNotes::SizeAscending));
    QVERIFY(reopened.grouped());
    QVERIFY(!reopened.showOnMap());
    QCOMPARE(reopened.notes().size(), 3);

}

namespace {
struct MediaMigration
{
    QTemporaryDir root;
    const QString data = root.filePath(QStringLiteral("data"));
    const QString destination = root.filePath(QStringLiteral("destination"));
    const QString settingsPath = root.filePath(QStringLiteral("settings.ini"));
    const QString favoritePath = data + QStringLiteral("/favorites.gpx");
    const QString id = QStringLiteral("River Photo_2024-02-29_09-10-11_wAAAAAAA--_2.JPG");
    const QUrl href{QStringLiteral("osmand://media/") + id};
    QString moved;

    void schedule()
    {
        QVERIFY(root.isValid());
        QVERIFY(QDir().mkpath(data + QStringLiteral("/avnotes")));
        QVERIFY(QDir().mkpath(destination));
        QVERIFY(writeFixture(data + QStringLiteral("/avnotes/") + id, "photo"));
        QSettings settings(settingsPath, QSettings::IniFormat);
        StorageLocation storage(settings, data);
        ApplicationProfiles profiles(settings);
        MediaNotes notes(storage.mediaPath(), settings, profiles);
        Favorites favorites(favoritePath);
        notes.setFavorites(&favorites);
        QVERIFY(favorites.add(QStringLiteral("Home"), QStringLiteral("Trip"), QPointF(1, 2)));
        QVERIFY(notes.attachToFavorite(id, 0, favorites.favoriteDetails(0)));
        QVERIFY(storage.schedule(QUrl::fromLocalFile(destination), true));
        QCOMPARE(storage.mediaPath(), data + QStringLiteral("/avnotes"));
    }

    void migrate()
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        StorageLocation storage(settings, data);
        QVERIFY(storage.pending());
        QVERIFY2(storage.migrate(), qPrintable(storage.error()));
        moved = storage.mediaPath();
        QVERIFY(QFileInfo::exists(data + QStringLiteral("/avnotes/") + id));
    }
};
}

void MediaNotesTest::migratesMediaLibrary()
{
    MediaMigration migration;
    migration.schedule();
    if (QTest::currentTestFailed())
        return;
    migration.migrate();
    if (QTest::currentTestFailed())
        return;
    const auto &[root, data, destination, settingsPath, favoritePath, id, href, moved] = migration;
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        StorageLocation storage(settings, data);
        QCOMPARE(storage.mediaPath(), moved);
        QVERIFY(!storage.pending());
        ApplicationProfiles profiles(settings);
        MediaNotes notes(storage.mediaPath(), settings, profiles);
        Favorites favorites(favoritePath);
        notes.setFavorites(&favorites);
        QVERIFY(favorites.hasMediaLink(href));
        QCOMPARE(notes.notes().size(), 1);
        QCOMPARE(notes.localUrl(id).toLocalFile(), moved + QLatin1Char('/') + id);
        const auto source = root.filePath(QStringLiteral("new.jpg"));
        QVERIFY(writeFixture(source, "new"));
        settings.setValue(QStringLiteral("storage/mediaDevice"), QByteArray("wrong-device"));
        notes.refresh();
        QCOMPARE(notes.notes().size(), 1);
        QVERIFY(notes.renameNote(id, QStringLiteral("Other")).isEmpty());
        QVERIFY(!notes.removeNote(id));
        QVERIFY(!notes.importFile(QUrl::fromLocalFile(source)));
        QVERIFY(!QFileInfo::exists(moved + QStringLiteral("/new.jpg")));
        QVERIFY(notes.localUrl(id).isEmpty());
        QVERIFY(QFile::remove(moved + QLatin1Char('/') + id));
        QVERIFY(!notes.removeNote(id));
        QVERIFY(favorites.hasMediaLink(href));
        QVERIFY(QDir().rmdir(moved));
        QVERIFY(!notes.removeNote(id));
        QVERIFY(favorites.hasMediaLink(href));
        QVERIFY(!notes.importFile(QUrl::fromLocalFile(source)));
        QVERIFY(!QFileInfo::exists(moved));
        QVERIFY(QDir().mkpath(moved));
        QVERIFY(writeFixture(moved + QLatin1Char('/') + id, "photo"));
        settings.setValue(QStringLiteral("storage/mediaDevice"), QStorageInfo(moved).device());
        notes.refresh();
        QCOMPARE(notes.localUrl(id).toLocalFile(), moved + QLatin1Char('/') + id);

        const auto displaced = moved + QStringLiteral("-original");
        const auto substitute = root.filePath(QStringLiteral("substitute"));
        QVERIFY(QDir().mkpath(substitute));
        QVERIFY(writeFixture(substitute + QLatin1Char('/') + id, "different"));
        QVERIFY(QDir().rename(moved, displaced));
        QVERIFY(QFile::link(substitute, moved));
        notes.refresh();
        QCOMPARE(notes.notes().size(), 1);
        QVERIFY(notes.localUrl(id).isEmpty());
        QVERIFY(!notes.removeNote(id));
        QVERIFY(!notes.importFile(QUrl::fromLocalFile(source)));
        QVERIFY(favorites.hasMediaLink(href));
        QVERIFY(QFileInfo::exists(displaced + QLatin1Char('/') + id));
        QVERIFY(QFileInfo::exists(substitute + QLatin1Char('/') + id));
        QVERIFY(!QFileInfo::exists(substitute + QStringLiteral("/new.jpg")));
        QVERIFY(QFile::remove(moved));
        QVERIFY(QDir().rename(displaced, moved));
        notes.refresh();
        QCOMPARE(notes.localUrl(id).toLocalFile(), moved + QLatin1Char('/') + id);
    }
}

template<typename Tap>
static void chooseMediaDirectory(QQuickWindow *window, const QString &destination, const Tap &tap)
{
    const auto manual = [window] { return mediaItem(window, "firstRunManual"); };
    QTRY_VERIFY(manual() && manual()->isVisible());
    tap(manual());
    waitForLayers(window);
    const auto storageButton = [window] { return mediaItem(window, "firstRunMapsStorage"); };
    QTRY_VERIFY(storageButton() && storageButton()->isVisible());
    revealControl(storageButton());
    tap(storageButton());
    QTRY_VERIFY(window->findChild<QObject *>("storageLocationPage"));
    const auto choose = [window] { return mediaItem(window, "chooseMediaLocation"); };
    QTRY_VERIFY(choose() && choose()->isVisible());
    revealControl(choose());
    QTest::qWait(500);
    tap(choose());
    auto *chooser = window->findChild<QObject *>("storageFolderChooser");
    QVERIFY(chooser);
    QTRY_VERIFY(chooser->property("visible").toBool());
    auto *pathField = mediaItem(window, "storageFolderPath");
    QVERIFY(pathField && pathField->isVisible());
    tap(pathField);
    QTRY_VERIFY(pathField->hasActiveFocus());
    QInputMethodEvent input;
    input.setCommitString(destination);
    QCoreApplication::sendEvent(pathField, &input);
    QCOMPARE(pathField->property("text").toString(), destination);
    auto *openPath = mediaItem(window, "storageFolderOpenPath");
    QVERIFY(openPath && openPath->isEnabled());
    tap(openPath);
    auto *select = mediaItem(window, "storageFolderSelect");
    QVERIFY(select);
    QTRY_VERIFY(select->isEnabled());
    tap(select);
    QTRY_VERIFY(!chooser->property("visible").toBool());
}

void MediaNotesTest::selectsMediaStorageWithTouch()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QSettings firstRunSettings;
    firstRunSettings.remove(QStringLiteral("firstRun"));
    firstRunSettings.sync();
    const auto data = root.filePath(QStringLiteral("data"));
    const auto destination = root.filePath(QStringLiteral("destination"));
    QVERIFY(QDir().mkpath(data));
    QVERIFY(QDir().mkpath(destination));
    QSettings settings(root.filePath(QStringLiteral("storage.ini")), QSettings::IniFormat);
    StorageLocation storage(settings, data);
    MapDownloads downloads(data, QUrl::fromLocalFile(root.filePath(QStringLiteral("missing.gz"))));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("storageLocation"), QVariant::fromValue(&storage)},
                                           {QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                           {QStringLiteral("firstRun"), true},
                                           {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *item) {
        const auto point = sceneCenter(item);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    chooseMediaDirectory(window, destination, tap);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY2(storage.pending(), qPrintable(storage.error()));
    QVERIFY(settings.value(QStringLiteral("storage/pendingMedia")).toBool());
    saveScreenshot(window, QStringLiteral("phone-media-storage-pending.png"));
    const auto cancel = [window] { return mediaItem(window, "cancelScheduledStorage"); };
    QTRY_VERIFY(cancel() && cancel()->isVisible());
    revealControl(cancel());
    QTest::qWait(300);
    tap(cancel());
    QTRY_VERIFY(!storage.pending());
}

static bool tapCaptureControl(QQuickWindow *window, QPointingDevice *touch, const char *name)
{
    return tapMediaControl(window, touch, mediaItem(window, name));
}

static void rejectInvalidAudioLocation(MediaCapture &capture, const QPointF &location)
{
    const double invalid = std::numeric_limits<double>::quiet_NaN();
    capture.startAudio(QPointF(invalid, location.y()));
    QCOMPARE(capture.state(), MediaCapture::Idle);
    QCOMPARE(capture.error(), QStringLiteral("Choose a valid map location."));
}

static void verifyRecordedAudioPlayback(QQuickWindow *window, QPointingDevice *touch,
                                        const QDir &library, const QString &id)
{
    const auto item = [window](const char *name) { return mediaItem(window, name); };
    auto *libraryAction = window->findChild<QObject *>(QStringLiteral("mediaNotesAction"));
    QVERIFY(libraryAction && QMetaObject::invokeMethod(libraryAction, "trigger"));
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    waitForLayers(window);
    QVERIFY(tapCaptureControl(window, touch, "mediaNote-0"));
    QTRY_VERIFY(item("openMediaNote") && item("openMediaNote")->isVisible());
    QTRY_VERIFY(item("mediaNoteSeek") && item("mediaNoteSeek")->isVisible());
    auto *control = item("openMediaNote");
    auto *activePage = control;
    while (activePage && activePage->objectName() != QStringLiteral("mediaNotesPage"))
        activePage = activePage->parentItem();
    QVERIFY(activePage && activePage->isVisible());
    QPointer<QQuickItem> page(activePage);
    QPointer<QMediaPlayer> player(page->findChild<QMediaPlayer *>(QStringLiteral("mediaNotePlayer")));
    QVERIFY(player);
    const auto source = QUrl::fromLocalFile(library.absoluteFilePath(id));
    const auto sameActivePlayer = [&] {
        auto *current = item("openMediaNote");
        while (current && current->objectName() != QStringLiteral("mediaNotesPage"))
            current = current->parentItem();
        return page && player && current == page.data() && page->isVisible()
            && page->property("noteId").toString() == id
            && page->findChild<QMediaPlayer *>(QStringLiteral("mediaNotePlayer")) == player.data()
            && player->source() == source;
    };
    // Audio notes start playing when selected, unlike video and photos.
    QTRY_VERIFY(sameActivePlayer() && player->playbackState() == QMediaPlayer::PlayingState);
    QTRY_VERIFY(sameActivePlayer() && player->position() > 0);
    QCOMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Pause"));
    QVERIFY(tapCaptureControl(window, touch, "openMediaNote"));
    QTRY_VERIFY(sameActivePlayer() && player->playbackState() == QMediaPlayer::PausedState);
    QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Play"));
    QVERIFY(sameActivePlayer());
    QSignalSpy stateChanges(player.data(), &QMediaPlayer::playbackStateChanged);
    QSignalSpy sourceChanges(player.data(), &QMediaPlayer::sourceChanged);
    QSignalSpy noteChanges(page.data(), SIGNAL(noteIdChanged()));
    QVERIFY(stateChanges.isValid() && sourceChanges.isValid() && noteChanges.isValid());
    const auto pauseStart = player->position();
    // Permit a bounded final backend update, but not ongoing playback.
    for (int i = 0; i < 6; ++i) {
        QTest::qWait(25);
        QVERIFY(sameActivePlayer());
        QCOMPARE(player->playbackState(), QMediaPlayer::PausedState);
        QVERIFY(qAbs(player->position() - pauseStart) <= 100);
        QVERIFY(stateChanges.isEmpty() && sourceChanges.isEmpty() && noteChanges.isEmpty());
    }
    const auto pausedPosition = player->position();
    QSignalSpy positionChanges(player.data(), &QMediaPlayer::positionChanged);
    QVERIFY(positionChanges.isValid());
    for (int i = 0; i < 12; ++i) {
        QTest::qWait(25);
        QVERIFY(sameActivePlayer());
        QCOMPARE(player->playbackState(), QMediaPlayer::PausedState);
        QCOMPARE(player->position(), pausedPosition);
        QVERIFY(stateChanges.isEmpty() && sourceChanges.isEmpty() && noteChanges.isEmpty());
        for (const auto &change : positionChanges)
            QCOMPARE(change.first().toLongLong(), pausedPosition);
    }
    QVERIFY(tapCaptureControl(window, touch, "openMediaNote"));
    QTRY_VERIFY(sameActivePlayer() && player->playbackState() == QMediaPlayer::PlayingState);
    QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Pause"));
    QTRY_VERIFY(sameActivePlayer() && player->position() > pausedPosition);
}

static void exerciseAudioNoteWithTouch(const QAudioDevice &device)
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    MediaCapture capture(notes, {}, [device] { return device; });
    const QPointF location(24.159547, 56.92607);
    rejectInvalidAudioLocation(capture, location);
    if (QTest::currentTestFailed())
        return;
    notes.setShowOnMap(false);

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                           {QStringLiteral("mediaNotes"), QVariant::fromValue(&notes)},
                                           {QStringLiteral("mediaCapture"), QVariant::fromValue(&capture)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto item = [window](const char *name) { return mediaItem(window, name); };
    auto *touch = QTest::createTouchDevice();
    map->restoreMaps({testMap()}, location, 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    window->grabWindow();
    const QPoint center(window->width() / 2, window->height() / 2);
    QTest::touchEvent(window, touch).press(0, center, window);
    QTRY_VERIFY(item("placeCoordinates") && item("placeCoordinates")->isVisible());
    QTest::touchEvent(window, touch).release(0, center, window);
    const auto selectedLocation = item("placePanel")->property("location").toPointF();
    const auto dialog = window->findChild<QObject *>(QStringLiteral("mediaCaptureDialog"));
    QVERIFY(dialog);
    openPlaceActions(window, touch);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!item("recordAudioNoteAtPlace") || !item("recordAudioNoteAtPlace")->isVisible());
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.audionotes"), true));
    QTRY_VERIFY(item("recordAudioNoteAtPlace") && item("recordAudioNoteAtPlace")->isVisible());
    window->grabWindow();
    QVERIFY(tapCaptureControl(window, touch, "recordAudioNoteAtPlace"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("startAudioNote") && item("startAudioNote")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-start-audio-note.png"));

    if (device.isNull()) {
        QVERIFY(tapCaptureControl(window, touch, "startAudioNote"));
        QTRY_COMPARE(capture.state(), MediaCapture::Idle);
        QTRY_COMPARE(capture.error(), QStringLiteral("No microphone is available."));
        QVERIFY(notes.notes().isEmpty());
        QVERIFY(tapCaptureControl(window, touch, "cancelAudioNote"));
        QTRY_VERIFY(!item("startAudioNote") || !item("startAudioNote")->isVisible());
        return;
    }

    QSignalSpy saved(&capture, &MediaCapture::saved);
    const auto library = QDir(directory.filePath(QStringLiteral("avnotes")));
    capture.startAudio(selectedLocation);
    QTRY_VERIFY2(capture.state() == MediaCapture::Recording, qPrintable(capture.error()));
    QTRY_VERIFY(capture.duration() >= 250);
    capture.discard();
    QTRY_COMPARE(capture.state(), MediaCapture::Idle);
    QVERIFY(notes.notes().isEmpty());
    QVERIFY(saved.isEmpty());
    QVERIFY(library.entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());

    QTRY_VERIFY(item("startAudioNote") && item("startAudioNote")->isVisible());
    window->grabWindow();
    QVERIFY(tapCaptureControl(window, touch, "startAudioNote"));
    QTRY_VERIFY2(capture.state() == MediaCapture::Recording, qPrintable(capture.error()));
    QTRY_VERIFY(capture.duration() >= 5000);
    saveScreenshot(window, QStringLiteral("phone-recording-audio-note.png"));
    QTRY_VERIFY(item("saveAudioNote") && item("saveAudioNote")->isEnabled());
    QVERIFY(tapCaptureControl(window, touch, "saveAudioNote"));
    QTRY_VERIFY2(saved.size() == 1, qPrintable(capture.error()));
    QCOMPARE(capture.state(), MediaCapture::Idle);
    QTRY_VERIFY(!item("startAudioNote") || !item("startAudioNote")->isVisible());
    const auto id = saved.first().first().toString();
    QCOMPARE(notes.details(id).value(QStringLiteral("type")).toString(), QStringLiteral("Audio"));
    QVERIFY(notes.showOnMap());
    QCOMPARE(notes.pins().size(), 1);
    const auto restored = notes.pins().first().location;
    QVERIFY(qAbs(restored.x() - selectedLocation.x()) < 0.000022);
    QVERIFY(qAbs(restored.y() - selectedLocation.y()) < 0.000011);
    QVERIFY(QFileInfo(library.filePath(id)).size() > 0);
    QVERIFY(library.entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());

    verifyRecordedAudioPlayback(window, touch, library, id);
}

void MediaNotesTest::recordsAudioNoteWithTouch()
{
    exerciseAudioNoteWithTouch(QAudioDevice());
}

void MediaNotesTest::recordsSyntheticAudioNoteWithTouch()
{
    const auto fixture = qEnvironmentVariable("OSMLIN_TEST_AUDIO_INPUT");
    if (fixture.isEmpty())
        QSKIP("Use test-audio-headless.sh for the synthetic microphone.");
    const auto device = QMediaDevices::defaultAudioInput();
    QVERIFY2(!device.isNull() && device.description() == fixture, qPrintable(device.description()));
    exerciseAudioNoteWithTouch(device);
}

static void rejectInvalidCameraInputs(MediaCapture &capture, QVideoSink &preview, bool video)
{
    const auto start = video ? &MediaCapture::startVideo : &MediaCapture::startPhoto;
    (capture.*start)(QPointF(0, 91), &preview);
    QCOMPARE(capture.state(), MediaCapture::Idle);
    QCOMPARE(capture.error(), QStringLiteral("Choose a valid map location."));
    (capture.*start)(QPointF(0, 0), nullptr);
    QCOMPARE(capture.error(), QStringLiteral("The camera preview is unavailable."));
}

static void scrollVideoActions(QQuickWindow *window, QPointingDevice *touch)
{
    window->resize(390, 360);
    auto *scroll = mediaItem(window, "placeActionsScroll");
    QVERIFY(scroll);
    QTRY_VERIFY(scroll->property("contentHeight").toReal() > scroll->height());
    const auto start = scroll->mapToScene({scroll->width() / 2, scroll->height() - 12}).toPoint();
    const auto end = scroll->mapToScene({scroll->width() / 2, 12}).toPoint();
    QTest::touchEvent(window, touch).press(0, start, window);
    for (int step = 1; step <= 8; ++step) {
        QTest::qWait(20);
        QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 8, window);
    }
    QTest::touchEvent(window, touch).release(0, end, window);
    QTRY_VERIFY(scroll->property("atYEnd").toBool());
    saveScreenshot(window, QStringLiteral("phone-place-actions-scrolled.png"));
    window->resize(390, 720);
}

static void opensCameraCaptureWithoutCamera(bool video)
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    const auto libraryPath = directory.filePath(QStringLiteral("avnotes"));
    MediaNotes notes(libraryPath, settings, profiles);
    MediaCapture capture(notes, [] { return std::unique_ptr<QCamera>(); });
    QSignalSpy saved(&capture, &MediaCapture::saved);
    QVideoSink preview;
    rejectInvalidCameraInputs(capture, preview, video);
    if (QTest::currentTestFailed())
        return;
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                           {QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                           {QStringLiteral("mediaNotes"), QVariant::fromValue(&notes)},
                                           {QStringLiteral("mediaCapture"), QVariant::fromValue(&capture)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto item = [window](const char *name) { return mediaItem(window, name); };
    auto *touch = QTest::createTouchDevice();
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    window->grabWindow();
    const QPoint center(window->width() / 2, window->height() / 2);
    QTest::touchEvent(window, touch).press(0, center, window);
    QTRY_VERIFY(item("placeCoordinates") && item("placeCoordinates")->isVisible());
    QTest::touchEvent(window, touch).release(0, center, window);
    const char *contextAction = video ? "recordVideoNoteAtPlace" : "takePhotoNoteAtPlace";
    openPlaceActions(window, touch);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!item(contextAction) || !item(contextAction)->isVisible());
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.audionotes"), true));
    QTRY_VERIFY(item(contextAction) && item(contextAction)->isVisible());
    if (video) {
        scrollVideoActions(window, touch);
        if (QTest::currentTestFailed())
            return;
    }
    window->grabWindow();
    auto *placePanel = window->findChild<QObject *>(QStringLiteral("placePanel"));
    QVERIFY(placePanel);
    QSignalSpy videoRequested(placePanel, SIGNAL(videoNoteRequested()));
    QVERIFY(videoRequested.isValid());
    QVERIFY2(tapCaptureControl(window, touch, contextAction), contextAction);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("mediaCaptureDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTest::qWait(500); // Observe the event loop for delayed duplicate requests.
    QCOMPARE(videoRequested.size(), video ? 1 : 0);
    QVERIFY(!item("startAudioNote") || !item("startAudioNote")->isVisible());
    const char *startAction = video ? "startVideoNote" : "startPhotoNote";
    QTRY_VERIFY(item(startAction) && item(startAction)->isVisible());
    window->grabWindow();
    QSignalSpy startClicked(item(startAction), SIGNAL(clicked()));
    QVERIFY2(tapCaptureControl(window, touch, startAction), startAction);
    QTRY_COMPARE(startClicked.size(), 1);
    QTRY_COMPARE(capture.error(), QStringLiteral("No camera is available."));
    QCOMPARE(capture.state(), MediaCapture::Idle);
    QTRY_VERIFY(item("mediaCaptureError") && item("mediaCaptureError")->isVisible());
    saveScreenshot(window, video ? QStringLiteral("phone-video-no-camera.png")
                                 : QStringLiteral("phone-photo-no-camera.png"));
    QVERIFY(tapCaptureControl(window, touch, "cancelAudioNote"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(saved.isEmpty());
    QVERIFY(notes.notes().isEmpty());
    QVERIFY(!QFileInfo::exists(libraryPath));
}

void MediaNotesTest::opensPhotoCaptureWithoutCamera()
{
    opensCameraCaptureWithoutCamera(false);
}

void MediaNotesTest::opensVideoCaptureWithoutCamera()
{
    opensCameraCaptureWithoutCamera(true);
}
