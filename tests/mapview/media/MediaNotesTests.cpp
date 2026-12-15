#include "mapview/media/MediaNotesTest.h"
#include "mapview/media/MediaTestSupport.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "settings/ApplicationProfiles.h"
#include "plugins/BundledPlugins.h"
#include "places/Favorites.h"
#include "map/MapView.h"
#include "media/MediaCapture.h"
#include "media/MediaNotes.h"
#include "offline-maps/MapDownloads.h"
#include "storage/StorageLocation.h"

#include <QAudioDevice>
#include <QClipboard>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QMediaDevices>
#include <QMediaPlayer>
#include <QPointingDevice>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QSettings>
#include <QStorageInfo>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QtTest>

#include <limits>

using namespace MapViewTestSupport;
using namespace MediaTestSupport;

namespace {
bool writeFixture(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size() && file.flush();
}

bool writeWaveFixture(const QString &path, quint32 milliseconds)
{
    QFile wave(path);
    if (!wave.open(QIODevice::WriteOnly))
        return false;
    const quint32 dataSize = 16 * milliseconds;
    QDataStream out(&wave);
    out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("RIFF", 4);
    out << quint32(36 + dataSize);
    out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(1) << quint16(1) << quint32(8000)
        << quint32(16000) << quint16(2) << quint16(16);
    out.writeRawData("data", 4);
    out << dataSize;
    return out.status() == QDataStream::Ok && wave.flush() && wave.resize(44 + dataSize);
}

void openMediaNotesAction(QQmlApplicationEngine &engine, BundledPlugins &plugins,
                          MediaNotes &notes, QQuickWindow *&window, Favorites *favorites = nullptr)
{
    QVariantMap properties{{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                           {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                           {QStringLiteral("mediaNotes"), QVariant::fromValue(&notes)}};
    if (favorites)
        properties.insert(QStringLiteral("favorites"), QVariant::fromValue(favorites));
    engine.setInitialProperties(properties);
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
        window->showFullScreen();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.audionotes"), true));
    auto *action = window->findChild<QObject *>(QStringLiteral("mediaNotesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
}

}

void MediaNotesTest::managesMediaNotes()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto library = directory.filePath(QStringLiteral("avnotes"));
    ApplicationProfiles profiles(settings);
    MediaNotes notes(library, settings, profiles);
    QCOMPARE(notes.formatDuration(QVariant()), QString());
    QCOMPARE(notes.formatDuration(QVariant(QString())), QString());
    QCOMPARE(notes.formatDuration(QStringLiteral("not a duration")), QString());
    QCOMPARE(notes.formatDuration(QVariant::fromValue<qint64>(0)), QStringLiteral("00:00"));
    QCOMPARE(notes.formatDuration(QVariant::fromValue<qint64>(-1000)), QStringLiteral("00:00"));
    QCOMPARE(notes.formatDuration(QVariant::fromValue<qint64>(3599999)), QStringLiteral("59:59"));
    QCOMPARE(notes.formatDuration(QVariant::fromValue<qint64>(3600000)), QStringLiteral("1:00:00"));
    QCOMPARE(notes.portraitGridColumns(), 0);
    QCOMPARE(notes.landscapeGridColumns(), 0);
    notes.setPortraitGridColumns(5);
    notes.setLandscapeGridColumns(8);
    notes.setPortraitGridColumns(1);
    notes.setLandscapeGridColumns(9);
    QCOMPARE(notes.portraitGridColumns(), 5);
    QCOMPARE(notes.landscapeGridColumns(), 8);
    settings.sync();
    {
        QSettings reopenedSettings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        ApplicationProfiles reopenedProfiles(reopenedSettings);
        MediaNotes reopenedGrid(library, reopenedSettings, reopenedProfiles);
        QCOMPARE(reopenedGrid.portraitGridColumns(), 5);
        QCOMPARE(reopenedGrid.landscapeGridColumns(), 8);
        reopenedGrid.setPortraitGridColumns(2);
        QCOMPARE(reopenedGrid.landscapeGridColumns(), 8);
    }
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    notes.setFavorites(&favorites);
    QSignalSpy updates(&notes, &MediaNotes::notesChanged);
    const QString current = QStringLiteral("River Photo_2024-02-29_09-10-11_wAAAAAAA--_2.JPG");
    const QString legacy = QStringLiteral("Wind_@AAAAAAA--.1.3gp");
    const QString withoutLocation = QStringLiteral("Video_2026-03-09_13-00-00_1.mp4");
    const QString invalidDate = QStringLiteral("Photo_2026-02-29_13-00-00_wAAAAAAA--.jpg");
    for (const auto &suffix : {QStringLiteral("3ga"), QStringLiteral("3gpp")}) {
        const auto source = directory.filePath(QStringLiteral("alias.") + suffix);
        QVERIFY(writeFixture(source, "test fixture"));
        QVERIFY(notes.importFile(QUrl::fromLocalFile(source)));
        QCOMPARE(notes.details(QStringLiteral("alias.") + suffix).value(QStringLiteral("format")).toString(), QStringLiteral("3GP"));
        QVERIFY(notes.removeNote(QStringLiteral("alias.") + suffix));
    }
    updates.clear();
    QVERIFY(!notes.importFile(QUrl(QStringLiteral("https://example.test/recording.wav"))));
    for (const auto &name : {current, legacy, withoutLocation, invalidDate}) {
        const auto source = directory.filePath(name);
        QVERIFY(writeFixture(source, "test fixture"));
        QVERIFY2(notes.importFile(QUrl::fromLocalFile(source)), qPrintable(notes.error()));
        QCOMPARE(QFileInfo(QDir(library).filePath(name)).size(), 12);
    }
    QCOMPARE(updates.size(), 4);
    QCOMPARE(notes.notes().size(), 4);
    const QDateTime fileTime(QDate(2030, 1, 2), QTime(3, 4, 5), QTimeZone::UTC);
    for (const auto &name : {current, legacy, invalidDate}) {
        QFile target(QDir(library).filePath(name));
        QVERIFY(target.open(QIODevice::ReadOnly));
        QVERIFY(target.setFileTime(fileTime, QFileDevice::FileModificationTime));
    }
    notes.refresh();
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

    const auto renamed = QStringLiteral("Gusts @AAAAAAA--.1.3gp");
    QVERIFY(notes.renameNote(legacy, QStringLiteral("../escape")).isEmpty());
    QVERIFY(notes.renameNote(legacy, QString(300, QLatin1Char('a'))).isEmpty());
    QVERIFY(writeFixture(QDir(library).filePath(renamed), "existing media"));
    QVERIFY(notes.renameNote(legacy, QStringLiteral(" Gusts ")).isEmpty());
    QVERIFY(QFile::remove(QDir(library).filePath(renamed)));
    QCOMPARE(notes.renameNote(legacy, QStringLiteral(" Gusts ")), renamed);
    QVERIFY(notes.details(legacy).isEmpty());
    QCOMPARE(notes.details(renamed).value(QStringLiteral("title")).toString(), QStringLiteral("Gusts"));
    QCOMPARE(notes.details(renamed).value(QStringLiteral("location")).toPointF(), QPointF(135, 67.5));
    QCOMPARE(notes.details(renamed).value(QStringLiteral("created")).toDateTime(), fileTime);
    {
        MediaNotes reopenedAfterRename(library, reopenedSettings, reopenedProfiles);
        QCOMPARE(reopenedAfterRename.details(renamed).value(QStringLiteral("created")).toDateTime(), fileTime);
        QCOMPARE(reopenedAfterRename.details(renamed).value(QStringLiteral("location")).toPointF(), QPointF(135, 67.5));
    }
    QVERIFY(favorites.add(QStringLiteral("Homeward"), QStringLiteral("Trip"), QPointF(1, 2)));
    const auto target = favorites.favoriteDetails(0);
    QVERIFY(!notes.attachToFavorite(renamed, 1, target));
    QVERIFY(notes.attachToFavorite(renamed, 0, target));
    QVERIFY(notes.attachToFavorite(renamed, 0, target));
    const auto singleSummary = favorites.mediaAttachmentSummaries().value(notes.attachmentKey(renamed)).toMap();
    QCOMPARE(singleSummary.value(QStringLiteral("name")).toString(), QStringLiteral("Homeward"));
    QCOMPARE(singleSummary.value(QStringLiteral("count")).toInt(), 1);
    const QUrl href(QStringLiteral("osmand://media/") + renamed);
    QVERIFY(favorites.hasMediaLink(href));
    Favorites reloadedFavorites(directory.filePath(QStringLiteral("favorites.gpx")));
    QVERIFY(reloadedFavorites.hasMediaLink(href));
    const auto attached = notes.attachedFavorites(renamed);
    QCOMPARE(attached.size(), 1);
    QCOMPARE(attached.first().toMap().value(QStringLiteral("name")).toString(), QStringLiteral("Homeward"));
    QCOMPARE(attached.first().toMap().value(QStringLiteral("location")).toPointF(), QPointF(1, 2));
    QCOMPARE(reloadedFavorites.favoritesWithMedia(href), attached);
    QVERIFY(notes.attachedFavorites(legacy).isEmpty());
    const auto linkedRename = QStringLiteral("Other @AAAAAAA--.1.3gp");
    const auto linkedPath = QDir(library).filePath(linkedRename);
    QVERIFY(writeFixture(linkedPath, "existing media"));
    QVERIFY(notes.renameNote(renamed, QStringLiteral("Other")).isEmpty());
    QCOMPARE(notes.attachedFavorites(renamed), attached);
    QVERIFY(QFile::remove(linkedPath));
    const auto favoritesPath = directory.filePath(QStringLiteral("favorites.gpx"));
    const auto savedFavorites = directory.filePath(QStringLiteral("favorites-original.gpx"));
    QVERIFY(QFile::rename(favoritesPath, savedFavorites));
    QVERIFY(QDir().mkdir(favoritesPath));
    QVERIFY(notes.renameNote(renamed, QStringLiteral("Other")).isEmpty());
    QCOMPARE(notes.attachedFavorites(renamed), attached);
    QVERIFY(QFileInfo::exists(QDir(library).filePath(renamed)));
    QVERIFY(!QFileInfo::exists(linkedPath));
    QVERIFY(QDir().rmdir(favoritesPath));
    QVERIFY(QFile::rename(savedFavorites, favoritesPath));
    QVERIFY(favorites.add(QStringLiteral("Crossing"), QStringLiteral("Trip"), QPointF(3, 4)));
    const auto otherRow = favorites.favoriteDetails(0).value(QStringLiteral("name")).toString()
        == QStringLiteral("Crossing") ? 0 : 1;
    QVERIFY(notes.attachToFavorite(renamed, otherRow, favorites.favoriteDetails(otherRow)));
    const auto bothAttachments = notes.attachedFavorites(renamed);
    QCOMPARE(bothAttachments.size(), 2);
    const auto summary = favorites.mediaAttachmentSummaries().value(notes.attachmentKey(renamed)).toMap();
    QCOMPARE(summary.value(QStringLiteral("count")).toInt(), 2);
    QCOMPARE(summary.value(QStringLiteral("name")).toString(), bothAttachments.last().toMap().value(QStringLiteral("name")).toString());
    const auto duplicatePath = directory.filePath(QStringLiteral("duplicate-links.gpx"));
    QVERIFY(writeFixture(duplicatePath, R"(<gpx version="1.1" creator="osmlin" xmlns="http://www.topografix.com/GPX/1/1">
        <wpt lat="2" lon="1"><name>One</name><link href="osmand://media/A.jpg"/><link href="osmand://media/A.jpg"/></wpt>
        <wpt lat="4" lon="3"><name>Two</name><link href="osmand://media/A.jpg"/></wpt></gpx>)"));
    Favorites duplicateFavorites(duplicatePath);
    QCOMPARE(duplicateFavorites.favoritesWithMedia(QUrl(QStringLiteral("osmand://media/A.jpg"))).size(), 2);
    const auto duplicateSummary = duplicateFavorites.mediaAttachmentSummaries().value(QStringLiteral("osmand://media/A.jpg")).toMap();
    QCOMPARE(duplicateSummary.value(QStringLiteral("count")).toInt(), 2);
    QCOMPARE(duplicateSummary.value(QStringLiteral("name")).toString(), QStringLiteral("Two"));
    QCOMPARE(notes.renameNote(renamed, QStringLiteral("Other")), linkedRename);
    QVERIFY(!QFileInfo::exists(QDir(library).filePath(renamed)));
    QVERIFY(QFileInfo::exists(linkedPath));
    const QUrl linkedHref(QStringLiteral("osmand://media/") + linkedRename);
    {
        Favorites afterRename(favoritesPath);
        QVERIFY(!afterRename.hasMediaLink(href));
        QCOMPARE(afterRename.favoritesWithMedia(linkedHref), bothAttachments);
    }
    QCOMPARE(notes.renameNote(linkedRename, QStringLiteral("Gusts")), renamed);
    for (const auto &entry : bothAttachments) {
        const auto otherId = entry.toMap().value(QStringLiteral("id")).toString();
        if (otherId != attached.first().toMap().value(QStringLiteral("id")).toString())
            QVERIFY(notes.detachFromFavorite(renamed, otherId));
    }
    QVERIFY(!notes.detachFromFavorite(renamed, QStringLiteral("missing-favorite")));
    QCOMPARE(notes.attachedFavorites(renamed), attached);
    const auto favoriteId = attached.first().toMap().value(QStringLiteral("id")).toString();
    QVERIFY(!favoriteId.isEmpty());
    QVERIFY(notes.detachFromFavorite(renamed, favoriteId));
    QVERIFY(notes.attachedFavorites(renamed).isEmpty());
    QVERIFY(QFileInfo::exists(QDir(library).filePath(renamed)));
    QVERIFY(!Favorites(directory.filePath(QStringLiteral("favorites.gpx"))).hasMediaLink(href));
    QCOMPARE(notes.localUrl(renamed).toLocalFile(), QDir(library).filePath(renamed));
    const auto copy = directory.filePath(QStringLiteral("exported.3gp"));
    QVERIFY(!notes.saveCopy(renamed, QUrl(QStringLiteral("https://example.test/export.3gp"))));
    QVERIFY(!notes.saveCopy(QStringLiteral("../outside.mp4"), QUrl::fromLocalFile(copy)));
    QVERIFY(notes.saveCopy(renamed, QUrl::fromLocalFile(copy)));
    QFile exported(copy);
    QVERIFY(exported.open(QIODevice::ReadOnly));
    QCOMPARE(exported.readAll(), QByteArray("test fixture"));
    QVERIFY(!notes.saveCopy(renamed, QUrl::fromLocalFile(copy)));
    QVERIFY(!notes.saveCopy(renamed, QUrl::fromLocalFile(QDir(library).filePath(renamed))));
    QVERIFY(!notes.saveCopy(renamed, QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing/export.3gp")))));
    QVERIFY(QFileInfo::exists(QDir(library).filePath(renamed)));
    QCOMPARE(notes.details(renamed).value(QStringLiteral("location")).toPointF(), QPointF(135, 67.5));
    QVERIFY(!notes.removeNote(QStringLiteral("../outside.mp4")));
    for (int row = 0; row < favorites.rowCount(); ++row)
        QVERIFY(notes.attachToFavorite(renamed, row, favorites.favoriteDetails(row)));
    QCOMPARE(notes.attachedFavorites(renamed).size(), 2);
    QVERIFY(QFile::rename(favoritesPath, savedFavorites));
    QVERIFY(QDir().mkdir(favoritesPath));
    QVERIFY(!notes.removeNote(renamed));
    QVERIFY(QFileInfo::exists(QDir(library).filePath(renamed)));
    QCOMPARE(notes.attachedFavorites(renamed).size(), 2);
    QVERIFY(QDir().rmdir(favoritesPath));
    QVERIFY(QFile::rename(savedFavorites, favoritesPath));
    QVERIFY(notes.removeNote(renamed));
    QVERIFY(!Favorites(favoritesPath).hasMediaLink(href));
    QVERIFY(!QFileInfo::exists(QDir(library).filePath(renamed)));
    QVERIFY(notes.details(renamed).isEmpty());

    const auto vanished = QStringLiteral("Vanished.jpg");
    const auto vanishedPath = QDir(library).filePath(vanished);
    QVERIFY(writeFixture(vanishedPath, "photo"));
    notes.refresh();
    QVERIFY(notes.attachToFavorite(vanished, 0, favorites.favoriteDetails(0)));
    const QUrl vanishedHref(QStringLiteral("osmand://media/") + vanished);
    QVERIFY(favorites.hasMediaLink(vanishedHref));
    QVERIFY(QFile::remove(vanishedPath));
    QVERIFY(!notes.details(vanished).isEmpty()); // Still indexed, without a selection snapshot.
    QVERIFY(notes.removeNote(vanished));
    QVERIFY(notes.details(vanished).isEmpty());
    QVERIFY(!Favorites(favoritesPath).hasMediaLink(vanishedHref));

    const auto stale = QStringLiteral("Stale.jpg");
    const auto stalePath = QDir(library).filePath(stale);
    QVERIFY(writeFixture(stalePath, "photo"));
    notes.refresh();
    QVERIFY(notes.attachToFavorite(stale, 0, favorites.favoriteDetails(0)));
    const QUrl staleHref(QStringLiteral("osmand://media/") + stale);
    QObject selection;
    QObject otherSelection;
    notes.beginSelection(&selection);
    notes.beginSelection(&otherSelection);
    QVERIFY(QFile::remove(stalePath));
    QVERIFY(!notes.localUrl(stale).isValid()); // Refresh drops the missing note.
    QVERIFY(QFile::rename(favoritesPath, savedFavorites));
    QVERIFY(QDir().mkdir(favoritesPath));
    QVERIFY(!notes.removeNote(stale, &selection));
    QVERIFY(favorites.hasMediaLink(staleHref));
    QVERIFY(QDir().rmdir(favoritesPath));
    QVERIFY(QFile::rename(savedFavorites, favoritesPath));
    QVERIFY(QFile::link(copy, stalePath));
    QVERIFY(!notes.removeNote(stale, &selection)); // A symlink is not a missing file.
    QVERIFY(favorites.hasMediaLink(staleHref));
    QVERIFY(QFile::remove(stalePath));
    QVERIFY(!notes.removeNote(QStringLiteral("../Stale.jpg")));
    notes.endSelection(&otherSelection);
    QVERIFY(notes.removeNote(stale, &selection));
    QVERIFY(!Favorites(favoritesPath).hasMediaLink(staleHref));
    QVERIFY(!notes.removeNote(stale));
    notes.endSelection(&selection);
    const auto expired = QStringLiteral("Expired.jpg");
    const auto expiredPath = QDir(library).filePath(expired);
    QVERIFY(writeFixture(expiredPath, "photo"));
    notes.refresh();
    QVERIFY(notes.attachToFavorite(expired, 0, favorites.favoriteDetails(0)));
    const QUrl expiredHref(QStringLiteral("osmand://media/") + expired);
    notes.beginSelection(&selection);
    QVERIFY(QFile::remove(expiredPath));
    notes.refresh();
    notes.endSelection(&selection);
    QVERIFY(!notes.removeNote(expired, &selection));
    QVERIFY(favorites.hasMediaLink(expiredHref));

    const auto importWave = [&](const QString &name, quint32 milliseconds) {
        const auto path = directory.filePath(name);
        return writeWaveFixture(path, milliseconds) && notes.importFile(QUrl::fromLocalFile(path));
    };
    const auto shortName = QStringLiteral("Short.wav");
    const auto longName = QStringLiteral("Long.wav");
    const auto zeroName = QStringLiteral("Zero.wav");
    const auto unknownName = QStringLiteral("A-unknown.wav");
    QVERIFY(importWave(shortName, 200));
    QVERIFY(importWave(longName, 600));
    QVERIFY(importWave(zeroName, 0));
    const auto unknownPath = directory.filePath(unknownName);
    QVERIFY(writeFixture(unknownPath, "not audio"));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(unknownPath)));
    notes.setSortMode(MediaNotes::ShortestFirst);
    QTRY_COMPARE(notes.details(longName).value(QStringLiteral("duration")).toLongLong(), 600);
    QTRY_COMPARE(notes.details(shortName).value(QStringLiteral("duration")).toLongLong(), 200);
    QTRY_VERIFY(notes.details(zeroName).value(QStringLiteral("durationKnown")).toBool());
    QCOMPARE(notes.details(zeroName).value(QStringLiteral("duration")).toLongLong(), 0);
    const auto unknownDurationCached = [&notes, &unknownName] {
        const auto unknown = std::find_if(notes.m_notes.cbegin(), notes.m_notes.cend(),
                                          [&unknownName](const auto &note) { return note.id == unknownName; });
        return unknown != notes.m_notes.cend() && unknown->duration.has_value() && !unknown->durationKnown;
    };
    QTRY_VERIFY(unknownDurationCached());
    QCOMPARE(notes.notes().at(0).toMap().value(QStringLiteral("id")).toString(), zeroName);
    QCOMPARE(notes.notes().at(1).toMap().value(QStringLiteral("id")).toString(), shortName);
    QCOMPARE(notes.notes().at(2).toMap().value(QStringLiteral("id")).toString(), longName);
    QCOMPARE(notes.notes().at(3).toMap().value(QStringLiteral("id")).toString(), unknownName);
    notes.setSortMode(MediaNotes::LongestFirst);
    QCOMPARE(notes.notes().at(0).toMap().value(QStringLiteral("id")).toString(), longName);
    QCOMPARE(notes.notes().at(1).toMap().value(QStringLiteral("id")).toString(), shortName);
    QCOMPARE(notes.notes().at(2).toMap().value(QStringLiteral("id")).toString(), zeroName);
    QCOMPARE(notes.notes().at(3).toMap().value(QStringLiteral("id")).toString(), unknownName);

    // A library rebuild preserves cached durations, distinguishing known zero from unknown.
    const auto photoName = QStringLiteral("A-refresh.jpg");
    QVERIFY(writeFixture(QDir(library).filePath(photoName), "photo"));
    notes.refresh();
    QVERIFY(!notes.details(photoName).isEmpty());
    QVERIFY(unknownDurationCached());
    QVERIFY(notes.details(zeroName).value(QStringLiteral("durationKnown")).toBool());
    QCOMPARE(notes.details(zeroName).value(QStringLiteral("duration")).toLongLong(), 0);
    QCOMPARE(notes.notes().at(2).toMap().value(QStringLiteral("id")).toString(), zeroName);
    notes.setSortMode(MediaNotes::ShortestFirst);
    QCOMPARE(notes.notes().first().toMap().value(QStringLiteral("id")).toString(), zeroName);
}

void MediaNotesTest::migratesMediaLibrary()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto data = root.filePath(QStringLiteral("data"));
    const auto destination = root.filePath(QStringLiteral("destination"));
    QVERIFY(QDir().mkpath(data + QStringLiteral("/avnotes")));
    QVERIFY(QDir().mkpath(destination));
    const auto settingsPath = root.filePath(QStringLiteral("settings.ini"));
    const auto favoritePath = data + QStringLiteral("/favorites.gpx");
    const QString id = QStringLiteral("River Photo_2024-02-29_09-10-11_wAAAAAAA--_2.JPG");
    QVERIFY(writeFixture(data + QStringLiteral("/avnotes/") + id, "photo"));
    const QUrl href(QStringLiteral("osmand://media/") + id);
    QString moved;
    {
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
    {
        QSettings settings(settingsPath, QSettings::IniFormat);
        StorageLocation storage(settings, data);
        QVERIFY(storage.pending());
        QVERIFY2(storage.migrate(), qPrintable(storage.error()));
        moved = storage.mediaPath();
        QVERIFY(QFileInfo::exists(data + QStringLiteral("/avnotes/") + id));
    }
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
    const auto manual = [window] { return sceneItem(window->contentItem(), "firstRunManual"); };
    QTRY_VERIFY(manual() && manual()->isVisible());
    tap(manual());
    waitForLayers(window);
    const auto storageButton = [window] { return sceneItem(window->contentItem(), "firstRunMapsStorage"); };
    QTRY_VERIFY(storageButton() && storageButton()->isVisible());
    revealControl(storageButton());
    tap(storageButton());
    QTRY_VERIFY(window->findChild<QObject *>("storageLocationPage"));
    const auto choose = [window] { return sceneItem(window->contentItem(), "chooseMediaLocation"); };
    QTRY_VERIFY(choose() && choose()->isVisible());
    revealControl(choose());
    QTest::qWait(500);
    tap(choose());
    auto *chooser = window->findChild<QObject *>("storageFolderChooser");
    QVERIFY(chooser);
    QTRY_VERIFY(chooser->property("visible").toBool());
    auto *pathField = sceneItem(window->contentItem(), "storageFolderPath");
    QVERIFY(pathField && pathField->isVisible());
    tap(pathField);
    QTRY_VERIFY(pathField->hasActiveFocus());
    QInputMethodEvent input;
    input.setCommitString(destination);
    QCoreApplication::sendEvent(pathField, &input);
    QCOMPARE(pathField->property("text").toString(), destination);
    auto *openPath = sceneItem(window->contentItem(), "storageFolderOpenPath");
    QVERIFY(openPath && openPath->isEnabled());
    tap(openPath);
    auto *select = sceneItem(window->contentItem(), "storageFolderSelect");
    QVERIFY(select);
    QTRY_VERIFY(select->isEnabled());
    tap(select);
    QTRY_VERIFY(!chooser->property("visible").toBool());
    QTRY_VERIFY2(storage.pending(), qPrintable(storage.error()));
    QVERIFY(settings.value(QStringLiteral("storage/pendingMedia")).toBool());
    saveScreenshot(window, QStringLiteral("phone-media-storage-pending.png"));
    const auto cancel = [window] { return sceneItem(window->contentItem(), "cancelScheduledStorage"); };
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
    const double invalid = std::numeric_limits<double>::quiet_NaN();
    capture.startAudio(QPointF(invalid, location.y()));
    QCOMPARE(capture.state(), MediaCapture::Idle);
    QCOMPARE(capture.error(), QStringLiteral("Choose a valid map location."));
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
    const auto start = video ? &MediaCapture::startVideo : &MediaCapture::startPhoto;
    (capture.*start)(QPointF(0, 91), &preview);
    QCOMPARE(capture.state(), MediaCapture::Idle);
    QCOMPARE(capture.error(), QStringLiteral("Choose a valid map location."));
    (capture.*start)(QPointF(0, 0), nullptr);
    QCOMPARE(capture.error(), QStringLiteral("The camera preview is unavailable."));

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
        window->resize(390, 360);
        auto *scroll = item("placeActionsScroll");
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

void MediaNotesTest::autoplaysAudioLibraryRowWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    BundledPlugins plugins(settings);
    const auto source = directory.filePath(QStringLiteral("A.wav"));
    QVERIFY(writeWaveFixture(source, 30000));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(source)));
    const auto corrupt = directory.filePath(QStringLiteral("C.wav"));
    const auto missing = directory.filePath(QStringLiteral("D.wav"));
    QVERIFY(writeFixture(corrupt, "not audio"));
    QVERIFY(writeWaveFixture(missing, 30000));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(corrupt)));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(missing)));
    const auto video = directory.filePath(QStringLiteral("B.webm"));
    QVERIFY(QFile::copy(QFINDTESTDATA("../../fixtures/media-details.webm"), video));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(video)));

    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    openMediaNotesAction(engine, plugins, notes, window);
    if (QTest::currentTestFailed())
        return;
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) { return mediaItem(window, name); };
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "mediaNote-0"));
    QTRY_VERIFY(item("openMediaNote") && item("openMediaNote")->isVisible());
    QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Pause"));
    saveScreenshot(window, QStringLiteral("phone-media-audio-autoplay.png"));
    QVERIFY(tapMediaItem(window, touch, "openMediaNote"));
    const auto longPress = [&](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 200);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto copyDuration = [&](const QString &expected) {
        QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Play"));
        QTRY_VERIFY(item("mediaNoteDuration") && item("mediaNoteDuration")->isVisible());
        auto *detail = item("mediaNoteDuration");
        revealControl(detail);
        QTRY_COMPARE(detail->property("detailValue").toString(), expected);
        QGuiApplication::clipboard()->clear();
        longPress(sceneCenter(detail));
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), expected);
        QCOMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Play"));
    };
    copyDuration(QStringLiteral("00:30"));
    if (QTest::currentTestFailed())
        return;
    auto *player = window->findChild<QMediaPlayer *>(QStringLiteral("mediaNotePlayer"));
    QVERIFY(player);
    auto *duration = item("mediaNoteDuration");
    const auto stalePoint = sceneCenter(duration);
    QVERIFY(player->setProperty("durationNoteId", QStringLiteral("another-note")));
    QVERIFY(!duration->isVisible());
    QVERIFY(duration->property("detailValue").toString().isEmpty());
    QGuiApplication::clipboard()->setText(QStringLiteral("unchanged"));
    longPress(stalePoint);
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("unchanged"));
    QVERIFY(player->setProperty("durationNoteId", QStringLiteral("A.wav")));
    QTRY_COMPARE(duration->property("detailValue").toString(), QStringLiteral("00:30"));
    bool sawLoading = false;
    bool staleDuringLoading = false;
    QObject loadingContext;
    const auto loadingConnection = connect(player, &QMediaPlayer::mediaStatusChanged, &loadingContext,
        [&](QMediaPlayer::MediaStatus status) {
            if (status == QMediaPlayer::LoadingMedia) {
                sawLoading = true;
                staleDuringLoading |= duration->isVisible()
                    || !duration->property("detailValue").toString().isEmpty();
            }
        });
    QVERIFY(tapMediaItem(window, touch, "nextMediaNote"));
    QCOMPARE(item("mediaNotesPage")->property("noteId").toString(), QStringLiteral("B.webm"));
    QTRY_VERIFY(sawLoading);
    QVERIFY(!staleDuringLoading);
    disconnect(loadingConnection);
    copyDuration(QStringLiteral("00:02"));
    if (QTest::currentTestFailed())
        return;
    saveScreenshot(window, QStringLiteral("phone-media-duration-copy.png"));
    QVERIFY(tapMediaItem(window, touch, "previousMediaNote"));
    QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Play"));
    QVERIFY(tapMediaItem(window, touch, "openMediaNote"));
    QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Pause"));
    QVERIFY(tapMediaItem(window, touch, "showAllMediaNotes"));
    QTRY_VERIFY(item("mediaNote-2") && item("mediaNote-2")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "mediaNote-2"));
    QTRY_COMPARE(player->source(), QUrl::fromLocalFile(directory.filePath(QStringLiteral("avnotes/C.wav"))));
    QTRY_COMPARE(player->mediaStatus(), QMediaPlayer::InvalidMedia);
    QTRY_VERIFY(item("mediaPlaybackError") && item("mediaPlaybackError")->isVisible());
    QVERIFY(!item("mediaNoteDuration")->isVisible());
    QVERIFY(item("mediaNoteDuration")->property("detailValue").toString().isEmpty());
    QObject *durationTapHandler = nullptr;
    for (auto *child : item("mediaNoteDuration")->children()) {
        if (child->inherits("QQuickTapHandler")) {
            durationTapHandler = child;
            break;
        }
    }
    QVERIFY(durationTapHandler);
    QGuiApplication::clipboard()->setText(QStringLiteral("unavailable-sentinel"));
    QVERIFY(QMetaObject::invokeMethod(durationTapHandler, "longPressed"));
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("unavailable-sentinel"));
    longPress(stalePoint);
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("unavailable-sentinel"));
    QVERIFY(!item("mediaPlaybackError")->property("text").toString().isEmpty());
    QVERIFY(tapMediaItem(window, touch, "showAllMediaNotes"));
    QTRY_VERIFY(item("mediaNote-3") && item("mediaNote-3")->isVisible());
    QVERIFY(QFile::remove(QDir(directory.filePath(QStringLiteral("avnotes"))).filePath(QStringLiteral("D.wav"))));
    QVERIFY(tapMediaItem(window, touch, "mediaNote-3"));
    QTRY_VERIFY(item("mediaNotesError") && item("mediaNotesError")->isVisible());
    QVERIFY(item("mediaNotesError")->property("text").toString().contains(QStringLiteral("no longer available")));
    QTest::qWait(1000);
    saveScreenshot(window, QStringLiteral("phone-media-audio-error.png"));
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "mediaNote-0"));
    QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Pause"));
    QVERIFY(tapMediaItem(window, touch, "openMediaNote"));
    QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Play"));
    QTRY_VERIFY(!item("mediaPlaybackError")->isVisible());
}

void MediaNotesTest::zoomsMediaPhotoWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    BundledPlugins plugins(settings);
    QImage image(240, 240, QImage::Format_RGB32);
    image.fill(Qt::red);
    for (int y = 0; y < image.height(); ++y)
        for (int x = 120; x < image.width(); ++x)
            image.setPixelColor(x, y, Qt::blue);
    for (const auto &name : {QStringLiteral("A.png"), QStringLiteral("B.png")}) {
        const auto path = directory.filePath(name);
        QVERIFY(image.save(path));
        QVERIFY(notes.importFile(QUrl::fromLocalFile(path)));
    }
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    openMediaNotesAction(engine, plugins, notes, window);
    if (QTest::currentTestFailed())
        return;
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) { return mediaItem(window, name); };
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "mediaNote-0"));
    auto *page = item("mediaNotesPage");
    QVERIFY(page);
    QTRY_COMPARE(page->property("noteId").toString(), QStringLiteral("A.png"));
    QTRY_VERIFY(item("mediaNotePhotoPreview") && item("mediaNotePhotoPreview")->isVisible());
    auto *photo = item("mediaNotePhotoPreview");
    QTRY_COMPARE(photo->property("status").toInt(), 1);
    const auto chromeVisible = [&]() {
        return item("mediaNoteName") && item("mediaNoteName")->isVisible()
            && item("mediaNoteCreated") && item("mediaNoteCreated")->isVisible()
            && item("showAllMediaNotes") && item("showAllMediaNotes")->isVisible();
    };
    QVERIFY(chromeVisible());
    revealControl(photo);
    const auto center = sceneCenter(photo);
    QTest::touchEvent(window, touch).press(0, center - QPoint(30, 0)).press(1, center + QPoint(30, 0));
    QTest::qWait(100);
    QTest::touchEvent(window, touch).move(0, center - QPoint(55, 0)).move(1, center + QPoint(55, 0));
    QTest::qWait(100);
    QTest::touchEvent(window, touch).move(0, center - QPoint(100, 0)).move(1, center + QPoint(100, 0));
    QTest::qWait(100);
    QTest::touchEvent(window, touch).release(0, center - QPoint(100, 0)).release(1, center + QPoint(100, 0));
    QTRY_VERIFY(photo->property("scale").toReal() > 1.1);
    QVERIFY(chromeVisible());
    QVERIFY(photo->property("scale").toReal() <= 3);
    auto *viewport = item("mediaPhotoViewport");
    QVERIFY(viewport);
    const auto drag = [&](int delta) {
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::qWait(100);
        QTest::touchEvent(window, touch).move(0, center + QPoint(0, delta / 2), window);
        QTest::qWait(100);
        QTest::touchEvent(window, touch).move(0, center + QPoint(0, delta), window);
        QTest::qWait(100);
        QTest::touchEvent(window, touch).release(0, center + QPoint(0, delta), window);
    };
    drag(120);
    QTRY_VERIFY(viewport->property("panY").toReal() > 0);
    QVERIFY(viewport->property("panY").toReal() <= viewport->property("maxPanY").toReal());
    saveScreenshot(window, QStringLiteral("phone-media-photo-zoom.png"));
    drag(-120);
    QTRY_VERIFY(viewport->property("panY").toReal() < 0);
    QVERIFY(viewport->property("panY").toReal() >= -viewport->property("maxPanY").toReal());
    QVERIFY(tapMediaItem(window, touch, "nextMediaNote"));
    QTRY_COMPARE(page->property("noteId").toString(), QStringLiteral("B.png"));
    QTRY_COMPARE(photo->property("scale").toReal(), 1.0);
    QTRY_COMPARE(viewport->property("panY").toReal(), 0.0);
    QTRY_COMPARE(photo->property("status").toInt(), 1);
    QTRY_VERIFY(chromeVisible());
    const QPoint offCenter = center + QPoint(0, 60);
    const QPointF tappedImagePoint = photo->mapFromScene(offCenter);
    for (int i = 0; i < 2; ++i) {
        QTest::touchEvent(window, touch).press(0, offCenter, window);
        QTest::touchEvent(window, touch).release(0, offCenter, window);
        QTest::qWait(80);
    }
    QVERIFY(photo->property("scale").toReal() > 1.0);
    QVERIFY(photo->property("scale").toReal() < 3.0);
    QTRY_COMPARE(photo->property("scale").toReal(), 3.0);
    QVERIFY(chromeVisible());
    QTRY_VERIFY(viewport->property("panY").toReal() < 0);
    QVERIFY(viewport->property("panY").toReal() >= -viewport->property("maxPanY").toReal());
    const QPointF focusedPoint = photo->mapToScene(tappedImagePoint);
    QVERIFY2(QLineF(focusedPoint, center).length() < 3.0, "Tapped image point should be centered when not clamped");
    saveScreenshot(window, QStringLiteral("phone-media-photo-double-tap.png"));
    QTest::qWait(400);
    for (int i = 0; i < 2; ++i) {
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::touchEvent(window, touch).release(0, center, window);
        QTest::qWait(80);
    }
    QTRY_COMPARE(photo->property("scale").toReal(), 1.0);
    QTRY_COMPARE(viewport->property("panY").toReal(), 0.0);
    QTest::qWait(400);
    for (int i = 0; i < 2; ++i) {
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::touchEvent(window, touch).release(0, center, window);
        QTest::qWait(80);
    }
    QVERIFY(photo->property("scale").toReal() > 1.0);
    QVERIFY(tapMediaItem(window, touch, "previousMediaNote"));
    QTRY_COMPARE(photo->property("scale").toReal(), 1.0);
    QTest::qWait(450);
    QCOMPARE(photo->property("scale").toReal(), 1.0);
    auto *animation = window->findChild<QObject *>(QStringLiteral("mediaPhotoZoomAnimation"));
    QVERIFY(animation);
    const auto doubleTap = [&]() {
        for (int i = 0; i < 2; ++i) {
            QTest::touchEvent(window, touch).press(0, center, window);
            QTest::touchEvent(window, touch).release(0, center, window);
            QTest::qWait(80);
        }
    };
    QTest::qWait(400);
    doubleTap();
    QVERIFY(animation->property("running").toBool());
    QTest::touchEvent(window, touch).press(0, center, window);
    QTest::touchEvent(window, touch).move(0, center + QPoint(0, 40), window);
    QTest::qWait(40);
    QTest::touchEvent(window, touch).move(0, center + QPoint(0, 80), window);
    QTest::touchEvent(window, touch).release(0, center + QPoint(0, 80), window);
    QTRY_VERIFY(!animation->property("running").toBool());
    QVERIFY(photo->property("scale").toReal() < 3.0);
    saveScreenshot(window, QStringLiteral("phone-media-photo-drag-interrupt.png"));
    QVERIFY(tapMediaItem(window, touch, "nextMediaNote"));
    QTRY_COMPARE(photo->property("scale").toReal(), 1.0);
    QTest::qWait(400);
    doubleTap();
    QVERIFY(animation->property("running").toBool());
    QTest::touchEvent(window, touch).press(0, center - QPoint(30, 0)).press(1, center + QPoint(30, 0));
    QTest::touchEvent(window, touch).move(0, center - QPoint(55, 0)).move(1, center + QPoint(55, 0));
    QTest::qWait(40);
    QTest::touchEvent(window, touch).move(0, center - QPoint(75, 0)).move(1, center + QPoint(75, 0));
    QTest::touchEvent(window, touch).release(0, center - QPoint(75, 0)).release(1, center + QPoint(75, 0));
    QTRY_VERIFY(!animation->property("running").toBool());
    QVERIFY(photo->property("scale").toReal() >= 1.0);
    QVERIFY(photo->property("scale").toReal() <= 3.0);
    QVERIFY(tapMediaItem(window, touch, "previousMediaNote"));
    QTRY_COMPARE(photo->property("scale").toReal(), 1.0);
    QTest::qWait(400);
    doubleTap();
    QTRY_COMPARE(photo->property("scale").toReal(), 3.0);
    saveScreenshot(window, QStringLiteral("phone-media-before-dismiss-zoom.png"));
    QQuickItem *allNotes = nullptr;
    for (auto *candidate : window->findChildren<QQuickItem *>()) {
        if (candidate->property("text").toString() == QStringLiteral("All notes") && candidate->isVisible()) {
            allNotes = candidate;
            break;
        }
    }
    QVERIFY(allNotes);
    revealControl(allNotes);
    const auto backPoint = sceneCenter(allNotes);
    QTest::touchEvent(window, touch).press(0, backPoint, window);
    QTest::touchEvent(window, touch).release(0, backPoint, window);
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "mediaNote-0"));
    QTRY_VERIFY(photo->isVisible());
    QTRY_COMPARE(photo->property("status").toInt(), 1);
    QTRY_COMPARE(photo->property("scale").toReal(), 1.0);
    QTRY_COMPARE(viewport->property("panY").toReal(), 0.0);
    saveScreenshot(window, QStringLiteral("phone-media-reopen-reset.png"));
}

void MediaNotesTest::reportsPhotoLibraryFailuresWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    BundledPlugins plugins(settings);
    const auto valid = directory.filePath(QStringLiteral("A.png"));
    QImage image(20, 20, QImage::Format_RGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(valid));
    const auto corrupt = directory.filePath(QStringLiteral("B.png"));
    const auto missing = directory.filePath(QStringLiteral("C.png"));
    QVERIFY(writeFixture(corrupt, "not a photo"));
    QVERIFY(image.save(missing));
    for (const auto &path : {valid, corrupt, missing})
        QVERIFY(notes.importFile(QUrl::fromLocalFile(path)));
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    openMediaNotesAction(engine, plugins, notes, window);
    if (QTest::currentTestFailed())
        return;
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) { return mediaItem(window, name); };
    QTRY_VERIFY(item("mediaNote-1") && item("mediaNote-1")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "mediaNote-1"));
    QTRY_VERIFY(item("mediaPhotoError") && item("mediaPhotoError")->isVisible());
    QTest::qWait(500);
    saveScreenshot(window, QStringLiteral("phone-media-photo-error.png"));
    QVERIFY(tapMediaItem(window, touch, "showAllMediaNotes"));
    QTRY_VERIFY(item("mediaNote-2") && item("mediaNote-2")->isVisible());
    QVERIFY(QFile::remove(directory.filePath(QStringLiteral("avnotes/C.png"))));
    QVERIFY(tapMediaItem(window, touch, "mediaNote-2"));
    QTRY_VERIFY(item("mediaNotesError") && item("mediaNotesError")->isVisible());
    QVERIFY(item("mediaNotesError")->property("text").toString().contains(QStringLiteral("no longer available")));
    QVERIFY(!item("mediaPhotoError") || !item("mediaPhotoError")->isVisible());
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    QTest::qWait(500);
    QVERIFY(tapMediaItem(window, touch, "mediaNote-0"));
    auto *page = window->findChild<QObject *>(QStringLiteral("mediaNotesPage"));
    QVERIFY(page);
    QTRY_COMPARE(page->property("noteId").toString(), QStringLiteral("A.png"));
    QTRY_VERIFY(item("mediaNotePhotoPreview") && item("mediaNotePhotoPreview")->isVisible());
    QTRY_VERIFY(!item("mediaPhotoError")->isVisible());
    QTRY_COMPARE(item("mediaNotePhotoPreview")->property("status").toInt(), 1);
    auto *nameDetail = item("mediaNoteName");
    QVERIFY(nameDetail && nameDetail->isVisible());
    QCOMPARE(nameDetail->property("detailValue").toString(), QStringLiteral("A"));
    revealControl(nameDetail);
    QGuiApplication::clipboard()->setText(QStringLiteral("sentinel"));
    const auto namePoint = sceneCenter(nameDetail);
    QTest::touchEvent(window, touch).press(0, namePoint, window);
    QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 200);
    QTest::touchEvent(window, touch).release(0, namePoint, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("A"));
    saveScreenshot(window, QStringLiteral("phone-media-copy-name.png"));
    auto *created = item("mediaNoteCreated");
    QVERIFY(created && created->isVisible());
    revealControl(created);
    QGuiApplication::clipboard()->clear();
    const auto createdPoint = sceneCenter(created);
    QTest::touchEvent(window, touch).press(0, createdPoint, window);
    QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 200);
    QTest::touchEvent(window, touch).release(0, createdPoint, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), created->property("detailValue").toString());
    QVERIFY(!QGuiApplication::clipboard()->text().isEmpty());
    saveScreenshot(window, QStringLiteral("phone-media-copy-created.png"));
    for (const char *name : {"mediaNoteDetails", "mediaNoteSize"}) {
        auto *detail = item(name);
        QVERIFY(detail && detail->isVisible());
        revealControl(detail);
        QGuiApplication::clipboard()->clear();
        const auto point = sceneCenter(detail);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 200);
        QTest::touchEvent(window, touch).release(0, point, window);
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), detail->property("detailValue").toString());
        QVERIFY(!QGuiApplication::clipboard()->text().isEmpty());
    }
    saveScreenshot(window, QStringLiteral("phone-media-copy-format-size.png"));
    auto *resolution = item("mediaNoteResolution");
    QVERIFY(resolution && resolution->isVisible());
    revealControl(resolution);
    QGuiApplication::clipboard()->clear();
    const auto resolutionPoint = sceneCenter(resolution);
    QTest::touchEvent(window, touch).press(0, resolutionPoint, window);
    QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 200);
    QTest::touchEvent(window, touch).release(0, resolutionPoint, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("20 × 20"));
    saveScreenshot(window, QStringLiteral("phone-media-copy-resolution.png"));
    QVERIFY(QFile::remove(directory.filePath(QStringLiteral("avnotes/A.png"))));
    QVERIFY(tapMediaItem(window, touch, "saveMediaNoteCopy"));
    QTRY_VERIFY(item("mediaNotesError") && item("mediaNotesError")->isVisible());
    QVERIFY(item("mediaNotesError")->property("text").toString().contains(QStringLiteral("no longer available")));
    auto *picker = window->findChild<QObject *>(QStringLiteral("saveMediaNotePicker"));
    QVERIFY(picker);
    QVERIFY(!picker->property("visible").toBool());
    saveScreenshot(window, QStringLiteral("phone-media-copy-missing.png"));
}

void MediaNotesTest::selectsMediaWithLongPress()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    BundledPlugins plugins(settings);
    for (const auto &name : {QStringLiteral("A.wav"), QStringLiteral("B.wav")}) {
        const auto path = directory.filePath(name);
        QVERIFY(writeWaveFixture(path, 2000));
        QVERIFY(notes.importFile(QUrl::fromLocalFile(path)));
    }
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    openMediaNotesAction(engine, plugins, notes, window);
    if (QTest::currentTestFailed())
        return;
    const auto item = [window](const char *name) { return mediaItem(window, name); };
    const auto text = [&](const char *name) {
        auto *control = item(name);
        return control ? control->property("text").toString() : QString();
    };
    const auto selection = [&] { return item("deleteMediaSelection"); };
    auto *touch = QTest::createTouchDevice();
    const auto gesture = [&](const char *name, bool hold) {
        auto *control = item(name);
        if (!control || !control->isVisible())
            return false;
        revealControl(control);
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        if (hold)
            QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 200);
        QTest::touchEvent(window, touch).release(0, point, window);
        return true;
    };
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    auto *description = item("mediaNoteDescription-0");
    QVERIFY(description && description->isVisible());
    const auto dateFirst = description->property("text").toString();
    QVERIFY(dateFirst.contains(QStringLiteral(" • ")));
    notes.setSortMode(MediaNotes::SizeAscending);
    const auto pieces = dateFirst.split(QStringLiteral(" • "));
    QCOMPARE(pieces.size(), 2);
    QTRY_COMPARE(text("mediaNoteDescription-0"), pieces.at(1) + QStringLiteral(" • ") + pieces.at(0));
    saveScreenshot(window, QStringLiteral("phone-media-list-description.png"));
    notes.setSortMode(MediaNotes::LongestFirst);
    QTRY_COMPARE(notes.details(QStringLiteral("A.wav")).value(QStringLiteral("duration")).toLongLong(), 2000);
    QTRY_VERIFY(text("mediaNoteDescription-0").startsWith(QStringLiteral("00:02 • ")));
    saveScreenshot(window, QStringLiteral("phone-media-list-duration.png"));
    QTRY_VERIFY(item("mediaNote-1") && item("mediaNote-1")->isVisible());
    const auto firstTitle = text("mediaNote-0");
    const auto secondTitle = text("mediaNote-1");
    QVERIFY(!firstTitle.isNull() && !secondTitle.isNull() && firstTitle != secondTitle);
    QVERIFY(gesture("mediaNote-0", true));
    QTRY_VERIFY(selection() && selection()->isVisible());
    QVERIFY(selection()->isEnabled());
    QVERIFY(text("mediaNote-0").contains(QStringLiteral("☑")));
    QCOMPARE(text("mediaNote-0"), QStringLiteral("☑ ") + firstTitle);
    QCOMPARE(text("mediaNote-1"), QStringLiteral("☐ ") + secondTitle);
    QVERIFY(!item("openMediaNote") || !item("openMediaNote")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-media-long-press.png"));
    QVERIFY(gesture("mediaNote-0", true));
    QTRY_VERIFY(selection() && !selection()->isEnabled());
    QVERIFY(gesture("mediaNote-1", false));
    QTRY_VERIFY(selection() && selection()->isEnabled());
    QCOMPARE(text("mediaNote-0"), QStringLiteral("☐ ") + firstTitle);
    QCOMPARE(text("mediaNote-1"), QStringLiteral("☑ ") + secondTitle);
    QVERIFY(gesture("selectMediaNotes", false));
    QTRY_VERIFY(selection() && !selection()->isVisible());
    QVERIFY(gesture("mediaNotesGridView", false));
    QTRY_VERIFY(notes.gridView());
    QVERIFY(gesture("mediaNote-1", true));
    QTRY_VERIFY(selection() && selection()->isVisible() && selection()->isEnabled());
    QVERIFY(text("mediaNote-1").contains(QStringLiteral("☑")));
    QVERIFY(!item("openMediaNote") || !item("openMediaNote")->isVisible());
    QVERIFY(gesture("selectMediaNotes", false));
    QTRY_VERIFY(selection() && !selection()->isVisible());
    QVERIFY(gesture("mediaNotesGridView", false));
    QTRY_VERIFY(!notes.gridView());
    const auto video = QFINDTESTDATA("../../fixtures/media-details.webm");
    QVERIFY(!video.isEmpty());
    QVERIFY(notes.importFile(QUrl::fromLocalFile(video)));
    const auto hourPath = directory.filePath(QStringLiteral("Hour.wav"));
    QVERIFY(writeWaveFixture(hourPath, 3602000));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(hourPath)));
    QTRY_COMPARE(notes.details(QStringLiteral("Hour.wav")).value(QStringLiteral("duration")).toLongLong(), 3602000);
    QTRY_COMPARE(notes.details(QStringLiteral("media-details.webm")).value(QStringLiteral("duration")).toLongLong(), 2000);
    QTRY_VERIFY(text("mediaNoteDescription-0").startsWith(QStringLiteral("1:00:02 • ")));
    bool videoDisplayed = false;
    for (int i = 0; i < notes.notes().size(); ++i) {
        if (notes.notes().at(i).toMap().value(QStringLiteral("id")).toString() == QStringLiteral("media-details.webm")) {
            const auto name = QStringLiteral("mediaNoteDescription-%1").arg(i);
            QTRY_VERIFY(text(qPrintable(name)).startsWith(QStringLiteral("00:02 • ")));
            videoDisplayed = true;
        }
    }
    QVERIFY(videoDisplayed);
    saveScreenshot(window, QStringLiteral("phone-media-video-hour-duration.png"));
}

void MediaNotesTest::reportsPartialMediaDeletionWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    const auto library = directory.filePath(QStringLiteral("avnotes"));
    MediaNotes notes(library, settings, profiles);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    notes.setFavorites(&favorites);
    BundledPlugins plugins(settings);
    for (const auto &name : {QStringLiteral("A.jpg"), QStringLiteral("B.jpg")}) {
        const auto source = directory.filePath(name);
        QVERIFY(writeFixture(source, "photo"));
        QVERIFY(notes.importFile(QUrl::fromLocalFile(source)));
    }
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    openMediaNotesAction(engine, plugins, notes, window, &favorites);
    if (QTest::currentTestFailed())
        return;
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) { return mediaItem(window, name); };
    QVERIFY(favorites.add(QStringLiteral("Bridge"), QStringLiteral("Trip"), QPointF(1, 2)));
    QVERIFY(notes.attachToFavorite(QStringLiteral("A.jpg"), 0, favorites.favoriteDetails(0)));
    QTRY_VERIFY(item("mediaNoteAttachment-0") && item("mediaNoteAttachment-0")->isVisible());
    QCOMPARE(item("mediaNoteAttachment-0")->property("text").toString(), QStringLiteral("Bridge"));
    QVERIFY(favorites.add(QStringLiteral("Spring"), QStringLiteral("Trip"), QPointF(3, 4)));
    QVERIFY(notes.attachToFavorite(QStringLiteral("A.jpg"), 1, favorites.favoriteDetails(1)));
    QTRY_COMPARE(item("mediaNoteAttachment-0")->property("text").toString(), QStringLiteral("Spring +1"));
    saveScreenshot(window, QStringLiteral("phone-media-attachment-list.png"));
    QVERIFY(tapMediaItem(window, touch, "mediaNote-0"));
    QTRY_VERIFY(item("showAllMediaNotes") && item("showAllMediaNotes")->isVisible());
    QTRY_VERIFY(item("mediaNoteDetails") && item("mediaNoteDetails")->property("text").toString() == QStringLiteral("Format: JPEG"));
    saveScreenshot(window, QStringLiteral("phone-media-jpeg-format.png"));
    QVERIFY(tapMediaItem(window, touch, "showAllMediaNotes"));
    QTRY_VERIFY(item("mediaNoteAttachment-0") && item("mediaNoteAttachment-0")->isVisible());
    QTest::qWait(500); // Allow the scrollable page to settle after returning from details.
    const auto attached = notes.attachedFavorites(QStringLiteral("A.jpg"));
    QVERIFY(notes.detachFromFavorite(QStringLiteral("A.jpg"), attached.last().toMap().value(QStringLiteral("id")).toString()));
    QTRY_COMPARE(item("mediaNoteAttachment-0")->property("text").toString(), QStringLiteral("Bridge"));
    QTRY_VERIFY(item("selectMediaNotes") && item("selectMediaNotes")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "selectMediaNotes"));
    QTRY_VERIFY(item("selectAllMediaNotes") && item("selectAllMediaNotes")->isVisible());
    QTest::qWait(100); // Let selection controls complete their layout before touching them.
    QSignalSpy selectAllClicked(item("selectAllMediaNotes"), SIGNAL(clicked()));
    QVERIFY(tapMediaItem(window, touch, "selectAllMediaNotes"));
    QTRY_COMPARE(selectAllClicked.size(), 1);
    QTRY_VERIFY(item("deleteMediaSelection") && item("deleteMediaSelection")->isEnabled());
    const auto third = directory.filePath(QStringLiteral("C.jpg"));
    QVERIFY(writeFixture(third, "photo"));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(third)));
    QCOMPARE(notes.notes().size(), 3);
    QVERIFY(!item("mediaNote-2") || !item("mediaNote-2")->isVisible());
    QVERIFY(QFile::remove(QDir(library).filePath(QStringLiteral("A.jpg"))));
    QVERIFY(tapMediaItem(window, touch, "shareMediaSelection"));
    QTRY_VERIFY(item("mediaNotesError") && item("mediaNotesError")->isVisible());
    QVERIFY(item("mediaNotesError")->property("text").toString().contains(QStringLiteral("no longer available")));
    QVERIFY(item("shareMediaSelection")->isEnabled());
    QVERIFY(item("deleteMediaSelection")->isEnabled());
    QTest::qWait(1000); // Allow the inline error's reveal animation to finish.
    saveScreenshot(window, QStringLiteral("phone-media-share-missing.png"));
    QVERIFY(tapMediaItem(window, touch, "deleteMediaSelection"));
    QTRY_VERIFY(item("confirmDeleteMediaSelection") && item("confirmDeleteMediaSelection")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "confirmDeleteMediaSelection"));
    QTRY_VERIFY(!QFileInfo::exists(QDir(library).filePath(QStringLiteral("B.jpg"))));
    QTRY_VERIFY(!favorites.hasMediaLink(QUrl(QStringLiteral("osmand://media/A.jpg"))));
    QTRY_VERIFY(!item("deleteMediaSelection") || !item("deleteMediaSelection")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-media-stale-delete.png"));
    auto *back = window->findChild<QObject *>(QStringLiteral("mediaNotesBackAction"));
    QVERIFY(back);
    QCOMPARE(back->property("text").toString(), QStringLiteral("Back to map"));
    QVERIFY(item("selectMediaNotes") && item("selectMediaNotes")->isVisible());
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    QCOMPARE(notes.notes().size(), 1);
    QCOMPARE(notes.notes().first().toMap().value(QStringLiteral("id")).toString(), QStringLiteral("C.jpg"));
    QCOMPARE(item("mediaNote-0")->property("text").toString(), QStringLiteral("C"));
    saveScreenshot(window, QStringLiteral("phone-media-selection-back.png"));

    const auto fourth = directory.filePath(QStringLiteral("D.jpg"));
    QVERIFY(writeFixture(fourth, "photo"));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(fourth)));
    QVERIFY(notes.attachToFavorite(QStringLiteral("C.jpg"), 0, favorites.favoriteDetails(0)));
    const auto favoritesPath = directory.filePath(QStringLiteral("favorites.gpx"));
    const auto savedFavorites = directory.filePath(QStringLiteral("favorites-saved.gpx"));
    QVERIFY(QFile::rename(favoritesPath, savedFavorites));
    QVERIFY(QDir().mkdir(favoritesPath));
    QVERIFY(tapMediaItem(window, touch, "selectMediaNotes"));
    QTRY_VERIFY(item("selectAllMediaNotes") && item("selectAllMediaNotes")->isVisible());
    QTest::qWait(100); // Allow the newly visible selection actions to finish layout.
    auto *page = item("mediaNotesPage");
    QVERIFY(page);
    QCOMPARE(page->property("selectedIds").toList().size(), 0);
    QSignalSpy secondSelectAllClicked(item("selectAllMediaNotes"), SIGNAL(clicked()));
    saveScreenshot(window, QStringLiteral("phone-media-second-selection-before.png"));
    QVERIFY(tapMediaItem(window, touch, "selectAllMediaNotes"));
    QTRY_COMPARE(secondSelectAllClicked.size(), 1);
    QTRY_COMPARE(page->property("selectedIds").toList().size(), 2);
    QTRY_VERIFY(item("deleteMediaSelection") && item("deleteMediaSelection")->isEnabled());
    QVERIFY(tapMediaItem(window, touch, "deleteMediaSelection"));
    QTRY_VERIFY(item("confirmDeleteMediaSelection") && item("confirmDeleteMediaSelection")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "confirmDeleteMediaSelection"));
    QTRY_VERIFY(!QFileInfo::exists(QDir(library).filePath(QStringLiteral("D.jpg"))));
    QVERIFY(QFileInfo::exists(QDir(library).filePath(QStringLiteral("C.jpg"))));
    QTRY_VERIFY(item("mediaNotesError") && item("mediaNotesError")->isVisible());
    QVERIFY(item("mediaNotesError")->property("text").toString().contains(QStringLiteral("C.jpg")));
    QVERIFY(favorites.hasMediaLink(QUrl(QStringLiteral("osmand://media/C.jpg"))));
    saveScreenshot(window, QStringLiteral("phone-media-partial-delete-failure.png"));
    QVERIFY(QDir().rmdir(favoritesPath));
    QVERIFY(QFile::rename(savedFavorites, favoritesPath));
    QVERIFY(tapMediaItem(window, touch, "deleteMediaSelection"));
    QTRY_VERIFY(item("confirmDeleteMediaSelection") && item("confirmDeleteMediaSelection")->isVisible());
    QVERIFY(tapMediaItem(window, touch, "confirmDeleteMediaSelection"));
    QTRY_VERIFY(!QFileInfo::exists(QDir(library).filePath(QStringLiteral("C.jpg"))));
    QVERIFY(!Favorites(favoritesPath).hasMediaLink(QUrl(QStringLiteral("osmand://media/C.jpg"))));
}
