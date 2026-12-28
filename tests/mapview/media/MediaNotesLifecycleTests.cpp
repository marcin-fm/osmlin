#include "mapview/media/MediaNotesTest.h"
#include "mapview/media/MediaTestSupport.h"
#include "places/Favorites.h"
#include "media/MediaNotes.h"
#include "settings/ApplicationProfiles.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MediaTestSupport;

void MediaNotesTest::countsFavoritesWithDuplicateMediaLinks()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto duplicatePath = directory.filePath(QStringLiteral("duplicate-links.gpx"));
    QVERIFY(writeFixture(duplicatePath, R"(<gpx version="1.1" creator="osmlin" xmlns="http://www.topografix.com/GPX/1/1">
        <wpt lat="2" lon="1"><name>One</name><link href="osmand://media/A.jpg"/><link href="osmand://media/A.jpg"/></wpt>
        <wpt lat="4" lon="3"><name>Two</name><link href="osmand://media/A.jpg"/></wpt></gpx>)"));
    Favorites duplicateFavorites(duplicatePath);
    QCOMPARE(duplicateFavorites.favoritesWithMedia(QUrl(QStringLiteral("osmand://media/A.jpg"))).size(), 2);
    const auto duplicateSummary = duplicateFavorites.mediaAttachmentSummaries().value(QStringLiteral("osmand://media/A.jpg")).toMap();
    QCOMPARE(duplicateSummary.value(QStringLiteral("count")).toInt(), 2);
    QCOMPARE(duplicateSummary.value(QStringLiteral("name")).toString(), QStringLiteral("Two"));
}

void MediaNotesTest::managesMediaNoteLifecycle()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto library = directory.filePath(QStringLiteral("avnotes"));
    ApplicationProfiles profiles(settings);
    MediaNotes notes(library, settings, profiles);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    notes.setFavorites(&favorites);
    const auto legacy = QStringLiteral("Wind_@AAAAAAA--.1.3gp");
    const auto legacySource = directory.filePath(legacy);
    QVERIFY(writeFixture(legacySource, "test fixture"));
    QVERIFY(notes.importFile(QUrl::fromLocalFile(legacySource)));
    const QDateTime fileTime(QDate(2030, 1, 2), QTime(3, 4, 5), QTimeZone::UTC);
    QFile legacyFile(QDir(library).filePath(legacy));
    QVERIFY(legacyFile.open(QIODevice::ReadOnly));
    QVERIFY(legacyFile.setFileTime(fileTime, QFileDevice::FileModificationTime));
    notes.refresh();
    QSettings reopenedSettings(settings.fileName(), QSettings::IniFormat);
    ApplicationProfiles reopenedProfiles(reopenedSettings);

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
}

void MediaNotesTest::reportsMissingMediaWithSelection()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto library = directory.filePath(QStringLiteral("avnotes"));
    QVERIFY(QDir().mkpath(library));
    ApplicationProfiles profiles(settings);
    MediaNotes notes(library, settings, profiles);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    notes.setFavorites(&favorites);
    QVERIFY(favorites.add(QStringLiteral("Homeward"), QStringLiteral("Trip"), QPointF(1, 2)));
    QVERIFY(favorites.add(QStringLiteral("Crossing"), QStringLiteral("Trip"), QPointF(3, 4)));
    const auto favoritesPath = directory.filePath(QStringLiteral("favorites.gpx"));
    const auto savedFavorites = directory.filePath(QStringLiteral("favorites-original.gpx"));
    QObject selection;
    QObject otherSelection;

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
    const auto symlinkTarget = directory.filePath(QStringLiteral("symlink-target.bin"));
    QVERIFY(writeFixture(symlinkTarget, "nonempty regular file"));
    QVERIFY(QFile::link(symlinkTarget, stalePath));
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
}
