#include <OsmAndCore/QtExtensions.h>

#include "HistoryImportTest.h"
#include "backup/PlaceBackup.h"
#include "fixtures/MapDownloadFixtures.h"
#include "places/Favorites.h"
#include "search/SearchHistory.h"
#include "tracks/Tracks.h"

#include <QTemporaryDir>
#include <QtTest>

namespace {
void exportHistoryPair(const QTemporaryDir &directory, const QUrl &archive)
{
    Favorites favorites(directory.filePath("favorites.gpx"));
    Tracks tracks(directory.filePath("tracks"));
    SearchHistory search(directory.filePath("search.json"));
    SearchHistory navigation(directory.filePath("navigation.json"), nullptr, nullptr, SearchHistory::Source::Navigation);
    PlaceBackup backup(favorites, tracks);
    backup.setSearchHistory(&search);
    backup.setNavigationHistory(&navigation);
    QVERIFY(search.record("Search", {}, {24.15, 56.93}));
    QVERIFY(navigation.record("Station", {}, {25.0, 57.0}));
    QVERIFY2(backup.exportSelected(archive, false, false, false, false, true, false, false, false, true),
             qPrintable(backup.error()));
}

struct BlockedImport
{
    const QTemporaryDir &directory;
    const QUrl archive = QUrl::fromLocalFile(directory.filePath("both.osf"));
    const QString blockedParent = directory.filePath("blocked");
    Favorites rollbackFavorites{directory.filePath("rollback/favorites.gpx")};
    Tracks rollbackTracks{directory.filePath("rollback/tracks")};

    void prepare()
    {
        exportHistoryPair(directory, archive);
        if (QTest::currentTestFailed())
            return;
        QVERIFY(MapDownloadFixtures::writeFile(blockedParent, QByteArrayLiteral("not a directory")));
    }
};
}

void HistoryImportTest::rejectsMalformedNavigation()
{
    using namespace MapDownloadFixtures;
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto archive = QUrl::fromLocalFile(directory.filePath("both.osf"));
    exportHistoryPair(directory, archive);
    if (QTest::currentTestFailed())
        return;
    Favorites restoredFavorites(directory.filePath("restored/favorites.gpx"));
    Tracks restoredTracks(directory.filePath("restored/tracks"));
    SearchHistory restoredSearch(directory.filePath("restored/search.json"));
    SearchHistory restoredNavigation(directory.filePath("restored/navigation.json"), nullptr, nullptr,
                                     SearchHistory::Source::Navigation);
    PlaceBackup restored(restoredFavorites, restoredTracks);
    restored.setSearchHistory(&restoredSearch);
    restored.setNavigationHistory(&restoredNavigation);
    QVERIFY2(restored.importSelected(archive, false, false, false, false, true, false, false, false, true),
             qPrintable(restored.error()));
    QCOMPARE(restoredSearch.count(), 1);
    QCOMPARE(restoredNavigation.count(), 1);
    QCOMPARE(restoredSearch.matching("search").size(), 1);
    QCOMPARE(restoredNavigation.matching("station").size(), 1);
    QCOMPARE(restoredSearch.matching("station").size(), 0);
    QCOMPARE(restoredNavigation.matching("search").size(), 0);
    const auto beforeSearch = restoredSearch.backupEntries();
    const auto beforeNavigation = restoredNavigation.backupEntries();
    const auto malformed = directory.filePath("malformed.osf");
    QVERIFY(writeFile(malformed, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"SEARCH_HISTORY","file":"search_history.json"},{"type":"NAVIGATION_HISTORY","file":"navigation_history.json"}]})"},
        {"search_history.json", R"({"items":[{"latitude":1,"longitude":2,"pointDescription":"location#New","lastAccessedTime":1}]})"},
        {"navigation_history.json", R"({"items":[{"latitude":999,"longitude":2,"pointDescription":"location#Bad","lastAccessedTime":1}]})"}
    })));
    QVERIFY(!restored.importSelected(QUrl::fromLocalFile(malformed), false, false, false, false, true, false, false, false, true));
    QCOMPARE(restoredSearch.count(), 1);
    QCOMPARE(restoredNavigation.count(), 1);

    const auto wrongSource = directory.filePath("wrong-source.osf");
    QVERIFY(writeFile(wrongSource, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"NAVIGATION_HISTORY","file":"navigation_history.json"}]})"},
        {"navigation_history.json", R"({"items":[{"latitude":1,"longitude":2,"pointDescription":"location#Wrong","lastAccessedTime":1,"source":"SEARCH"}]})"}
    })));
    QVERIFY(!restored.importSelected(QUrl::fromLocalFile(wrongSource), false, false, false, false, false, false, false, false, true));
    QCOMPARE(restoredNavigation.count(), 1);
    const auto invalidSource = directory.filePath("invalid-source.osf");
    QVERIFY(writeFile(invalidSource, archiveBytes({
        {"items.json", R"({"version":3,"items":[{"type":"NAVIGATION_HISTORY","file":"navigation_history.json"}]})"},
        {"navigation_history.json", R"({"items":[{"latitude":1,"longitude":2,"pointDescription":"location#Wrong","lastAccessedTime":1,"source":42}]})"}
    })));
    QVERIFY(!restored.importSelected(QUrl::fromLocalFile(invalidSource), false, false, false, false, false, false, false, false, true));
    QCOMPARE(restoredNavigation.count(), 1);
    QCOMPARE(restoredSearch.backupEntries(), beforeSearch);
    QCOMPARE(restoredNavigation.backupEntries(), beforeNavigation);
    SearchHistory searchReloaded(directory.filePath("restored/search.json"));
    SearchHistory navigationReloaded(directory.filePath("restored/navigation.json"), nullptr, nullptr,
                                     SearchHistory::Source::Navigation);
    QCOMPARE(searchReloaded.backupEntries(), beforeSearch);
    QCOMPARE(navigationReloaded.backupEntries(), beforeNavigation);
}

void HistoryImportTest::rollsBackSearchOnNavigationFailure()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    BlockedImport fixture{directory};
    fixture.prepare();
    if (QTest::currentTestFailed())
        return;
    SearchHistory blockedNavigation(fixture.blockedParent + "/navigation.json", nullptr, nullptr,
                                    SearchHistory::Source::Navigation);
    SearchHistory rollbackSearch(directory.filePath("rollback/search.json"));
    QVERIFY(rollbackSearch.record("Existing", {}, {4.0, 5.0}));
    const auto before = rollbackSearch.backupEntries();
    PlaceBackup rollbackBackup(fixture.rollbackFavorites, fixture.rollbackTracks);
    rollbackBackup.setSearchHistory(&rollbackSearch);
    rollbackBackup.setNavigationHistory(&blockedNavigation);
    QVERIFY(!rollbackBackup.importSelected(fixture.archive, false, false, false, false, true, false, false, false, true));
    QCOMPARE(rollbackSearch.backupEntries(), before);
    SearchHistory rollbackReloaded(directory.filePath("rollback/search.json"));
    QCOMPARE(rollbackReloaded.backupEntries(), before);
}

void HistoryImportTest::preservesIndependentWriter()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    BlockedImport fixture{directory};
    fixture.prepare();
    if (QTest::currentTestFailed())
        return;
    // A separate history provider may replace the file while a later save fails.
    const auto concurrentPath = directory.filePath("concurrent/search.json");
    SearchHistory concurrentSearch(concurrentPath);
    QVERIFY(concurrentSearch.record("Existing", {}, {4.0, 5.0}));
    SearchHistory independentWriter(concurrentPath);
    SearchHistory failingNavigation(fixture.blockedParent + "/other-navigation.json", nullptr, nullptr,
                                    SearchHistory::Source::Navigation);
    PlaceBackup concurrentBackup(fixture.rollbackFavorites, fixture.rollbackTracks);
    concurrentBackup.setSearchHistory(&concurrentSearch);
    concurrentBackup.setNavigationHistory(&failingNavigation);
    bool writerRan = false;
    bool writerSaved = false;
    QJsonArray independentContents;
    QObject observer;
    connect(&failingNavigation, &SearchHistory::errorChanged, &observer, [&] {
        writerRan = true;
        writerSaved = independentWriter.record("Independent", {}, {7.0, 8.0});
        SearchHistory onDisk(concurrentPath);
        independentContents = onDisk.backupEntries();
    });
    QVERIFY(!concurrentBackup.importSelected(fixture.archive, false, false, false, false, true, false, false, false, true));
    QVERIFY(writerRan);
    QVERIFY(writerSaved);
    QCOMPARE(independentContents.size(), 2);
    QCOMPARE(independentWriter.matching("Independent").size(), 1);
    SearchHistory afterConcurrentFailure(concurrentPath);
    QCOMPARE(afterConcurrentFailure.backupEntries(), independentContents);
    QCOMPARE(afterConcurrentFailure.matching("Independent").size(), 1);
    QVERIFY(concurrentBackup.error().contains(QStringLiteral("could not be rolled back")));
}

void HistoryImportTest::preservesReplacementProvider()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    BlockedImport fixture{directory};
    fixture.prepare();
    if (QTest::currentTestFailed())
        return;
    // Replacing the registered provider must not restore the old snapshot to it.
    SearchHistory original(directory.filePath("provider/original.json"));
    QVERIFY(original.record("Original", {}, {4.0, 5.0}));
    const auto originalBefore = original.backupEntries();
    SearchHistory replacement(directory.filePath("provider/replacement.json"));
    QVERIFY(replacement.record("Replacement", {}, {7.0, 8.0}));
    const auto replacementBefore = replacement.backupEntries();
    SearchHistory failingAfterReplacement(fixture.blockedParent + "/replacement-navigation.json", nullptr, nullptr,
                                          SearchHistory::Source::Navigation);
    PlaceBackup replacementBackup(fixture.rollbackFavorites, fixture.rollbackTracks);
    replacementBackup.setSearchHistory(&original);
    replacementBackup.setNavigationHistory(&failingAfterReplacement);
    bool replaced = false;
    QObject observer;
    connect(&failingAfterReplacement, &SearchHistory::errorChanged, &observer, [&] {
        replaced = true;
        replacementBackup.setSearchHistory(&replacement);
    });
    QVERIFY(!replacementBackup.importSelected(fixture.archive, false, false, false, false, true, false, false, false, true));
    QVERIFY(replaced);
    QVERIFY(!replacementBackup.error().contains(QStringLiteral("could not be rolled back")));
    QCOMPARE(replacement.backupEntries(), replacementBefore);
    SearchHistory replacementReloaded(directory.filePath("provider/replacement.json"));
    QCOMPARE(replacementReloaded.backupEntries(), replacementBefore);
    SearchHistory originalReloaded(directory.filePath("provider/original.json"));
    QCOMPARE(originalReloaded.backupEntries(), originalBefore);
}

void HistoryImportTest::preservesNewerSearchEdit()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    BlockedImport fixture{directory};
    fixture.prepare();
    if (QTest::currentTestFailed())
        return;
    // A newer write through the same provider is also independent of the import.
    SearchHistory reentrantSearch(directory.filePath("reentrant/search.json"));
    QVERIFY(reentrantSearch.record("Existing", {}, {4.0, 5.0}));
    SearchHistory failingAfterEdit(fixture.blockedParent + "/edit-navigation.json", nullptr, nullptr,
                                   SearchHistory::Source::Navigation);
    PlaceBackup editedBackup(fixture.rollbackFavorites, fixture.rollbackTracks);
    editedBackup.setSearchHistory(&reentrantSearch);
    editedBackup.setNavigationHistory(&failingAfterEdit);
    bool editSaved = false;
    QObject observer;
    connect(&failingAfterEdit, &SearchHistory::errorChanged, &observer, [&] {
        editSaved = reentrantSearch.record("Newer", {}, {9.0, 10.0});
    });
    QVERIFY(!editedBackup.importSelected(fixture.archive, false, false, false, false, true, false, false, false, true));
    QVERIFY(editSaved);
    QVERIFY(editedBackup.error().contains(QStringLiteral("could not be rolled back")));
    QCOMPARE(reentrantSearch.matching("Newer").size(), 1);
    SearchHistory editedReloaded(directory.filePath("reentrant/search.json"));
    QCOMPARE(editedReloaded.backupEntries(), reentrantSearch.backupEntries());
    QCOMPARE(editedReloaded.matching("Newer").size(), 1);
}
