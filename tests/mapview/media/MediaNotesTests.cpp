#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "settings/ApplicationProfiles.h"
#include "plugins/BundledPlugins.h"
#include "places/Favorites.h"
#include "map/MapView.h"
#include "location/MapLocation.h"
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

namespace {
bool writeFixture(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size() && file.flush();
}

bool showsMediaPin(QQuickWindow *window)
{
    const auto frame = mapImage(window).convertToFormat(QImage::Format_RGB32);
    int pixels = 0;
    for (int y = 0; y < frame.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(frame.constScanLine(y));
        for (int x = 0; x < frame.width(); ++x) {
            if (line[x] == qRgb(102, 67, 165) && ++pixels >= 20)
                return true;
        }
    }
    return false;
}
}

void MapViewTest::managesMediaNotes()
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

    const auto importWave = [&](const QString &name, int milliseconds) {
        QByteArray wave;
        const quint32 dataSize = 16 * milliseconds;
        QDataStream out(&wave, QIODevice::WriteOnly);
        out.setByteOrder(QDataStream::LittleEndian);
        out.writeRawData("RIFF", 4);
        out << quint32(36 + dataSize);
        out.writeRawData("WAVEfmt ", 8);
        out << quint32(16) << quint16(1) << quint16(1) << quint32(8000)
            << quint32(16000) << quint16(2) << quint16(16);
        out.writeRawData("data", 4);
        out << dataSize;
        wave.append(QByteArray(dataSize, '\0'));
        const auto path = directory.filePath(name);
        return writeFixture(path, wave) && notes.importFile(QUrl::fromLocalFile(path));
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

void MapViewTest::migratesMediaLibrary()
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

void MapViewTest::selectsMediaStorageWithTouch()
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
    engine.setInitialProperties({{QStringLiteral("storageLocation"), QVariant::fromValue(&storage)},
                                 {QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("firstRun"), true},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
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
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("mediaNotes"), QVariant::fromValue(&notes)},
                                 {QStringLiteral("mediaCapture"), QVariant::fromValue(&capture)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) {
        auto *control = item(name);
        QVERIFY(control && control->isVisible());
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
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
    QVERIFY(!item("recordAudioNoteAtPlace") || !item("recordAudioNoteAtPlace")->isVisible());
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.audionotes"), true));
    QTRY_VERIFY(item("recordAudioNoteAtPlace") && item("recordAudioNoteAtPlace")->isVisible());
    window->grabWindow();
    tap("recordAudioNoteAtPlace");
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("startAudioNote") && item("startAudioNote")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-start-audio-note.png"));

    if (device.isNull()) {
        tap("startAudioNote");
        QTRY_COMPARE(capture.state(), MediaCapture::Idle);
        QTRY_COMPARE(capture.error(), QStringLiteral("No microphone is available."));
        QVERIFY(notes.notes().isEmpty());
        tap("cancelAudioNote");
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
    tap("startAudioNote");
    QTRY_VERIFY2(capture.state() == MediaCapture::Recording, qPrintable(capture.error()));
    QTRY_VERIFY(capture.duration() >= 5000);
    saveScreenshot(window, QStringLiteral("phone-recording-audio-note.png"));
    QTRY_VERIFY(item("saveAudioNote") && item("saveAudioNote")->isEnabled());
    tap("saveAudioNote");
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
    tap("mediaNote-0");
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
    tap("openMediaNote");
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
    tap("openMediaNote");
    QTRY_VERIFY(sameActivePlayer() && player->playbackState() == QMediaPlayer::PlayingState);
    QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Pause"));
    QTRY_VERIFY(sameActivePlayer() && player->position() > pausedPosition);
}

void MapViewTest::recordsAudioNoteWithTouch()
{
    exerciseAudioNoteWithTouch(QAudioDevice());
}

void MapViewTest::recordsSyntheticAudioNoteWithTouch()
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
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                 {QStringLiteral("mediaNotes"), QVariant::fromValue(&notes)},
                                 {QStringLiteral("mediaCapture"), QVariant::fromValue(&capture)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) {
        auto *control = item(name);
        QVERIFY(control && control->isVisible());
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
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
    tap(contextAction);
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
    tap(startAction);
    QTRY_COMPARE(startClicked.size(), 1);
    QTRY_COMPARE(capture.error(), QStringLiteral("No camera is available."));
    QCOMPARE(capture.state(), MediaCapture::Idle);
    QTRY_VERIFY(item("mediaCaptureError") && item("mediaCaptureError")->isVisible());
    saveScreenshot(window, video ? QStringLiteral("phone-video-no-camera.png")
                                 : QStringLiteral("phone-photo-no-camera.png"));
    tap("cancelAudioNote");
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(saved.isEmpty());
    QVERIFY(notes.notes().isEmpty());
    QVERIFY(!QFileInfo::exists(libraryPath));
}

void MapViewTest::placeActionsTransitionControl_data()
{
    QTest::addColumn<int>("mode");
    QTest::newRow("active-drag") << 0;
    QTest::newRow("dismiss-held-touch") << 1;
    QTest::newRow("animated-transition") << 2;
}

void MapViewTest::placeActionsTransitionControl()
{
    QFETCH(int, mode);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    auto *panel = window->findChild<QObject *>(QStringLiteral("placePanel"));
    auto *sheet = window->findChild<QObject *>(QStringLiteral("placeActionsSheet"));
    auto *drag = window->findChild<QObject *>(QStringLiteral("testMapDragHandler"));
    QVERIFY(map && panel && sheet && drag);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    auto *touch = QTest::createTouchDevice();
    const QPoint center(195, 360);
    QTest::touchEvent(window, touch).press(0, center, window);
    QTest::touchEvent(window, touch).release(0, center, window);
    QTRY_VERIFY(panel->property("opened").toBool());
    QTest::qWait(500);
    if (mode == 0) {
        const QPoint start(195, 150);
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 5; ++step) {
            QTest::qWait(30);
            QTest::touchEvent(window, touch).move(0, start + QPoint(0, step * 20), window);
        }
        QTRY_VERIFY(drag->property("active").toBool());
        QVERIFY(QMetaObject::invokeMethod(sheet, "open"));
        QTRY_VERIFY(sheet->property("visible").toBool());
        QTest::qWait(1000);
        const auto settled = map->center();
        for (int step = 6; step <= 10; ++step) {
            QTest::qWait(30);
            QTest::touchEvent(window, touch).move(0, start + QPoint(0, step * 20), window);
        }
        QTest::touchEvent(window, touch).release(0, start + QPoint(0, 200), window);
        QTRY_VERIFY(!drag->property("active").toBool());
        QTest::qWait(800);
        QCOMPARE(map->center(), settled);
        QVERIFY(sheet->property("visible").toBool());
    } else {
        if (mode == 2) {
            QQmlComponent transition(&engine);
            transition.setData("import QtQuick\nTransition { NumberAnimation { property: 'opacity'; duration: 1500; from: 0; to: 1 } }", QUrl());
            QObject *enter = transition.create();
            QVERIFY2(enter, qPrintable(transition.errorString()));
            enter->setParent(sheet);
            QVERIFY(sheet->setProperty("enter", QVariant::fromValue(enter)));
            QQmlComponent exitTransition(&engine);
            exitTransition.setData("import QtQuick\nTransition { NumberAnimation { property: 'opacity'; duration: 1500; from: 1; to: 0 } }", QUrl());
            QObject *exit = exitTransition.create();
            QVERIFY2(exit, qPrintable(exitTransition.errorString()));
            exit->setParent(sheet);
            QVERIFY(sheet->setProperty("exit", QVariant::fromValue(exit)));
            QVERIFY(sheet->setProperty("closePolicy", 0));
        }
        QVERIFY(QMetaObject::invokeMethod(sheet, "open"));
        QVERIFY(sheet->property("visible").toBool());
        if (mode == 2) {
            QVERIFY(!sheet->property("opened").toBool());
            QVERIFY(!drag->property("enabled").toBool());
            const auto openingCenter = map->center();
            const QPoint inside(195, 40);
            QTest::touchEvent(window, touch).press(0, inside, window);
            for (int step = 1; step <= 4; ++step) {
                QTest::qWait(30);
                QTest::touchEvent(window, touch).move(0, inside + QPoint(0, -step * 20), window);
                QVERIFY(sheet->property("visible").toBool());
                QVERIFY(!sheet->property("opened").toBool());
                QCOMPARE(map->center(), openingCenter);
            }
            QTest::touchEvent(window, touch).release(0, inside + QPoint(0, -80), window);
        }
        QTRY_VERIFY_WITH_TIMEOUT(sheet->property("opened").toBool(), 5000);
        const auto before = map->center();
        const auto priorLocation = panel->property("location");
        const QPoint outside(195, 40);
        QTest::touchEvent(window, touch).press(0, outside, window);
        if (mode == 2) {
            QVERIFY(QMetaObject::invokeMethod(sheet, "close"));
            QVERIFY(sheet->property("visible").toBool());
            QVERIFY(!sheet->property("opened").toBool());
            QVERIFY(!drag->property("enabled").toBool());
        }
        for (int step = 1; step <= 8; ++step) {
            QTest::qWait(30);
            QTest::touchEvent(window, touch).move(0, outside + QPoint(0, step * 20), window);
            if (mode == 2) {
                QVERIFY(sheet->property("visible").toBool());
                QVERIFY(!sheet->property("opened").toBool());
                QCOMPARE(map->center(), before);
            }
        }
        QTest::touchEvent(window, touch).release(0, outside + QPoint(0, 160), window);
        QTRY_VERIFY(!drag->property("active").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(!sheet->property("visible").toBool(), 5000);
        QTest::qWait(800);
        QCOMPARE(map->center(), before);
        QCOMPARE(panel->property("location"), priorLocation);
        QVERIFY(panel->property("opened").toBool());
    }
}

void MapViewTest::placeActionsHeldGesture_data()
{
    QTest::addColumn<bool>("pinching");
    QTest::addColumn<bool>("dismissFirst");
    QTest::addColumn<bool>("move");
    QTest::newRow("drag-idle-open") << false << false << false;
    QTest::newRow("drag-move-open") << false << false << true;
    QTest::newRow("drag-idle-dismissed") << false << true << false;
    QTest::newRow("drag-move-dismissed") << false << true << true;
    QTest::newRow("pinch-idle-open") << true << false << false;
    QTest::newRow("pinch-move-open") << true << false << true;
    QTest::newRow("pinch-idle-dismissed") << true << true << false;
    QTest::newRow("pinch-move-dismissed") << true << true << true;
}

void MapViewTest::placeActionsHeldGesture()
{
    QFETCH(bool, pinching);
    QFETCH(bool, dismissFirst);
    QFETCH(bool, move);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    auto *panel = window->findChild<QObject *>(QStringLiteral("placePanel"));
    auto *sheet = window->findChild<QObject *>(QStringLiteral("placeActionsSheet"));
    auto *drag = window->findChild<QObject *>(QStringLiteral("testMapDragHandler"));
    auto *pinch = window->findChild<QObject *>(QStringLiteral("testMapPinchHandler"));
    QVERIFY(map && panel && sheet && drag && pinch);
    QSignalSpy showSpy(sheet, SIGNAL(aboutToShow()));
    QVERIFY(showSpy.isValid());
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    auto *touch = QTest::createTouchDevice();
    const QPoint center(195, 360), origin(195, 150);
    QTest::touchEvent(window, touch).press(0, center, window);
    QTest::touchEvent(window, touch).release(0, center, window);
    QTRY_VERIFY(panel->property("opened").toBool());
    QTest::qWait(500);
    if (pinching) {
        QTest::touchEvent(window, touch).press(0, origin - QPoint(30, 0), window)
                .press(1, origin + QPoint(30, 0), window);
        for (int step = 1; step <= 5; ++step) {
            QTest::qWait(30);
            QTest::touchEvent(window, touch).move(0, origin - QPoint(30 + step * 8, 0), window)
                    .move(1, origin + QPoint(30 + step * 8, 0), window);
        }
        QTRY_VERIFY(pinch->property("active").toBool());
    } else {
        QTest::touchEvent(window, touch).press(0, origin, window);
        for (int step = 1; step <= 5; ++step) {
            QTest::qWait(30);
            QTest::touchEvent(window, touch).move(0, origin + QPoint(0, step * 20), window);
        }
        QTRY_VERIFY(drag->property("active").toBool());
    }
    QVERIFY(QMetaObject::invokeMethod(sheet, "open"));
    QTRY_VERIFY(sheet->property("visible").toBool());
    QTRY_VERIFY(sheet->property("opened").toBool());
    QCOMPARE(showSpy.size(), 1);
    if (dismissFirst) {
        QVERIFY(QMetaObject::invokeMethod(sheet, "close"));
        QTRY_VERIFY(!sheet->property("visible").toBool());
    }
    // Fixed wait only; this does not prove the asynchronous renderer is settled.
    QTest::qWait(1000);
    const auto before = map->center();
    const auto zoomBefore = map->zoom();
    for (int step = 6; step <= 10; ++step) {
        QTest::qWait(30);
        if (move) {
            if (pinching)
                QTest::touchEvent(window, touch).move(0, origin - QPoint(30 + step * 8, 0), window)
                        .move(1, origin + QPoint(30 + step * 8, 0), window);
            else
                QTest::touchEvent(window, touch).move(0, origin + QPoint(0, step * 20), window);
        }
    }
    const int last = move ? 10 : 5;
    if (pinching)
        QTest::touchEvent(window, touch).release(0, origin - QPoint(30 + last * 8, 0), window)
                .release(1, origin + QPoint(30 + last * 8, 0), window);
    else
        QTest::touchEvent(window, touch).release(0, origin + QPoint(0, last * 20), window);
    QTRY_VERIFY(!drag->property("active").toBool());
    QTRY_VERIFY(!pinch->property("active").toBool());
    QTest::qWait(800);
    const auto after = map->center();
    const auto zoomAfter = map->zoom();
    if (!dismissFirst) {
        QVERIFY(sheet->property("visible").toBool());
        QVERIFY(QMetaObject::invokeMethod(sheet, "close"));
        QTRY_VERIFY(!sheet->property("visible").toBool());
    }
    QVERIFY(panel->setProperty("opened", false));
    QTRY_VERIFY(!panel->property("opened").toBool());
    QTRY_VERIFY(drag->property("enabled").toBool());
    QTest::qWait(800);
    const auto bareBefore = map->center();
    QTest::touchEvent(window, touch).press(0, origin, window);
    for (int step = 1; step <= 8; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, origin + QPoint(0, step * 20), window);
    }
    QTRY_VERIFY(drag->property("active").toBool());
    QTest::touchEvent(window, touch).release(0, origin + QPoint(0, 160), window);
    QTRY_VERIFY(!drag->property("active").toBool());
    QTRY_VERIFY(map->center() != bareBefore);
    QTest::qWait(800);
    const auto bareZoom = map->zoom();
    QTest::touchEvent(window, touch).press(0, origin - QPoint(30, 0), window)
            .press(1, origin + QPoint(30, 0), window);
    for (int step = 1; step <= 10; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, origin - QPoint(30 + step * 8, 0), window)
                .move(1, origin + QPoint(30 + step * 8, 0), window);
    }
    QTRY_VERIFY(pinch->property("active").toBool());
    QTest::touchEvent(window, touch).release(0, origin - QPoint(110, 0), window)
            .release(1, origin + QPoint(110, 0), window);
    QTRY_VERIFY(!pinch->property("active").toBool());
    QTRY_VERIFY(map->zoom() != bareZoom);
    QCOMPARE(after, before);
    QCOMPARE(zoomAfter, zoomBefore);
}

void MapViewTest::placeActionsPartialRelease_data()
{
    QTest::addColumn<int>("released");
    QTest::newRow("first") << 0;
    QTest::newRow("second") << 1;
}

void MapViewTest::placeActionsPartialRelease()
{
    QFETCH(int, released);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    auto *panel = window->findChild<QObject *>(QStringLiteral("placePanel"));
    auto *sheet = window->findChild<QObject *>(QStringLiteral("placeActionsSheet"));
    auto *pinch = window->findChild<QObject *>(QStringLiteral("testMapPinchHandler"));
    auto *drag = window->findChild<QObject *>(QStringLiteral("testMapDragHandler"));
    QVERIFY(map && panel && sheet && pinch && drag);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *touch = QTest::createTouchDevice();
    const QPoint center(195, 360), origin(195, 150);
    QTest::touchEvent(window, touch).press(0, center, window);
    QTest::touchEvent(window, touch).release(0, center, window);
    QTRY_VERIFY(panel->property("opened").toBool());
    QTest::qWait(500);
    const QPoint first = origin - QPoint(70, 0), second = origin + QPoint(70, 0);
    QTest::touchEvent(window, touch).press(0, origin - QPoint(30, 0), window)
            .press(1, origin + QPoint(30, 0), window);
    for (int step = 1; step <= 5; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, origin - QPoint(30 + step * 8, 0), window)
                .move(1, origin + QPoint(30 + step * 8, 0), window);
    }
    QTRY_VERIFY(pinch->property("active").toBool());
    QVERIFY(QMetaObject::invokeMethod(sheet, "open"));
    QTRY_VERIFY(sheet->property("opened").toBool());
    QTest::qWait(1000);
    MapLocation location;
    location.beginSimulation();
    map->setLocation(&location);
    location.recenter();
    QVERIFY(location.following());
    map->setDistanceByTap(true);
    map->measureTwoFingerTap(QPointF(120, 100), QPointF(260, 100));
    QTRY_VERIFY(map->rulerDistance() > 0);
    const auto ruler = map->rulerDistance();
    const auto before = map->center();
    const auto zoom = map->zoom();
    const int remaining = 1 - released;
    const QPoint releasePoint = released == 0 ? first : second;
    const QPoint remainingPoint = remaining == 0 ? first : second;
    QTest::touchEvent(window, touch).release(released, releasePoint, window)
            .stationary(remaining);
    QVERIFY(QMetaObject::invokeMethod(sheet, "close"));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    for (int step = 1; step <= 8; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(remaining, remainingPoint + QPoint(0, step * 15), window);
    }
    QTest::touchEvent(window, touch).release(remaining, remainingPoint + QPoint(0, 120), window);
    QTRY_VERIFY(!pinch->property("active").toBool());
    QTRY_VERIFY(!drag->property("active").toBool());
    QTest::qWait(800);
    QCOMPARE(map->center(), before);
    QCOMPARE(map->zoom(), zoom);
    QCOMPARE(map->rulerDistance(), ruler);
    QVERIFY(location.following());
    map->setLocation(nullptr);
    QVERIFY(panel->setProperty("opened", false));
    QTRY_VERIFY(!panel->property("opened").toBool());
    const auto freshBefore = map->center();
    QTest::touchEvent(window, touch).press(0, origin, window);
    for (int step = 1; step <= 8; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, origin + QPoint(0, step * 20), window);
    }
    QTest::touchEvent(window, touch).release(0, origin + QPoint(0, 160), window);
    QTRY_VERIFY(map->center() != freshBefore);
}

void MapViewTest::placeActionsFreshSheetPinch()
{
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    auto *panel = window->findChild<QObject *>(QStringLiteral("placePanel"));
    auto *sheet = window->findChild<QObject *>(QStringLiteral("placeActionsSheet"));
    auto *scroll = window->findChild<QQuickItem *>(QStringLiteral("placeActionsScroll"));
    auto *pinch = window->findChild<QObject *>(QStringLiteral("testMapPinchHandler"));
    QVERIFY(map && panel && sheet && scroll && pinch);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *touch = QTest::createTouchDevice();
    const QPoint center(195, 360);
    QTest::touchEvent(window, touch).press(0, center, window);
    QTest::touchEvent(window, touch).release(0, center, window);
    QTRY_VERIFY(panel->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(sheet, "open"));
    QTRY_VERIFY(sheet->property("opened").toBool());
    QVERIFY(scroll->isVisible());
    MapLocation location;
    location.beginSimulation();
    map->setLocation(&location);
    location.recenter();
    QVERIFY(location.following());
    map->setDistanceByTap(true);
    map->measureTwoFingerTap(QPointF(120, 100), QPointF(260, 100));
    QTRY_VERIFY(map->rulerDistance() > 0);
    const auto ruler = map->rulerDistance();
    const auto before = map->center();
    const auto zoom = map->zoom();
    const auto origin = scroll->mapToScene(QPointF(scroll->width() / 2, scroll->height() / 2)).toPoint();
    QVERIFY(origin.x() > 100 && origin.x() < window->width() - 100);
    QVERIFY(origin.y() > 0 && origin.y() < window->height());
    QTest::touchEvent(window, touch).press(0, origin - QPoint(30, 0), window)
            .press(1, origin + QPoint(30, 0), window);
    for (int step = 1; step <= 7; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, origin - QPoint(30 + step * 8, 0), window)
                .move(1, origin + QPoint(30 + step * 8, 0), window);
    }
    QTest::touchEvent(window, touch).release(0, origin - QPoint(86, 0), window)
            .release(1, origin + QPoint(86, 0), window);
    QTest::qWait(500);
    QVERIFY(sheet->property("visible").toBool());
    QCOMPARE(map->rulerDistance(), ruler);
    QCOMPARE(map->center(), before);
    QCOMPARE(map->zoom(), zoom);
    QVERIFY(location.following());
    map->setLocation(nullptr);
}

void MapViewTest::placeActionsTouchCancel()
{
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    auto *panel = window->findChild<QObject *>(QStringLiteral("placePanel"));
    auto *sheet = window->findChild<QObject *>(QStringLiteral("placeActionsSheet"));
    auto *pinch = window->findChild<QObject *>(QStringLiteral("testMapPinchHandler"));
    auto *drag = window->findChild<QObject *>(QStringLiteral("testMapDragHandler"));
    QVERIFY(map && panel && sheet && pinch && drag);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *touch = QTest::createTouchDevice();
    const QPoint center(195, 360), origin(195, 150);
    QTest::touchEvent(window, touch).press(0, center, window);
    QTest::touchEvent(window, touch).release(0, center, window);
    QTRY_VERIFY(panel->property("opened").toBool());
    QTest::qWait(500);
    QTest::touchEvent(window, touch).press(0, origin - QPoint(30, 0), window)
            .press(1, origin + QPoint(30, 0), window);
    for (int step = 1; step <= 5; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, origin - QPoint(30 + step * 8, 0), window)
                .move(1, origin + QPoint(30 + step * 8, 0), window);
    }
    QTRY_VERIFY(pinch->property("active").toBool());
    QVERIFY(QMetaObject::invokeMethod(sheet, "open"));
    QTRY_VERIFY(sheet->property("opened").toBool());
    QTouchEvent cancel(QEvent::TouchCancel, touch);
    QCoreApplication::sendEvent(window, &cancel);
    QTRY_VERIFY(!pinch->property("active").toBool());
    QTRY_VERIFY(!drag->property("active").toBool());
    QVERIFY(QMetaObject::invokeMethod(sheet, "close"));
    QTRY_VERIFY(!sheet->property("visible").toBool());
    QVERIFY(panel->setProperty("opened", false));
    QTRY_VERIFY(!panel->property("opened").toBool());
    QTest::qWait(800);
    const auto fresh = map->center();
    QTest::touchEvent(window, touch).press(0, origin, window);
    for (int step = 1; step <= 8; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, origin + QPoint(0, step * 20), window);
    }
    QTest::touchEvent(window, touch).release(0, origin + QPoint(0, 160), window);
    QTRY_VERIFY(map->center() != fresh);
}

void MapViewTest::placeActionsDragPinchHandoff()
{
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    auto *drag = window->findChild<QObject *>(QStringLiteral("testMapDragHandler"));
    auto *pinch = window->findChild<QObject *>(QStringLiteral("testMapPinchHandler"));
    QVERIFY(map && drag && pinch);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    MapLocation location;
    location.beginSimulation();
    map->setLocation(&location);
    location.recenter();
    QVERIFY(location.following());
    map->setDistanceByTap(true);
    map->measureTwoFingerTap(QPointF(120, 100), QPointF(260, 100));
    QTRY_VERIFY(map->rulerDistance() > 0);
    auto *touch = QTest::createTouchDevice();
    const QPoint start(140, 180);
    QTest::touchEvent(window, touch).press(0, start, window);
    for (int step = 1; step <= 5; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, start + QPoint(0, step * 12), window);
    }
    QTRY_VERIFY(drag->property("active").toBool());
    QCOMPARE(map->rulerDistance(), 0.0);
    QVERIFY(!location.following());
    const QPoint first = start + QPoint(0, 60), second = first + QPoint(80, 0);
    QTest::touchEvent(window, touch).stationary(0).press(1, second, window);
    for (int step = 1; step <= 5; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, first - QPoint(step * 6, 0), window)
                .move(1, second + QPoint(step * 6, 0), window);
    }
    QTRY_VERIFY(pinch->property("active").toBool());
    QTest::touchEvent(window, touch).stationary(0).release(1, second + QPoint(30, 0), window);
    QTRY_VERIFY(!pinch->property("active").toBool());
    for (int step = 1; step <= 8; ++step) {
        QTest::qWait(30);
        QTest::touchEvent(window, touch).move(0, first - QPoint(30, 0) + QPoint(0, step * 12), window);
    }
    QTest::touchEvent(window, touch).release(0, first - QPoint(30, 0) + QPoint(0, 96), window);
    QTRY_VERIFY(!drag->property("active").toBool());
    map->setLocation(nullptr);
}

void MapViewTest::opensPhotoCaptureWithoutCamera()
{
    opensCameraCaptureWithoutCamera(false);
}

void MapViewTest::opensVideoCaptureWithoutCamera()
{
    opensCameraCaptureWithoutCamera(true);
}

void MapViewTest::autoplaysAudioLibraryRowWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    BundledPlugins plugins(settings);
    QByteArray wave;
    QDataStream out(&wave, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    constexpr quint32 dataSize = 16000 * 30;
    out.writeRawData("RIFF", 4);
    out << quint32(36 + dataSize);
    out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(1) << quint16(1) << quint32(8000)
        << quint32(16000) << quint16(2) << quint16(16);
    out.writeRawData("data", 4);
    out << dataSize;
    wave.append(QByteArray(dataSize, '\0'));
    const auto source = directory.filePath(QStringLiteral("A.wav"));
    QVERIFY(writeFixture(source, wave));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(source)));
    const auto corrupt = directory.filePath(QStringLiteral("C.wav"));
    const auto missing = directory.filePath(QStringLiteral("D.wav"));
    QVERIFY(writeFixture(corrupt, "not audio"));
    QVERIFY(writeFixture(missing, wave));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(corrupt)));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(missing)));
    const auto video = directory.filePath(QStringLiteral("B.webm"));
    QVERIFY(QFile::copy(QFINDTESTDATA("../../fixtures/media-details.webm"), video));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(video)));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("mediaNotes"), QVariant::fromValue(&notes)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
        window->showFullScreen();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.audionotes"), true));
    auto *action = window->findChild<QObject *>(QStringLiteral("mediaNotesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *control = item(name);
        QVERIFY2(control && control->isVisible(), name);
        revealControl(control);
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    tap("mediaNote-0");
    QTRY_VERIFY(item("openMediaNote") && item("openMediaNote")->isVisible());
    QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Pause"));
    saveScreenshot(window, QStringLiteral("phone-media-audio-autoplay.png"));
    tap("openMediaNote");
    QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Play"));
    const auto copyDuration = [&]() {
        QTRY_VERIFY(item("mediaNoteDuration") && item("mediaNoteDuration")->isVisible());
        auto *detail = item("mediaNoteDuration");
        revealControl(detail);
        const auto value = detail->property("detailValue").toString();
        QVERIFY(!value.isEmpty());
        QGuiApplication::clipboard()->clear();
        const auto point = sceneCenter(detail);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 200);
        QTest::touchEvent(window, touch).release(0, point, window);
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), value);
        QCOMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Play"));
    };
    copyDuration();
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("00:30"));
    auto *diagnosticPlayer = window->findChild<QObject *>(QStringLiteral("mediaNotePlayer"));
    QVERIFY(diagnosticPlayer);
    auto *duration = item("mediaNoteDuration");
    const auto stalePoint = sceneCenter(duration);
    QVERIFY(diagnosticPlayer->setProperty("durationNoteId", QStringLiteral("another-note")));
    QVERIFY(!duration->isVisible());
    QVERIFY(duration->property("detailValue").toString().isEmpty());
    QGuiApplication::clipboard()->setText(QStringLiteral("unchanged"));
    QTest::touchEvent(window, touch).press(0, stalePoint, window);
    QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 200);
    QTest::touchEvent(window, touch).release(0, stalePoint, window);
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("unchanged"));
    QVERIFY(diagnosticPlayer->setProperty("durationNoteId", QStringLiteral("A.wav")));
    QTRY_COMPARE(duration->property("detailValue").toString(), QStringLiteral("00:30"));
    bool sawLoading = false;
    bool staleDuringLoading = false;
    auto *player = qobject_cast<QMediaPlayer *>(diagnosticPlayer);
    QVERIFY(player);
    const auto loadingConnection = connect(player, &QMediaPlayer::mediaStatusChanged, window,
        [&](QMediaPlayer::MediaStatus status) {
            if (status == QMediaPlayer::LoadingMedia) {
                sawLoading = true;
                staleDuringLoading |= duration->isVisible()
                    || !duration->property("detailValue").toString().isEmpty();
            }
        });
    tap("nextMediaNote");
    QCOMPARE(item("mediaNotesPage")->property("noteId").toString(), QStringLiteral("B.webm"));
    QTRY_VERIFY(sawLoading);
    QVERIFY(!staleDuringLoading);
    disconnect(loadingConnection);
    QTRY_COMPARE(item("mediaNoteDuration")->property("detailValue").toString(), QStringLiteral("00:02"));
    QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Play"));
    copyDuration();
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("00:02"));
    saveScreenshot(window, QStringLiteral("phone-media-duration-copy.png"));
    tap("previousMediaNote");
    QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Play"));
    tap("openMediaNote");
    QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Pause"));
    tap("showAllMediaNotes");
    QTRY_VERIFY(item("mediaNote-2") && item("mediaNote-2")->isVisible());
    tap("mediaNote-2");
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
    QTest::touchEvent(window, touch).press(0, stalePoint, window);
    QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 200);
    QTest::touchEvent(window, touch).release(0, stalePoint, window);
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("unavailable-sentinel"));
    QVERIFY(!item("mediaPlaybackError")->property("text").toString().isEmpty());
    tap("showAllMediaNotes");
    QTRY_VERIFY(item("mediaNote-3") && item("mediaNote-3")->isVisible());
    QVERIFY(QFile::remove(QDir(directory.filePath(QStringLiteral("avnotes"))).filePath(QStringLiteral("D.wav"))));
    tap("mediaNote-3");
    QTRY_VERIFY(item("mediaNotesError") && item("mediaNotesError")->isVisible());
    QVERIFY(item("mediaNotesError")->property("text").toString().contains(QStringLiteral("no longer available")));
    QTest::qWait(1000);
    saveScreenshot(window, QStringLiteral("phone-media-audio-error.png"));
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    tap("mediaNote-0");
    QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Pause"));
    tap("openMediaNote");
    QTRY_COMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Play"));
    QTRY_VERIFY(!item("mediaPlaybackError")->isVisible());
}

void MapViewTest::zoomsMediaPhotoWithTouch()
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
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("mediaNotes"), QVariant::fromValue(&notes)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
        window->showFullScreen();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.audionotes"), true));
    auto *action = window->findChild<QObject *>(QStringLiteral("mediaNotesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *control = item(name);
        QVERIFY2(control && control->isVisible(), name);
        revealControl(control);
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    tap("mediaNote-0");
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
    tap("nextMediaNote");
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
    tap("previousMediaNote");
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
    tap("nextMediaNote");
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
    tap("previousMediaNote");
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
    tap("mediaNote-0");
    QTRY_VERIFY(photo->isVisible());
    QTRY_COMPARE(photo->property("status").toInt(), 1);
    QTRY_COMPARE(photo->property("scale").toReal(), 1.0);
    QTRY_COMPARE(viewport->property("panY").toReal(), 0.0);
    saveScreenshot(window, QStringLiteral("phone-media-reopen-reset.png"));
}

void MapViewTest::reportsPhotoLibraryFailuresWithTouch()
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
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("mediaNotes"), QVariant::fromValue(&notes)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
        window->showFullScreen();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.audionotes"), true));
    auto *action = window->findChild<QObject *>(QStringLiteral("mediaNotesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *control = item(name);
        QVERIFY2(control && control->isVisible(), name);
        revealControl(control);
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("mediaNote-1") && item("mediaNote-1")->isVisible());
    tap("mediaNote-1");
    QTRY_VERIFY(item("mediaPhotoError") && item("mediaPhotoError")->isVisible());
    QTest::qWait(500);
    saveScreenshot(window, QStringLiteral("phone-media-photo-error.png"));
    tap("showAllMediaNotes");
    QTRY_VERIFY(item("mediaNote-2") && item("mediaNote-2")->isVisible());
    QVERIFY(QFile::remove(directory.filePath(QStringLiteral("avnotes/C.png"))));
    tap("mediaNote-2");
    QTRY_VERIFY(item("mediaNotesError") && item("mediaNotesError")->isVisible());
    QVERIFY(item("mediaNotesError")->property("text").toString().contains(QStringLiteral("no longer available")));
    QVERIFY(!item("mediaPhotoError") || !item("mediaPhotoError")->isVisible());
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    QTest::qWait(500);
    tap("mediaNote-0");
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
    tap("saveMediaNoteCopy");
    QTRY_VERIFY(item("mediaNotesError") && item("mediaNotesError")->isVisible());
    QVERIFY(item("mediaNotesError")->property("text").toString().contains(QStringLiteral("no longer available")));
    auto *picker = window->findChild<QObject *>(QStringLiteral("saveMediaNotePicker"));
    QVERIFY(picker);
    QVERIFY(!picker->property("visible").toBool());
    saveScreenshot(window, QStringLiteral("phone-media-copy-missing.png"));
}

void MapViewTest::selectsMediaWithLongPress()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    BundledPlugins plugins(settings);
    for (const auto &name : {QStringLiteral("A.wav"), QStringLiteral("B.wav")}) {
        const auto path = directory.filePath(name);
        QByteArray wave;
        const quint32 dataSize = 16000 * 2;
        QDataStream out(&wave, QIODevice::WriteOnly);
        out.setByteOrder(QDataStream::LittleEndian);
        out.writeRawData("RIFF", 4);
        out << quint32(36 + dataSize);
        out.writeRawData("WAVEfmt ", 8);
        out << quint32(16) << quint16(1) << quint16(1) << quint32(8000)
            << quint32(16000) << quint16(2) << quint16(16);
        out.writeRawData("data", 4);
        out << dataSize;
        wave.append(QByteArray(dataSize, '\0'));
        QVERIFY(writeFixture(path, wave));
        QVERIFY(notes.importFile(QUrl::fromLocalFile(path)));
    }
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("mediaNotes"), QVariant::fromValue(&notes)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
        window->showFullScreen();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.audionotes"), true));
    auto *action = window->findChild<QObject *>(QStringLiteral("mediaNotesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto gesture = [&](const char *name, bool hold) {
        auto *control = item(name);
        QVERIFY2(control && control->isVisible(), name);
        revealControl(control);
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        if (hold)
            QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 200);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    auto *description = item("mediaNoteDescription-0");
    QVERIFY(description && description->isVisible());
    const auto dateFirst = description->property("text").toString();
    QVERIFY(dateFirst.contains(QStringLiteral(" • ")));
    notes.setSortMode(MediaNotes::SizeAscending);
    QTRY_VERIFY(item("mediaNoteDescription-0"));
    description = item("mediaNoteDescription-0");
    const auto pieces = dateFirst.split(QStringLiteral(" • "));
    QCOMPARE(pieces.size(), 2);
    QTRY_COMPARE(description->property("text").toString(), pieces.at(1) + QStringLiteral(" • ") + pieces.at(0));
    saveScreenshot(window, QStringLiteral("phone-media-list-description.png"));
    notes.setSortMode(MediaNotes::LongestFirst);
    QTRY_COMPARE(notes.details(QStringLiteral("A.wav")).value(QStringLiteral("duration")).toLongLong(), 2000);
    QTRY_VERIFY(item("mediaNoteDescription-0")->property("text").toString().startsWith(QStringLiteral("00:02 • ")));
    saveScreenshot(window, QStringLiteral("phone-media-list-duration.png"));
    QTRY_VERIFY(item("mediaNote-1") && item("mediaNote-1")->isVisible());
    const auto firstTitle = item("mediaNote-0")->property("text").toString();
    const auto secondTitle = item("mediaNote-1")->property("text").toString();
    QVERIFY(firstTitle != secondTitle);
    gesture("mediaNote-0", true);
    QTRY_VERIFY(item("deleteMediaSelection") && item("deleteMediaSelection")->isVisible());
    QVERIFY(item("deleteMediaSelection")->isEnabled());
    QVERIFY(item("mediaNote-0")->property("text").toString().contains(QStringLiteral("☑")));
    QCOMPARE(item("mediaNote-0")->property("text").toString(), QStringLiteral("☑ ") + firstTitle);
    QCOMPARE(item("mediaNote-1")->property("text").toString(), QStringLiteral("☐ ") + secondTitle);
    QVERIFY(!item("openMediaNote") || !item("openMediaNote")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-media-long-press.png"));
    gesture("mediaNote-0", true);
    QTRY_VERIFY(!item("deleteMediaSelection")->isEnabled());
    gesture("mediaNote-1", false);
    QTRY_VERIFY(item("deleteMediaSelection")->isEnabled());
    QCOMPARE(item("mediaNote-0")->property("text").toString(), QStringLiteral("☐ ") + firstTitle);
    QCOMPARE(item("mediaNote-1")->property("text").toString(), QStringLiteral("☑ ") + secondTitle);
    gesture("selectMediaNotes", false);
    QTRY_VERIFY(!item("deleteMediaSelection")->isVisible());
    gesture("mediaNotesGridView", false);
    QTRY_VERIFY(notes.gridView());
    gesture("mediaNote-1", true);
    QTRY_VERIFY(item("deleteMediaSelection")->isVisible() && item("deleteMediaSelection")->isEnabled());
    QVERIFY(item("mediaNote-1")->property("text").toString().contains(QStringLiteral("☑")));
    QVERIFY(!item("openMediaNote") || !item("openMediaNote")->isVisible());
    gesture("selectMediaNotes", false);
    QTRY_VERIFY(!item("deleteMediaSelection")->isVisible());
    gesture("mediaNotesGridView", false);
    QTRY_VERIFY(!notes.gridView());
    const auto video = QFINDTESTDATA("../../fixtures/media-details.webm");
    QVERIFY(!video.isEmpty());
    QVERIFY(notes.importFile(QUrl::fromLocalFile(video)));
    const auto hourPath = directory.filePath(QStringLiteral("Hour.wav"));
    QFile hour(hourPath);
    QVERIFY(hour.open(QIODevice::WriteOnly));
    QDataStream out(&hour);
    out.setByteOrder(QDataStream::LittleEndian);
    const quint32 hourDataSize = 16000u * 3602u;
    out.writeRawData("RIFF", 4);
    out << quint32(36 + hourDataSize);
    out.writeRawData("WAVEfmt ", 8);
    out << quint32(16) << quint16(1) << quint16(1) << quint32(8000)
        << quint32(16000) << quint16(2) << quint16(16);
    out.writeRawData("data", 4);
    out << hourDataSize;
    QVERIFY(hour.resize(44 + hourDataSize));
    hour.close();
    QVERIFY(notes.importFile(QUrl::fromLocalFile(hourPath)));
    QTRY_COMPARE(notes.details(QStringLiteral("Hour.wav")).value(QStringLiteral("duration")).toLongLong(), 3602000);
    QTRY_COMPARE(notes.details(QStringLiteral("media-details.webm")).value(QStringLiteral("duration")).toLongLong(), 2000);
    QTRY_VERIFY(item("mediaNoteDescription-0")->property("text").toString().startsWith(QStringLiteral("1:00:02 • ")));
    bool videoDisplayed = false;
    for (int i = 0; i < notes.notes().size(); ++i) {
        if (notes.notes().at(i).toMap().value(QStringLiteral("id")).toString() == QStringLiteral("media-details.webm")) {
            auto *videoDescription = item(qPrintable(QStringLiteral("mediaNoteDescription-%1").arg(i)));
            QVERIFY(videoDescription);
            QTRY_VERIFY(videoDescription->property("text").toString().startsWith(QStringLiteral("00:02 • ")));
            videoDisplayed = true;
        }
    }
    QVERIFY(videoDisplayed);
    saveScreenshot(window, QStringLiteral("phone-media-video-hour-duration.png"));
}

void MapViewTest::reportsPartialMediaDeletionWithTouch()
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
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                 {QStringLiteral("mediaNotes"), QVariant::fromValue(&notes)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
        window->showFullScreen();
    QVERIFY(QTest::qWaitForWindowActive(window));
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.audionotes"), true));
    auto *action = window->findChild<QObject *>(QStringLiteral("mediaNotesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        auto *control = item(name);
        QVERIFY2(control && control->isVisible(), name);
        revealControl(control);
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QVERIFY(favorites.add(QStringLiteral("Bridge"), QStringLiteral("Trip"), QPointF(1, 2)));
    QVERIFY(notes.attachToFavorite(QStringLiteral("A.jpg"), 0, favorites.favoriteDetails(0)));
    QTRY_VERIFY(item("mediaNoteAttachment-0") && item("mediaNoteAttachment-0")->isVisible());
    QCOMPARE(item("mediaNoteAttachment-0")->property("text").toString(), QStringLiteral("Bridge"));
    QVERIFY(favorites.add(QStringLiteral("Spring"), QStringLiteral("Trip"), QPointF(3, 4)));
    QVERIFY(notes.attachToFavorite(QStringLiteral("A.jpg"), 1, favorites.favoriteDetails(1)));
    QTRY_COMPARE(item("mediaNoteAttachment-0")->property("text").toString(), QStringLiteral("Spring +1"));
    saveScreenshot(window, QStringLiteral("phone-media-attachment-list.png"));
    tap("mediaNote-0");
    QTRY_VERIFY(item("showAllMediaNotes") && item("showAllMediaNotes")->isVisible());
    QTRY_VERIFY(item("mediaNoteDetails") && item("mediaNoteDetails")->property("text").toString() == QStringLiteral("Format: JPEG"));
    saveScreenshot(window, QStringLiteral("phone-media-jpeg-format.png"));
    tap("showAllMediaNotes");
    QTRY_VERIFY(item("mediaNoteAttachment-0") && item("mediaNoteAttachment-0")->isVisible());
    QTest::qWait(500); // Allow the scrollable page to settle after returning from details.
    const auto attached = notes.attachedFavorites(QStringLiteral("A.jpg"));
    QVERIFY(notes.detachFromFavorite(QStringLiteral("A.jpg"), attached.last().toMap().value(QStringLiteral("id")).toString()));
    QTRY_COMPARE(item("mediaNoteAttachment-0")->property("text").toString(), QStringLiteral("Bridge"));
    QTRY_VERIFY(item("selectMediaNotes") && item("selectMediaNotes")->isVisible());
    tap("selectMediaNotes");
    QTRY_VERIFY(item("selectAllMediaNotes") && item("selectAllMediaNotes")->isVisible());
    QTest::qWait(100); // Let selection controls complete their layout before touching them.
    QSignalSpy selectAllClicked(item("selectAllMediaNotes"), SIGNAL(clicked()));
    tap("selectAllMediaNotes");
    QTRY_COMPARE(selectAllClicked.size(), 1);
    QTRY_VERIFY(item("deleteMediaSelection") && item("deleteMediaSelection")->isEnabled());
    const auto third = directory.filePath(QStringLiteral("C.jpg"));
    QVERIFY(writeFixture(third, "photo"));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(third)));
    QCOMPARE(notes.notes().size(), 3);
    QVERIFY(!item("mediaNote-2") || !item("mediaNote-2")->isVisible());
    QVERIFY(QFile::remove(QDir(library).filePath(QStringLiteral("A.jpg"))));
    tap("shareMediaSelection");
    QTRY_VERIFY(item("mediaNotesError") && item("mediaNotesError")->isVisible());
    QVERIFY(item("mediaNotesError")->property("text").toString().contains(QStringLiteral("no longer available")));
    QVERIFY(item("shareMediaSelection")->isEnabled());
    QVERIFY(item("deleteMediaSelection")->isEnabled());
    QTest::qWait(1000); // Allow the inline error's reveal animation to finish.
    saveScreenshot(window, QStringLiteral("phone-media-share-missing.png"));
    tap("deleteMediaSelection");
    QTRY_VERIFY(item("confirmDeleteMediaSelection") && item("confirmDeleteMediaSelection")->isVisible());
    tap("confirmDeleteMediaSelection");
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
    tap("selectMediaNotes");
    QTRY_VERIFY(item("selectAllMediaNotes") && item("selectAllMediaNotes")->isVisible());
    QTest::qWait(100); // Allow the newly visible selection actions to finish layout.
    auto *page = item("mediaNotesPage");
    QVERIFY(page);
    QCOMPARE(page->property("selectedIds").toList().size(), 0);
    QSignalSpy secondSelectAllClicked(item("selectAllMediaNotes"), SIGNAL(clicked()));
    saveScreenshot(window, QStringLiteral("phone-media-second-selection-before.png"));
    tap("selectAllMediaNotes");
    QTRY_COMPARE(secondSelectAllClicked.size(), 1);
    QTRY_COMPARE(page->property("selectedIds").toList().size(), 2);
    QTRY_VERIFY(item("deleteMediaSelection") && item("deleteMediaSelection")->isEnabled());
    tap("deleteMediaSelection");
    QTRY_VERIFY(item("confirmDeleteMediaSelection") && item("confirmDeleteMediaSelection")->isVisible());
    tap("confirmDeleteMediaSelection");
    QTRY_VERIFY(!QFileInfo::exists(QDir(library).filePath(QStringLiteral("D.jpg"))));
    QVERIFY(QFileInfo::exists(QDir(library).filePath(QStringLiteral("C.jpg"))));
    QTRY_VERIFY(item("mediaNotesError") && item("mediaNotesError")->isVisible());
    QVERIFY(item("mediaNotesError")->property("text").toString().contains(QStringLiteral("C.jpg")));
    QVERIFY(favorites.hasMediaLink(QUrl(QStringLiteral("osmand://media/C.jpg"))));
    saveScreenshot(window, QStringLiteral("phone-media-partial-delete-failure.png"));
    QVERIFY(QDir().rmdir(favoritesPath));
    QVERIFY(QFile::rename(savedFavorites, favoritesPath));
    tap("deleteMediaSelection");
    QTRY_VERIFY(item("confirmDeleteMediaSelection") && item("confirmDeleteMediaSelection")->isVisible());
    tap("confirmDeleteMediaSelection");
    QTRY_VERIFY(!QFileInfo::exists(QDir(library).filePath(QStringLiteral("C.jpg"))));
    QVERIFY(!Favorites(favoritesPath).hasMediaLink(QUrl(QStringLiteral("osmand://media/C.jpg"))));
}

void MapViewTest::showsMediaLibraryRowOnMapWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    BundledPlugins plugins(settings);
    const auto fileName = QStringLiteral("River Photo_2024-02-29_09-10-11_wAAAAAAA--_2.png");
    const auto source = directory.filePath(fileName);
    QImage photo(8, 8, QImage::Format_RGB32);
    photo.fill(Qt::red);
    QVERIFY(photo.save(source));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(source)));
    QVERIFY(photo.save(directory.filePath(QStringLiteral("Second.png"))));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(directory.filePath(QStringLiteral("Second.png")))));
    QVERIFY(photo.save(directory.filePath(QStringLiteral("Temporary.png"))));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(directory.filePath(QStringLiteral("Temporary.png")))));
    QVERIFY(photo.save(directory.filePath(QStringLiteral("Duplicate.png"))));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(directory.filePath(QStringLiteral("Duplicate.png")))));
    for (int i = 0; i < 12; ++i) {
        const auto extra = directory.filePath(QStringLiteral("Z%1.png").arg(i, 2, 10, QLatin1Char('0')));
        QVERIFY(photo.save(extra));
        QVERIFY(notes.importFile(QUrl::fromLocalFile(extra)));
    }
    QVERIFY(!notes.details(QStringLiteral("Second.png")).value(QStringLiteral("hasLocation")).toBool());
    const auto target = notes.details(fileName).value(QStringLiteral("location")).toPointF();
    QVERIFY(notes.details(fileName).value(QStringLiteral("hasLocation")).toBool());
    QCOMPARE(target, QPointF(0, 0));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("mediaNotes"), QVariant::fromValue(&notes)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    auto *action = window->findChild<QObject *>(QStringLiteral("mediaNotesAction"));
    QVERIFY(map && action);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.audionotes"), true));
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto menuName = QStringLiteral("mediaNoteMenu-") + fileName;
    const auto rowMenuButton = [&] { return sceneItem(window->contentItem(), menuName); };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [touch](QQuickItem *control) {
        auto *targetWindow = control->window();
        const auto point = sceneCenter(control);
        QTest::touchEvent(targetWindow, touch).press(0, point, targetWindow);
        QTest::touchEvent(targetWindow, touch).release(0, point, targetWindow);
    };
    auto *page = window->findChild<QObject *>(QStringLiteral("mediaNotesPage"));
    QVERIFY(page);
    QPointer<QObject> pageGuard(page);
    auto *stack = window->property("pageStack").value<QObject *>();
    QVERIFY(stack);
    auto *layers = stack->property("layers").value<QObject *>();
    QVERIFY(layers);
    auto *menu = page->findChild<QObject *>(QStringLiteral("mediaLibraryItemMenu"));
    QVERIFY(menu);
    QSignalSpy requests(page, SIGNAL(mapRequested(QPointF)));
    QVERIFY(requests.isValid());
    auto *flickable = page->property("flickable").value<QQuickItem *>();
    QVERIFY(flickable);
    const auto initialY = flickable->property("contentY").toReal();
    auto *lastMenu = sceneItem(window->contentItem(), QStringLiteral("mediaNoteMenu-Z11.png"));
    QVERIFY(lastMenu);
    QVERIFY(lastMenu->mapToItem(window->contentItem(), QPointF()).y() > window->height());
    saveScreenshot(window, QStringLiteral("phone-media-row-rename-initial.png"));
    const QPoint scrollStart(window->width() / 2, window->height() * 3 / 4);
    const QPoint scrollEnd(window->width() / 2, window->height() / 3);
    for (int attempt = 0; attempt < 12
         && lastMenu->mapToItem(window->contentItem(), QPointF()).y() >= window->height(); ++attempt) {
        const auto beforeSwipe = flickable->property("contentY").toReal();
        QTest::touchEvent(window, touch).press(0, scrollStart, window);
        for (int step = 1; step <= 5; ++step) {
            QTest::touchEvent(window, touch).move(0, scrollStart + (scrollEnd - scrollStart) * step / 5, window);
            QTest::qWait(20);
        }
        QTest::touchEvent(window, touch).release(0, scrollEnd, window);
        QTRY_VERIFY(flickable->property("contentY").toReal() > beforeSwipe);
        QTRY_VERIFY(!flickable->property("moving").toBool());
    }
    QTRY_VERIFY(flickable->property("contentY").toReal() > initialY);
    QTRY_VERIFY(lastMenu->mapToItem(window->contentItem(), QPointF()).y() < window->height());
    saveScreenshot(window, QStringLiteral("phone-media-row-rename-bottom.png"));
    tap(lastMenu);
    QTRY_VERIFY(menu->property("opened").toBool());
    saveScreenshot(window, QStringLiteral("phone-media-row-rename-last-menu.png"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menu->property("opened").toBool());
    QTRY_VERIFY(!menu->property("visible").toBool());
    revealControl(item("selectMediaNotes"));
    waitForLayers(window);
    QTRY_VERIFY(!flickable->property("moving").toBool());
    QTRY_VERIFY(item("selectMediaNotes") && item("selectMediaNotes")->isVisible());
    tap(item("selectMediaNotes"));
    QTRY_VERIFY(!rowMenuButton() || !rowMenuButton()->isVisible());
    tap(item("selectMediaNotes"));
    QTRY_VERIFY(rowMenuButton() && rowMenuButton()->isVisible());
    auto *temporaryMenu = sceneItem(window->contentItem(), QStringLiteral("mediaNoteMenu-Temporary.png"));
    QVERIFY(temporaryMenu);
    const auto temporaryCenter = temporaryMenu->mapToItem(flickable,
        QPointF(temporaryMenu->width() / 2, temporaryMenu->height() / 2));
    const auto scrollEndY = flickable->property("originY").toReal()
        + qMax(0.0, flickable->property("contentHeight").toReal() - flickable->height());
    flickable->setProperty("contentY", qBound(flickable->property("originY").toReal(),
        flickable->property("contentY").toReal() + temporaryCenter.y() - flickable->height() / 2,
        scrollEndY));
    waitForLayers(window);
    QTRY_VERIFY(!flickable->property("moving").toBool());
    QTRY_VERIFY(window->contentItem()->contains(temporaryMenu->mapToItem(window->contentItem(),
                    QPointF(temporaryMenu->width() / 2, temporaryMenu->height() / 2))));
    saveScreenshot(window, QStringLiteral("phone-media-row-rename-temporary.png"));
    tap(temporaryMenu);
    QTRY_VERIFY(menu->property("opened").toBool());
    auto *temporaryContent = menu->property("contentItem").value<QQuickItem *>();
    QVERIFY(temporaryContent);
    auto *temporaryRename = sceneItem(temporaryContent, QStringLiteral("mediaLibraryRename"));
    QVERIFY(temporaryRename && temporaryRename->isVisible());
    tap(temporaryRename);
    auto *renameDialog = page->findChild<QObject *>(QStringLiteral("mediaRenameDialog"));
    QVERIFY(renameDialog);
    QTRY_VERIFY(renameDialog->property("opened").toBool());
    QVERIFY(notes.removeNote(QStringLiteral("Temporary.png")));
    QTRY_VERIFY(item("mediaNoteDescription") && item("mediaNoteDescription")->isVisible());
    QVERIFY(item("mediaNoteDescription")->setProperty("text", QStringLiteral("Wrong target")));
    tap(item("confirmMediaNoteRename"));
    QTRY_VERIFY(!renameDialog->property("opened").toBool());
    QTRY_VERIFY(!renameDialog->property("visible").toBool());
    QVERIFY(!QFileInfo::exists(directory.filePath(QStringLiteral("avnotes/Wrong target.png"))));
    QVERIFY(QFileInfo::exists(directory.filePath(QStringLiteral("avnotes/Second.png"))));
    QVERIFY(QFileInfo::exists(directory.filePath(QStringLiteral("avnotes/") + fileName)));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("mediaNoteMenu-Second.png"))
                && sceneItem(window->contentItem(), QStringLiteral("mediaNoteMenu-Second.png"))->isVisible());
    auto *secondMenu = sceneItem(window->contentItem(), QStringLiteral("mediaNoteMenu-Second.png"));
    revealControl(secondMenu);
    waitForLayers(window);
    tap(secondMenu);
    QTRY_VERIFY(menu->property("opened").toBool());
    auto *renameMenuContent = menu->property("contentItem").value<QQuickItem *>();
    QVERIFY(renameMenuContent);
    auto *renameItem = sceneItem(renameMenuContent, QStringLiteral("mediaLibraryRename"));
    auto *locationItem = sceneItem(renameMenuContent, QStringLiteral("mediaLibraryShowOnMap"));
    QVERIFY(renameItem && renameItem->isVisible());
    QVERIFY(locationItem && !locationItem->isVisible());
    saveScreenshot(window, QStringLiteral("phone-media-row-rename-menu.png"));
    QVERIFY(menu->setProperty("targetId", QStringLiteral("missing.png")));
    tap(renameItem);
    QTRY_VERIFY(!menu->property("opened").toBool());
    QTRY_VERIFY(!menu->property("visible").toBool());
    QVERIFY(!renameDialog->property("opened").toBool());
    tap(secondMenu);
    QTRY_VERIFY(menu->property("opened").toBool());
    renameMenuContent = menu->property("contentItem").value<QQuickItem *>();
    renameItem = sceneItem(renameMenuContent, QStringLiteral("mediaLibraryRename"));
    QVERIFY(renameItem);
    tap(renameItem);
    QTRY_VERIFY(renameDialog->property("opened").toBool());
    QTRY_VERIFY(item("mediaNoteDescription") && item("mediaNoteDescription")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-media-row-rename-dialog.png"));
    tap(item("cancelMediaNoteRename"));
    QTRY_VERIFY(!renameDialog->property("opened").toBool());
    QTRY_VERIFY(!renameDialog->property("visible").toBool());
    QVERIFY(QFileInfo::exists(directory.filePath(QStringLiteral("avnotes/Second.png"))));
    secondMenu = sceneItem(window->contentItem(), QStringLiteral("mediaNoteMenu-Second.png"));
    QVERIFY(secondMenu);
    tap(secondMenu);
    QTRY_VERIFY(menu->property("opened").toBool());
    renameMenuContent = menu->property("contentItem").value<QQuickItem *>();
    renameItem = sceneItem(renameMenuContent, QStringLiteral("mediaLibraryRename"));
    QVERIFY(renameItem);
    tap(renameItem);
    QTRY_VERIFY(renameDialog->property("opened").toBool());
    QVERIFY(item("mediaNoteDescription")->setProperty("text", QStringLiteral("../invalid")));
    tap(item("confirmMediaNoteRename"));
    QTRY_VERIFY(!notes.error().isEmpty());
    QVERIFY(renameDialog->property("opened").toBool());
    QVERIFY(QFileInfo::exists(directory.filePath(QStringLiteral("avnotes/Second.png"))));
    QVERIFY(item("mediaNoteDescription")->setProperty("text", QStringLiteral("Duplicate")));
    tap(item("confirmMediaNoteRename"));
    QVERIFY(renameDialog->property("opened").toBool());
    QVERIFY(!notes.error().isEmpty());
    QVERIFY(QFileInfo::exists(directory.filePath(QStringLiteral("avnotes/Second.png"))));
    QVERIFY(QFileInfo::exists(directory.filePath(QStringLiteral("avnotes/Duplicate.png"))));
    QVERIFY(item("mediaNoteDescription")->setProperty("text", QStringLiteral("Renamed")));
    tap(item("confirmMediaNoteRename"));
    QTRY_VERIFY(!renameDialog->property("opened").toBool());
    QTRY_VERIFY(!renameDialog->property("visible").toBool());
    QTRY_VERIFY(QFileInfo::exists(directory.filePath(QStringLiteral("avnotes/Renamed.png"))));
    QVERIFY(!QFileInfo::exists(directory.filePath(QStringLiteral("avnotes/Second.png"))));
    MediaNotes reopened(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    QVERIFY(!reopened.details(QStringLiteral("Renamed.png")).isEmpty());
    QVERIFY(!reopened.details(QStringLiteral("Renamed.png")).value(QStringLiteral("hasLocation")).toBool());
    revealControl(rowMenuButton());
    waitForLayers(window);
    QTRY_VERIFY(!flickable->property("moving").toBool());
    QTRY_VERIFY(window->contentItem()->contains(rowMenuButton()->mapToItem(window->contentItem(),
                     QPointF(rowMenuButton()->width() / 2, rowMenuButton()->height() / 2))));
    QVERIFY(!window->grabWindow().isNull());
    saveScreenshot(window, QStringLiteral("phone-media-row-map-before.png"));
    tap(rowMenuButton());
    QTRY_VERIFY(menu->property("opened").toBool());
    auto *content = menu->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    auto *mapItem = sceneItem(content, QStringLiteral("mediaLibraryShowOnMap"));
    QVERIFY(mapItem && mapItem->isVisible() && mapItem->window());
    saveScreenshot(window, QStringLiteral("phone-media-row-map-menu.png"));
    QCOMPARE(requests.size(), 0);
    const auto priorCenter = map->center();
    QVERIFY(QLineF(priorCenter, target).length() > 0.00001);
    MapLocation location;
    location.beginSimulation();
    map->setLocation(&location);
    location.recenter();
    QVERIFY(location.following());
    tap(mapItem);
    QTRY_VERIFY(!location.following());
    QTRY_VERIFY_WITH_TIMEOUT(QLineF(map->center(), target).length() < 0.0001, 10000);
    QTRY_COMPARE(layers->property("depth").toInt(), 1);
    QTRY_VERIFY(pageGuard.isNull() || (qobject_cast<QQuickItem *>(pageGuard.data())
                && !qobject_cast<QQuickItem *>(pageGuard.data())->isVisible()));
    map->setLocation(nullptr);
    // The map handler clears the page stack; do not dereference page or menu here.
}

void MapViewTest::opensMediaNotePinWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    MediaNotes notes(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    notes.setFavorites(&favorites);
    BundledPlugins plugins(settings);
    const auto id = QStringLiteral("osmand.audionotes");
    const auto fileName = QStringLiteral("River Photo_2026-01-02_03-04-05_0wJdvAa0--.png");
    const auto source = directory.filePath(fileName);
    QImage photo(8, 8, QImage::Format_RGB32);
    photo.fill(Qt::red);
    QVERIFY(photo.save(source));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(source)));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                 {QStringLiteral("mediaNotes"), QVariant::fromValue(&notes)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    auto *action = window->findChild<QObject *>(QStringLiteral("mediaNotesAction"));
    QVERIFY(map && action);
    map->restoreMaps({testMap()}, QPointF(24.159547, 56.92607), 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_COMPARE(map->zoom(), 16);
    QVERIFY(!action->property("visible").toBool());
    QVERIFY(plugins.setEnabled(id, true));
    QTRY_VERIFY(action->property("visible").toBool());
    notes.setSortMode(MediaNotes::Nearest);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const QPoint &point) {
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("showMediaNotes") && item("showMediaNotes")->isVisible());
    QTRY_VERIFY(item("mediaNoteDescription-0") && item("mediaNoteDescription-0")->isVisible());
    QTRY_VERIFY(item("mediaNoteDescription-0")->property("text").toString().contains(QStringLiteral(" | ")));
    saveScreenshot(window, QStringLiteral("phone-media-list-distance.png"));
    QTRY_VERIFY(item("groupMediaNotes") && item("groupMediaNotes")->isVisible());
    tap(sceneCenter(item("groupMediaNotes")));
    QTRY_VERIFY(notes.grouped());
    QTRY_VERIFY(item("mediaGroup-Photo") && item("mediaNote-0"));
    tap(sceneCenter(item("mediaGroup-Photo")));
    QTRY_VERIFY(!item("mediaNote-0"));
    tap(sceneCenter(item("mediaGroup-Photo")));
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    tap(sceneCenter(item("groupMediaNotes")));
    QTRY_VERIFY(!notes.grouped());
    tap(sceneCenter(item("selectMediaNotes")));
    QTRY_VERIFY(item("selectAllMediaNotes") && item("selectAllMediaNotes")->isVisible());
    auto *selectionActions = item("mediaSelectionActions");
    QVERIFY(selectionActions);
    QVERIFY(QMetaObject::invokeMethod(selectionActions, "forceLayout"));
    QSignalSpy selectAllClicked(item("selectAllMediaNotes"), SIGNAL(clicked()));
    saveScreenshot(window, QStringLiteral("phone-media-select-before.png"));
    tap(sceneCenter(item("selectAllMediaNotes")));
    saveScreenshot(window, QStringLiteral("phone-media-select-after.png"));
    QTRY_COMPARE(selectAllClicked.size(), 1);
    QTRY_VERIFY(item("deleteMediaSelection") && item("deleteMediaSelection")->isEnabled());
    QTRY_COMPARE(item("selectAllMediaNotes")->property("text").toString(), QStringLiteral("Deselect all"));
    tap(sceneCenter(item("selectAllMediaNotes")));
    QTRY_VERIFY(!item("deleteMediaSelection")->isEnabled());
    QTRY_COMPARE(item("selectAllMediaNotes")->property("text").toString(), QStringLiteral("Select all"));
    tap(sceneCenter(item("selectAllMediaNotes")));
    QTRY_VERIFY(item("deleteMediaSelection")->isEnabled());
    tap(sceneCenter(item("deleteMediaSelection")));
    QTRY_VERIFY(item("confirmDeleteMediaSelection") && item("confirmDeleteMediaSelection")->isVisible());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!item("confirmDeleteMediaSelection") || !item("confirmDeleteMediaSelection")->isVisible());
    QCOMPARE(notes.notes().size(), 1);
    tap(sceneCenter(item("selectMediaNotes")));
    tap(sceneCenter(item("showMediaNotes")));
    QTRY_VERIFY(!notes.showOnMap());
    tap(sceneCenter(item("showMediaNotes")));
    QTRY_VERIFY(notes.showOnMap());
    QTRY_VERIFY(item("mediaNote-0"));
    tap(sceneCenter(item("mediaNote-0")));
    QTRY_VERIFY(item("showMediaNoteOnMap") && item("showMediaNoteOnMap")->isVisible());
    QTRY_VERIFY(item("mediaNotePhotoPreview") && item("mediaNotePhotoPreview")->isVisible());
    const auto created = QDateTime(QDate(2026, 1, 2), QTime(3, 4, 5));
    QCOMPARE(item("mediaNoteCreated")->property("text").toString(),
             QStringLiteral("Created: %1").arg(QLocale().toString(created, QLocale::ShortFormat)));
    revealControl(item("mediaNoteCreated"));
    QGuiApplication::clipboard()->setText(QStringLiteral("creation-date-sentinel"));
    const auto createdPoint = sceneCenter(item("mediaNoteCreated"));
    QTest::touchEvent(window, touch).press(0, createdPoint, window);
    QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 200);
    QTest::touchEvent(window, touch).release(0, createdPoint, window);
    QTRY_COMPARE(QGuiApplication::clipboard()->text(), QLocale().toString(created, QLocale::ShortFormat));
    QCOMPARE(item("mediaNoteDetails")->property("text").toString(), QStringLiteral("Format: PNG"));
    QTRY_VERIFY(item("mediaNoteResolution") && item("mediaNoteResolution")->isVisible());
    QCOMPARE(item("mediaNoteResolution")->property("text").toString(), QStringLiteral("Resolution: 8 × 8"));
    saveScreenshot(window, QStringLiteral("phone-media-note.png"));
    QTRY_VERIFY(item("mediaNoteLocation") && item("mediaNoteLocation")->isVisible());
    revealControl(item("mediaNoteLocation"));
    QVERIFY(!window->grabWindow().isNull());
    tap(sceneCenter(item("mediaNoteLocation")));
    waitForLayers(window);
    map->clearSelectedPlace();
    // Grabbing a frame synchronously competes with the map's symbol updates.
    // Let the renderer process updates between captures.
    const QDeadlineTimer pinDeadline(10000);
    bool pinVisible = showsMediaPin(window);
    while (!pinVisible && !pinDeadline.hasExpired()) {
        QTest::qWait(100);
        pinVisible = showsMediaPin(window);
    }
    if (!pinVisible)
        saveScreenshot(window, QStringLiteral("phone-media-note-pin-missing.png"));
    QVERIFY(pinVisible);
    QTRY_VERIFY_WITH_TIMEOUT(hasMapDetail(mapImage(window)), 10000);
    saveScreenshot(window, QStringLiteral("phone-media-note-pin.png"));
    QSignalSpy selection(map, &MapView::mediaNoteSelected);
    tap(sceneCenter(map));
    QTRY_COMPARE(selection.size(), 1);
    QTRY_VERIFY(item("openMediaNote") && item("openMediaNote")->isVisible());
    QCOMPARE(selection.first().at(0).toString(), fileName);
    QTRY_VERIFY(item("saveMediaNoteCopy") && item("saveMediaNoteCopy")->isVisible());

    waitForLayers(window);
    const QPointF favoriteLocation(24.162, 56.925);
    QVERIFY(favorites.add(QStringLiteral("River crossing"), QStringLiteral("Trip"), favoriteLocation));
    QVERIFY(notes.attachToFavorite(fileName, 0, favorites.favoriteDetails(0)));
    QTRY_VERIFY(item("renameMediaNote") && item("renameMediaNote")->isVisible());
    revealControl(item("renameMediaNote"));
    tap(sceneCenter(item("renameMediaNote")));
    QTRY_VERIFY(item("mediaNoteDescription") && item("mediaNoteDescription")->isVisible());
    QTRY_VERIFY(item("mediaNoteDescription")->hasActiveFocus());
    for (const char key : QByteArray("river bank"))
        QTest::keyClick(window, key);
    QTRY_COMPARE(item("mediaNoteDescription")->property("text").toString(), QStringLiteral("river bank"));
    tap(sceneCenter(item("confirmMediaNoteRename")));
    const auto renamed = QStringLiteral("river bank Photo_2026-01-02_03-04-05_0wJdvAa0--.png");
    QTRY_VERIFY(!notes.details(renamed).isEmpty());
    QCOMPARE(notes.pins().first().id, renamed);
    QVERIFY(notes.attachedFavorites(fileName).isEmpty());
    const auto attachedToBridge = notes.attachedFavorites(renamed);
    QCOMPARE(attachedToBridge.size(), 1);
    revealControl(item("deleteMediaNote"));
    tap(sceneCenter(item("deleteMediaNote")));
    QTRY_VERIFY(item("confirmMediaNoteDelete") && item("confirmMediaNoteDelete")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-delete-media-note.png"));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!item("confirmMediaNoteDelete") || !item("confirmMediaNoteDelete")->isVisible());
    QCOMPARE(notes.notes().size(), 1);
    QCOMPARE(notes.attachedFavorites(renamed).size(), 1);
    tap(sceneCenter(item("deleteMediaNote")));
    QTRY_VERIFY(item("confirmMediaNoteDelete") && item("confirmMediaNoteDelete")->isVisible());
    tap(sceneCenter(item("confirmMediaNoteDelete")));
    QTRY_VERIFY(notes.notes().isEmpty());
    QVERIFY(notes.attachedFavorites(renamed).isEmpty());
    QTRY_VERIFY(item("showMediaNotes")->isVisible());

    const auto secondName = QStringLiteral("Second.png");
    const auto secondPhoto = directory.filePath(secondName);
    QVERIFY(photo.save(secondPhoto));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(source)));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(secondPhoto)));
    QTRY_VERIFY(item("mediaLibrarySummary"));
    QTRY_VERIFY(item("mediaLibrarySummary")->property("text").toString().contains(QStringLiteral("Photos: 2")));
    const auto librarySize = QFileInfo(source).size() + QFileInfo(secondPhoto).size();
    QCOMPARE(item("mediaLibrarySummary")->property("text").toString().section(u'\n', 1),
             QStringLiteral("Total size: %1").arg(QLocale().formattedDataSize(librarySize)));
    QTRY_VERIFY(item("mediaNotesGridView") && item("mediaNotesGridView")->isVisible());
    window->grabWindow();
    tap(sceneCenter(item("mediaNotesGridView")));
    QTRY_VERIFY(notes.gridView());
    MediaNotes reopened(directory.filePath(QStringLiteral("avnotes")), settings, profiles);
    QVERIFY(reopened.gridView());
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-1"));
    QTRY_COMPARE(sceneCenter(item("mediaNote-0")).y(), sceneCenter(item("mediaNote-1")).y());
    saveScreenshot(window, QStringLiteral("phone-media-grid.png"));
    QTRY_VERIFY(item("mediaNote-0") && item("mediaNote-0")->isVisible());
    window->grabWindow();
    tap(sceneCenter(item("mediaNote-0")));
    auto *page = item("mediaNotesPage");
    QVERIFY(page);
    QTRY_COMPARE(page->property("noteId").toString(), fileName);
    QTRY_VERIFY(item("nextMediaNote") && item("nextMediaNote")->isEnabled());
    window->grabWindow();
    tap(sceneCenter(item("nextMediaNote")));
    QTRY_COMPARE(page->property("noteId").toString(), secondName);
    QVERIFY(!item("nextMediaNote")->isEnabled());
    tap(sceneCenter(item("previousMediaNote")));
    QTRY_COMPARE(page->property("noteId").toString(), fileName);
    QVERIFY(!item("previousMediaNote")->isEnabled());
    saveScreenshot(window, QStringLiteral("phone-media-gallery.png"));

    QVERIFY(notes.attachToFavorite(fileName, 0, favorites.favoriteDetails(0)));
    QTRY_VERIFY(item("mediaAttachedFavorite") && item("mediaAttachedFavorite")->isVisible());
    QCOMPARE(item("mediaAttachedFavorite")->property("text").toString(), QStringLiteral("River crossing · Trip"));
    revealControl(item("detachMediaFavorite"));
    QVERIFY(!window->grabWindow().isNull());
    tap(sceneCenter(item("detachMediaFavorite")));
    QTRY_VERIFY(item("confirmDetachMediaFavorite") && item("confirmDetachMediaFavorite")->isVisible());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!item("confirmDetachMediaFavorite") || !item("confirmDetachMediaFavorite")->isVisible());
    QCOMPARE(notes.attachedFavorites(fileName).size(), 1);
    revealControl(item("detachMediaFavorite"));
    tap(sceneCenter(item("detachMediaFavorite")));
    QTRY_VERIFY(item("confirmDetachMediaFavorite") && item("confirmDetachMediaFavorite")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    tap(sceneCenter(item("confirmDetachMediaFavorite")));
    QTRY_VERIFY(notes.attachedFavorites(fileName).isEmpty());
    QVERIFY(QFileInfo::exists(notes.localUrl(fileName).toLocalFile()));
    QVERIFY(notes.attachToFavorite(fileName, 0, favorites.favoriteDetails(0)));
    QTRY_VERIFY(item("mediaAttachedFavorite") && item("mediaAttachedFavorite")->isVisible());
    auto *favoriteControl = item("mediaAttachedFavorite");
    auto visibleRect = [&] {
        QRectF bounds(QPointF(0, 0), QSizeF(window->size()));
        for (auto *parent = favoriteControl->parentItem(); parent; parent = parent->parentItem()) {
            if (parent->clip())
                bounds = bounds.intersected(parent->mapRectToScene(parent->boundingRect()));
        }
        return bounds;
    };
    auto controlRect = [&] { return favoriteControl->mapRectToScene(favoriteControl->boundingRect()); };
    for (int attempt = 0; attempt < 4 && !visibleRect().contains(controlRect()); ++attempt) {
        const auto clip = visibleRect();
        const QPoint start(qRound(clip.center().x()), qRound(clip.top() + clip.height() * 0.75));
        const QPoint end(qRound(clip.center().x()), qRound(clip.top() + clip.height() * 0.30));
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 8; ++step) {
            QTest::qWait(25);
            QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 8, window);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
        QTest::qWait(500);
    }
    QTRY_VERIFY(favoriteControl->isVisible() && favoriteControl->isEnabled()
                && visibleRect().contains(controlRect()));
    QVERIFY(!window->grabWindow().isNull());
    saveScreenshot(window, QStringLiteral("phone-media-favorite-before-map.png"));
    tap(sceneCenter(favoriteControl));
    QTRY_VERIFY(QLineF(map->center(), favoriteLocation).length() < 0.00005);

    const auto videoFixture = QFINDTESTDATA("../../fixtures/media-details.webm");
    const auto wideVideoFixture = QFINDTESTDATA("../../fixtures/media-details-wide.webm");
    QVERIFY(!videoFixture.isEmpty());
    QVERIFY(!wideVideoFixture.isEmpty());
    QVERIFY(notes.importFile(QUrl::fromLocalFile(videoFixture)));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(wideVideoFixture)));
    notes.setSortMode(MediaNotes::SizeAscending);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    auto *videoPage = item("mediaNotesPage");
    QTRY_VERIFY(videoPage && videoPage->isVisible());
    QVERIFY(videoPage->setProperty("noteId", QStringLiteral("media-details.webm")));
    QTRY_VERIFY(item("mediaNoteResolution") && item("mediaNoteResolution")->isVisible());
    QCOMPARE(item("mediaNoteResolution")->property("text").toString(), QStringLiteral("Resolution: 64 × 48"));
    QCOMPARE(item("mediaNotePlaybackTime")->property("text").toString(), QStringLiteral("0:00 / 0:02"));
    QCOMPARE(item("openMediaNote")->property("text").toString(), QStringLiteral("Play"));

    QTRY_VERIFY(item("nextMediaNote") && item("nextMediaNote")->isVisible()
                && item("nextMediaNote")->isEnabled());
    tap(sceneCenter(item("nextMediaNote")));
    QCOMPARE(videoPage->property("noteId").toString(), QStringLiteral("media-details-wide.webm"));
    QVERIFY(item("mediaNoteResolution")->property("detailValue").toString() != QStringLiteral("64 × 48"));
    QTRY_COMPARE(item("mediaNoteResolution")->property("text").toString(), QStringLiteral("Resolution: 96 × 64"));
    QTRY_COMPARE(item("mediaNoteDuration")->property("text").toString(), QStringLiteral("Duration: 00:03"));
    saveScreenshot(window, QStringLiteral("phone-media-second-video-resolution.png"));

    QTRY_VERIFY(item("previousMediaNote") && item("previousMediaNote")->isVisible()
                && item("previousMediaNote")->isEnabled());
    tap(sceneCenter(item("previousMediaNote")));
    QCOMPARE(videoPage->property("noteId").toString(), QStringLiteral("media-details.webm"));
    QVERIFY(item("mediaNoteResolution")->property("detailValue").toString() != QStringLiteral("96 × 64"));
    QTRY_COMPARE(item("mediaNoteResolution")->property("text").toString(), QStringLiteral("Resolution: 64 × 48"));
    QTRY_COMPARE(item("mediaNoteDuration")->property("text").toString(), QStringLiteral("Duration: 00:02"));
    QVERIFY(plugins.setEnabled(id, false));
    QCOMPARE(map->mediaNotes(), nullptr);
    QVERIFY(notes.showOnMap());
}
