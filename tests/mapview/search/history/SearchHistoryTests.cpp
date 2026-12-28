#include <OsmAndCore/QtExtensions.h>

#include "SearchHistoryTest.h"
#include "BlockedHistoryFile.h"
#include "search/MapSearch.h"
#include "search/SearchHistory.h"
#include "tracks/Tracks.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QGeoCoordinate>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <QSettings>
#include <QTemporaryDir>
#include <QTranslator>
#include <QtTest>

#include <algorithm>
#include <utility>

void SearchHistoryTest::rejectsReentrantSearchHistoryWrites()
{
    const QTemporaryDir directory;
    for (const bool before : {true, false}) {
        const auto path = directory.filePath(before ? "before.json" : "after.json");
        SearchHistory history(path);
        bool attempted = false;
        bool nested = false;
        const auto callback = [&] {
            if (attempted)
                return;
            attempted = true;
            nested = history.record(QStringLiteral("Nested"), {}, {10, 20});
        };
        if (before)
            connect(&history, &QAbstractItemModel::modelAboutToBeReset, &history, callback, Qt::DirectConnection);
        else
            connect(&history, &QAbstractItemModel::modelReset, &history, callback, Qt::DirectConnection);
        QVERIFY(history.record(QStringLiteral("Outer"), {}, {24, 56}));
        QVERIFY(attempted);
        SearchHistory reopened(path);
        QCOMPARE(history.backupEntries(), reopened.backupEntries());
        QVERIFY(!nested);
        QVERIFY(history.record(QStringLiteral("Later"), {}, {11, 21}));
        SearchHistory later(path);
        QCOMPARE(history.backupEntries(), later.backupEntries());
        QCOMPARE(history.count(), 2);
    }
}

void SearchHistoryTest::rejectsCorruptHistoryFrequency()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto corruptPath = directory.filePath(QStringLiteral("invalid-frequency.json"));
    const QByteArray original = R"([{"title":"Test","latitude":5,"longitude":6,"lastAccessed":1000,"frequency":[1,2,"bad",4,5,6]}])";
    QFile corrupt(corruptPath);
    QVERIFY(corrupt.open(QIODevice::WriteOnly));
    QCOMPARE(corrupt.write(original), qint64(original.size()));
    corrupt.close();
    SearchHistory history(corruptPath);
    QVERIFY(!history.error().isEmpty());
    QVERIFY(!history.record(QStringLiteral("New"), {}, {6, 5}));
    QVERIFY(!history.clear());
    QVERIFY(corrupt.open(QIODevice::ReadOnly));
    QCOMPARE(corrupt.readAll(), original);
}

void SearchHistoryTest::retainsImportedHistoryIdentity()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto identityPath = directory.filePath(QStringLiteral("identity.json"));
    SearchHistory identity(identityPath);
    const QJsonObject imported{{"latitude", 5.0}, {"longitude", 6.0},
        {"pointDescription", "location#Station"}, {"displayName", "Station"},
        {"lastAccessedTime", 1000}, {"source", "SEARCH"}, {"objectType", "POI"},
        {"poiCategoryKey", "transport"}, {"address", "Old address"}};
    QVERIFY(identity.importBackup(QJsonArray{imported}));
    QVERIFY(identity.record(QStringLiteral("Station"), QStringLiteral("New address"), {6, 5}));
    QCOMPARE(identity.count(), 1);
    auto saved = identity.backupEntries().first().toObject();
    QCOMPARE(saved.value("poiCategoryKey").toString(), QStringLiteral("transport"));
    QCOMPARE(saved.value("address").toString(), QStringLiteral("New address"));
    QVERIFY(identity.record(QStringLiteral("Station"), {}, {6, 5}));
    QCOMPARE(identity.count(), 1);
    SearchHistory reopened(identityPath);
    saved = reopened.backupEntries().first().toObject();
    QCOMPARE(saved.value("address").toString(), QStringLiteral("New address"));
    QCOMPARE(saved.value("poiCategoryKey").toString(), QStringLiteral("transport"));
    QVERIFY(reopened.record(QStringLiteral("Station"), {}, {7, 5}));
    QCOMPARE(reopened.count(), 2);
}

void SearchHistoryTest::matchesNormalizedHistoryWords()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto matchingPath = directory.filePath(QStringLiteral("collation-history.json"));
    SearchHistory history(matchingPath);
    QVERIFY(history.record(QStringLiteral("Café de l'Église"), {}, {24, 56}));
    QVERIFY(history.record(QStringLiteral("North-West station"), {}, {25, 56}));
    QVERIFY(history.record(QStringLiteral("Москва"), {}, {26, 56}));
    QVERIFY(!history.record(QStringLiteral("Invalid"), {}, {181, 0}));
    SearchHistory reloadedMatching(matchingPath);
    QCOMPARE(reloadedMatching.matching(QStringLiteral("cafe")).size(), 1);
    QCOMPARE(reloadedMatching.matching(QStringLiteral("МОСК")).size(), 1);
    QVERIFY(reloadedMatching.matching(QStringLiteral("осква")).isEmpty());
    QCOMPARE(reloadedMatching.matching(QStringLiteral("northwest")).size(), 1);
    QCOMPARE(reloadedMatching.matching(QStringLiteral("west")).size(), 1);
    QVERIFY(reloadedMatching.matching(QStringLiteral("orth")).isEmpty());
    QCOMPARE(reloadedMatching.matching(QStringLiteral("cafe, de")).size(), 1);
    QCOMPARE(reloadedMatching.matching(QStringLiteral("caf")).size(), 1);
    QVERIFY(reloadedMatching.matching(QStringLiteral("caf ")).isEmpty());
    QCOMPARE(reloadedMatching.count(), 3);
}

void SearchHistoryTest::storesSearchHistory()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("search-history.json"));
    const QPointF first(24.1, 56.95);
    const QPointF second(13.738, 51.049);
    {
        SearchHistory history(path);
        QCOMPARE(history.rowCount(), 0);
        QVERIFY(!history.record(QStringLiteral("Bad coordinate"), {}, {181, 0}));
        QVERIFY(history.record(QStringLiteral("First"), QStringLiteral("Address"), first));
        QVERIFY(history.record(QStringLiteral("Second"), QStringLiteral("Coordinates"), second));
        QVERIFY(history.record(QStringLiteral("First"), QStringLiteral("Address"), first));
        QCOMPARE(history.rowCount(), 2);
        const auto titleRole = history.roleNames().key("placeTitle");
        QCOMPARE(history.data(history.index(0), titleRole).toString(), QStringLiteral("First"));
        QCOMPARE(history.matching(QStringLiteral("fir")).size(), 1);
        QCOMPARE(history.matching(QStringLiteral("z")).size(), 2);
        QVERIFY(history.matching(QStringLiteral("zz")).isEmpty());
        QCOMPARE(history.matching(QStringLiteral("FIR")).constFirst().toMap().value(QStringLiteral("location")).toPointF(), first);
        QVERIFY(history.matching(QStringLiteral("irs")).isEmpty());
        QVERIFY(history.matching(QStringLiteral(" ")).isEmpty());
        QVERIFY(history.record(QStringLiteral("First avenue"), {}, second));
        QVERIFY(history.record(QStringLiteral("First square"), QStringLiteral("Address"), first));
        const auto matches = history.matching(QStringLiteral("first"));
        QCOMPARE(matches.size(), 3);
        QCOMPARE(matches.first().toMap().value(QStringLiteral("title")).toString(), QStringLiteral("First"));
        int avenueRow = -1;
        for (int row = 0; row < history.rowCount(); ++row)
            if (history.data(history.index(row), titleRole).toString() == QStringLiteral("First avenue"))
                avenueRow = row;
        QVERIFY(history.remove(avenueRow));
        int squareRow = -1;
        for (int row = 0; row < history.rowCount(); ++row)
            if (history.data(history.index(row), titleRole).toString() == QStringLiteral("First square"))
                squareRow = row;
        QVERIFY(history.remove(squareRow));
    }

    SearchHistory restored(path);
    QCOMPARE(restored.rowCount(), 2);
    const auto locationRole = restored.roleNames().key("placeLocation");
    QCOMPARE(restored.data(restored.index(0), locationRole).toPointF(), first);
    QVERIFY(restored.remove(0));
    SearchHistory afterRemoval(path);
    QCOMPARE(afterRemoval.rowCount(), 1);
    QCOMPARE(afterRemoval.data(afterRemoval.index(0), locationRole).toPointF(), second);

    QSettings settings(directory.filePath(QStringLiteral("search.ini")), QSettings::IniFormat);
    SearchHistory withSettings(path, &settings);
    QVERIFY(withSettings.enabled());
    const auto navigationPath = directory.filePath(QStringLiteral("navigation.json"));
    SearchHistory navigation(navigationPath, &settings, nullptr, SearchHistory::Source::Navigation);
    QVERIFY(navigation.record(QStringLiteral("Second destination"), {}, first));
    QCOMPARE(withSettings.matchingWithNavigation(QStringLiteral("second"), &navigation).size(), 2);
    auto combined = withSettings.combinedHistory(&navigation);
    QCOMPARE(combined.size(), 2);
    const auto navigationRow = std::find_if(combined.cbegin(), combined.cend(), [](const QVariant &row) {
        return row.toMap().value(QStringLiteral("historyNavigation")).toBool();
    });
    QVERIFY(navigationRow != combined.cend());
    QCOMPARE(navigationRow->toMap().value(QStringLiteral("historySourceRow")).toInt(), 0);
    QCOMPARE(navigationRow->toMap().value(QStringLiteral("placeTitle")).toString(), QStringLiteral("Second destination"));
    QVERIFY(navigation.record(QStringLiteral("Second"), {}, second));
    combined = withSettings.combinedHistory(&navigation);
    QCOMPARE(combined.size(), 3);
    const auto sourceMatches = withSettings.matchingWithNavigation(QStringLiteral("second"), &navigation);
    const auto navMatch = std::find_if(sourceMatches.cbegin(), sourceMatches.cend(), [](const QVariant &row) {
        return row.toMap().value(QStringLiteral("historyNavigation")).toBool()
            && row.toMap().value(QStringLiteral("title")).toString() == QStringLiteral("Second");
    });
    QVERIFY(navMatch != sourceMatches.cend());
    const QString navToken = navMatch->toMap().value(QStringLiteral("historyEntryToken")).toString();
    QVERIFY(!navToken.isEmpty());
    const auto searchBeforeAccess = withSettings.backupEntries();
    const auto navBeforeAccess = navigation.backupEntries();
    QVERIFY(!withSettings.accessEntry(navToken));
    QCOMPARE(withSettings.backupEntries(), searchBeforeAccess);
    QVERIFY(navigation.accessEntry(navToken));
    QCOMPARE(withSettings.backupEntries(), searchBeforeAccess);
    QVERIFY(navigation.backupEntries() != navBeforeAccess);
    SearchHistory navigationAfterAccess(navigationPath, &settings, nullptr, SearchHistory::Source::Navigation);
    QCOMPARE(navigationAfterAccess.backupEntries(), navigation.backupEntries());
    combined = withSettings.combinedHistory(&navigation);
    int sameNameCount = 0;
    for (const auto &row : std::as_const(combined)) {
        const auto entry = row.toMap();
        if (entry.value(QStringLiteral("placeTitle")).toString() == QStringLiteral("Second")) {
            ++sameNameCount;
            auto *source = entry.value(QStringLiteral("historyNavigation")).toBool() ? &navigation : &withSettings;
            const auto sourceIndex = source->index(entry.value(QStringLiteral("historySourceRow")).toInt());
            QCOMPARE(source->data(sourceIndex, source->roleNames().key("placeTitle")).toString(),
                     QStringLiteral("Second"));
        }
    }
    QCOMPARE(sameNameCount, 2);
    const auto duplicate = std::find_if(combined.cbegin(), combined.cend(), [](const QVariant &row) {
        const auto item = row.toMap();
        return item.value(QStringLiteral("historyNavigation")).toBool()
            && item.value(QStringLiteral("placeTitle")).toString() == QStringLiteral("Second");
    });
    QVERIFY(duplicate != combined.cend());
    QVERIFY(navigation.remove(duplicate->toMap().value(QStringLiteral("historySourceRow")).toInt()));
    QCOMPARE(withSettings.count(), 1);
    SearchHistory navigationAfterRemoval(navigationPath, &settings, nullptr, SearchHistory::Source::Navigation);
    QCOMPARE(navigationAfterRemoval.count(), 1);
    // Each store saves separately. A failed navigation write must not remove
    // that entry or alter the already committed search-store deletion.
    BlockedHistoryFile partialDeletion(navigationPath, QStringLiteral(".blocked"));
    QVERIFY(partialDeletion.block());
    QVERIFY(withSettings.removeSelected({0}));
    QVERIFY(!navigation.removeSelected({0}));
    QCOMPARE(withSettings.count(), 0);
    QCOMPARE(navigation.count(), 1);
    QVERIFY(!navigation.error().isEmpty());
    SearchHistory searchAfterRemoval(path, &settings);
    QCOMPARE(searchAfterRemoval.count(), 0);
    QVERIFY(partialDeletion.restore());
    QVERIFY(navigation.removeSelected({0}));
    QVERIFY(navigation.error().isEmpty());
    SearchHistory navigationAfterRetry(navigationPath, &settings, nullptr, SearchHistory::Source::Navigation);
    QCOMPARE(navigationAfterRetry.count(), 0);
    QVERIFY(navigation.record(QStringLiteral("Second destination"), {}, first));
    QVERIFY(withSettings.record(QStringLiteral("Second"), QStringLiteral("Coordinates"), second));
    withSettings.setEnabled(false);
    QVERIFY(withSettings.matching(QStringLiteral("second")).isEmpty());
    QCOMPARE(withSettings.matchingWithNavigation(QStringLiteral("second"), &navigation).size(), 1);
    QCOMPARE(withSettings.combinedHistory(&navigation).size(), 1);
    navigation.setEnabled(false);
    QVERIFY(withSettings.matchingWithNavigation(QStringLiteral("second"), &navigation).isEmpty());
    QVERIFY(withSettings.combinedHistory(&navigation).isEmpty());
    SearchHistory navigationRestored(navigationPath, &settings, nullptr, SearchHistory::Source::Navigation);
    QVERIFY(!navigationRestored.enabled());
    QCOMPARE(navigationRestored.count(), 1);
    navigationRestored.setEnabled(true);
    QCOMPARE(withSettings.matchingWithNavigation(QStringLiteral("second"), &navigationRestored).size(), 1);
    QVERIFY(withSettings.record(QStringLiteral("Ignored"), {}, first));
    QCOMPARE(withSettings.count(), 1);
    SearchHistory disabled(path, &settings);
    QVERIFY(!disabled.enabled());
}

void SearchHistoryTest::retainsNavigationAfterFailedRecord()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("history.ini")), QSettings::IniFormat);
    SearchHistory withSettings(directory.filePath(QStringLiteral("search.json")), &settings);
    withSettings.setEnabled(false);
    const auto navigationPath = directory.filePath(QStringLiteral("navigation.json"));
    const QPointF second(13.738, 51.049);
    SearchHistory navigationRestored(navigationPath, &settings, nullptr, SearchHistory::Source::Navigation);
    QVERIFY(navigationRestored.record(QStringLiteral("Second destination"), {}, {24.1, 56.95}));
    const auto before = navigationRestored.backupEntries();
    BlockedHistoryFile failedRecord(navigationPath);
    QVERIFY(failedRecord.block());
    QVERIFY(!navigationRestored.record(QStringLiteral("Second failed"), {}, second));
    QCOMPARE(withSettings.matchingWithNavigation(QStringLiteral("second"), &navigationRestored).size(), 1);
    QVERIFY(failedRecord.restore());
    QCOMPARE(navigationRestored.backupEntries(), before);
    SearchHistory persisted(navigationPath, &settings, nullptr, SearchHistory::Source::Navigation);
    QCOMPARE(persisted.backupEntries(), before);
}

void SearchHistoryTest::retriesClearWhileDisabled()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("search.json"));
    QSettings settings(directory.filePath(QStringLiteral("history.ini")), QSettings::IniFormat);
    SearchHistory withSettings(path, &settings);
    QVERIFY(withSettings.record(QStringLiteral("Second"), QStringLiteral("Coordinates"), {13.738, 51.049}));
    withSettings.setEnabled(false);
    SearchHistory disabled(path, &settings);
    QVERIFY(!disabled.enabled());
    BlockedHistoryFile failedClear(path);
    QVERIFY(failedClear.block());
    QVERIFY(!disabled.clear());
    QCOMPARE(disabled.count(), 1);
    QVERIFY(!disabled.error().isEmpty());
    QVERIFY(failedClear.restore());
    QVERIFY(disabled.clear());
    QCOMPARE(disabled.count(), 0);
    QVERIFY(disabled.error().isEmpty());
    SearchHistory afterClear(path, &settings);
    QCOMPARE(afterClear.count(), 0);
    QVERIFY(!afterClear.enabled());
}

static void checkCombinedChronology(SearchHistory &recentSearch, SearchHistory &recentNavigation)
{
    const QJsonObject older{{"latitude", 51.0}, {"longitude", 13.0},
                            {"pointDescription", "location#Older"},
                            {"lastAccessedTime", qint64(1700000000000)}, {"source", "SEARCH"}};
    const QJsonObject newer{{"latitude", 51.0}, {"longitude", 13.0},
                            {"pointDescription", "location#Newer"},
                            {"lastAccessedTime", qint64(1700000001000)}, {"source", "NAVIGATION"}};
    QVERIFY(recentSearch.importBackup(QJsonArray{older}));
    QVERIFY(recentNavigation.importBackup(QJsonArray{newer}));
    const auto ordered = recentSearch.combinedHistory(&recentNavigation);
    QCOMPARE(ordered.size(), 2);
    QCOMPARE(ordered.at(0).toMap().value(QStringLiteral("placeTitle")).toString(), QStringLiteral("Newer"));
    QCOMPARE(ordered.at(1).toMap().value(QStringLiteral("placeTitle")).toString(), QStringLiteral("Older"));
}

static void checkSuggestionOrder(SearchHistory &recentSearch, SearchHistory &recentNavigation, qint64 now)
{
    QJsonObject frequent{{"latitude", 51.0}, {"longitude", 13.0},
                         {"pointDescription", "location#Shared frequent"},
                         {"lastAccessedTime", now - 60'000}, {"source", "SEARCH"},
                         {"intervals", "5,60,1440,7200,14400,43200"},
                         {"intervalValues", "10000,10000,10000,10000,10000,10000"}};
    QJsonObject recent{{"latitude", 51.0}, {"longitude", 14.0},
                       {"pointDescription", "location#Shared recent"},
                       {"lastAccessedTime", now - 30'000}, {"source", "NAVIGATION"}};
    QVERIFY(recentSearch.importBackup(QJsonArray{frequent}));
    QVERIFY(recentNavigation.importBackup(QJsonArray{recent}));
    const auto chronological = recentSearch.combinedHistory(&recentNavigation);
    QCOMPARE(chronological.at(0).toMap().value(QStringLiteral("placeTitle")).toString(),
             QStringLiteral("Shared recent"));
    const auto ranked = recentSearch.matchingWithNavigation(QStringLiteral("shared"), &recentNavigation);
    QCOMPARE(ranked.size(), 2);
    QCOMPARE(ranked.at(0).toMap().value(QStringLiteral("title")).toString(),
             QStringLiteral("Shared frequent"));
    QCOMPARE(ranked.at(1).toMap().value(QStringLiteral("title")).toString(),
             QStringLiteral("Shared recent"));
    const auto filtered = recentSearch.filteredHistory(&recentNavigation, QStringLiteral("  HaReD Fr  "));
    QCOMPARE(filtered.size(), 1);
    QCOMPARE(filtered.first().toMap().value(QStringLiteral("placeTitle")).toString(),
             QStringLiteral("Shared frequent"));
    QVERIFY(recentSearch.filteredHistory(&recentNavigation, QStringLiteral("not present")).isEmpty());
    QCOMPARE(recentSearch.filteredHistory(&recentNavigation, QStringLiteral("  ")).size(), 4);
    QCOMPARE(filtered.first().toMap().value(QStringLiteral("historySection")).toString(),
             QDateTime::fromMSecsSinceEpoch(now - 60'000).date() == QDate::currentDate()
                 ? SearchHistory::tr("Today") : SearchHistory::tr("Yesterday"));
    const auto byDistance = recentSearch.historyByDistance(&recentNavigation, QStringLiteral("shared"),
                                                            QGeoCoordinate(51.0, 13.0));
    QCOMPARE(byDistance.size(), 2);
    QCOMPARE(byDistance.at(0).toMap().value(QStringLiteral("placeTitle")).toString(),
             QStringLiteral("Shared frequent"));
    QCOMPARE(byDistance.at(1).toMap().value(QStringLiteral("placeTitle")).toString(),
             QStringLiteral("Shared recent"));
    QVERIFY(byDistance.at(0).toMap().value(QStringLiteral("historySection")).toString().isEmpty());
    const auto noOrigin = recentSearch.historyByDistance(&recentNavigation, QStringLiteral("shared"),
                                                         QGeoCoordinate());
    QCOMPARE(noOrigin.at(0).toMap().value(QStringLiteral("placeTitle")).toString(),
             QStringLiteral("Shared recent"));
}

static void checkStoredHistoryLabels(SearchHistory &recentSearch, SearchHistory &recentNavigation,
                                     const QTemporaryDir &directory, qint64 now)
{
    QJsonObject typed{{"latitude", 51.0}, {"longitude", 15.0},
                       {"pointDescription", "poi.Coffee shop#Espresso"},
                       {"poiCategoryKey", "sustenance"}, {"poiSubtypeKey", "cafe"},
                      {"address", "Market square"},
                      {"lastAccessedTime", now}, {"source", "SEARCH"}};
    QVERIFY(recentSearch.importBackup(QJsonArray{typed}));
    const auto typedRows = recentSearch.filteredHistory(&recentNavigation, QStringLiteral("Espresso"));
    QCOMPARE(typedRows.size(), 1);
    QCOMPARE(typedRows.first().toMap().value(QStringLiteral("historyPoiCategoryKey")).toString(),
             QStringLiteral("sustenance"));
    QCOMPARE(typedRows.first().toMap().value(QStringLiteral("historyPoiSubtypeKey")).toString(),
             QStringLiteral("cafe"));
    QCOMPARE(typedRows.first().toMap().value(QStringLiteral("historyPointType")).toString(), QStringLiteral("poi"));
    QCOMPARE(recentSearch.filteredHistory(&recentNavigation, QStringLiteral("FEE SHOP")).size(), 1);
    QCOMPARE(recentSearch.filteredHistory(&recentNavigation, QStringLiteral("ket squ")).size(), 1);
    QJsonObject storedType{{"latitude", 51.0}, {"longitude", 17.0},
                           {"pointDescription", "location#Example"},
                           {"typeName", "Historic landmark"}, {"alternateName", "Ancient Citadel"},
                           {"lastAccessedTime", now}, {"source", "SEARCH"}};
    QVERIFY(recentSearch.importBackup(QJsonArray{storedType}));
    QCOMPARE(recentSearch.filteredHistory(&recentNavigation, QStringLiteral("TORIC LAND")).size(), 1);
    {
        SearchHistory reloaded(directory.filePath(QStringLiteral("recent-search.json")));
        const auto alternateRows = reloaded.filteredHistory(nullptr, QStringLiteral("CIENT CITA"));
        QCOMPARE(alternateRows.size(), 1);
        QCOMPARE(alternateRows.first().toMap().value(QStringLiteral("historyAlternateName")).toString(),
                 QStringLiteral("Ancient Citadel"));
        QVERIFY(reloaded.filteredHistory(nullptr, QStringLiteral("unknown citadel")).isEmpty());
    }
}

void SearchHistoryTest::ranksAndFiltersCombinedHistory()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    SearchHistory recentSearch(directory.filePath(QStringLiteral("recent-search.json")));
    SearchHistory recentNavigation(directory.filePath(QStringLiteral("recent-navigation.json")), nullptr, nullptr,
                                   SearchHistory::Source::Navigation);
    checkCombinedChronology(recentSearch, recentNavigation);
    if (QTest::currentTestFailed())
        return;
    // The History tab is chronological, while query suggestions use Android's
    // frequency-sensitive rank across both sources.
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    checkSuggestionOrder(recentSearch, recentNavigation, now);
    if (QTest::currentTestFailed())
        return;
    checkStoredHistoryLabels(recentSearch, recentNavigation, directory, now);
    if (QTest::currentTestFailed())
        return;
    QJsonObject filter{{"latitude", 51.0}, {"longitude", 16.0},
                       {"pointDescription", "custom_poi_filter#Cafes"},
                       {"lastAccessedTime", now}, {"source", "SEARCH"}};
    QVERIFY(recentSearch.importBackup(QJsonArray{filter}));
    const auto filterRows = recentSearch.filteredHistory(&recentNavigation, QStringLiteral("cafes"));
    QCOMPARE(filterRows.size(), 1);
    QVERIFY(filterRows.first().toMap().value(QStringLiteral("historyRequiresSource")).toBool());
    const auto sourceLast = recentSearch.historyByDistance(&recentNavigation, {}, QGeoCoordinate(51.0, 16.0));
    QCOMPARE(sourceLast.last().toMap().value(QStringLiteral("placeTitle")).toString(), QStringLiteral("Cafes"));
    const auto filterMatches = recentSearch.matchingWithNavigation(QStringLiteral("cafes"), &recentNavigation);
    QCOMPARE(filterMatches.size(), 1);
    QVERIFY(filterMatches.first().toMap().value(QStringLiteral("requiresSource")).toBool());
}

void SearchHistoryTest::groupsFutureHistoryByStandaloneMonth()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    // Android uses the standalone month form (LLLL) and capitalizes its first
    // letter, including for future dates rather than grouping them as last week.
    SearchHistory monthHistory(directory.filePath(QStringLiteral("month-history.json")));
    const QDate futureDate(QDate::currentDate().year() + 1, 3, 15);
    const QJsonObject future{{"latitude", 51.0}, {"longitude", 18.0},
                             {"pointDescription", "location#Future"},
                             {"lastAccessedTime", QDateTime(futureDate, QTime(12, 0)).toMSecsSinceEpoch()},
                             {"source", "SEARCH"}};
    QVERIFY(monthHistory.importBackup(QJsonArray{future}));
    const QLocale previousLocale;
    QLocale::setDefault(QLocale(QLocale::Polish, QLocale::Poland));
    const auto monthRows = monthHistory.combinedHistory(nullptr);
    QLocale::setDefault(previousLocale);
    QCOMPARE(monthRows.size(), 1);
    QCOMPARE(monthRows.first().toMap().value(QStringLiteral("historySection")).toString(),
             QStringLiteral("Marzec ") + QString::number(futureDate.year()));
}

void SearchHistoryTest::retainsRecordedPoiMetadataUntilMoved()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto recordedPath = directory.filePath(QStringLiteral("recorded-poi.json"));
    SearchHistory recordedPoi(recordedPath);
    constexpr qint64 rawId = 9007199254740993;
    QVERIFY(recordedPoi.recordPoi(QStringLiteral("Cafe"), QStringLiteral("Coffee shop"), QPointF(15.0, 51.0),
                                   {{QStringLiteral("poiCategoryKey"), QStringLiteral("sustenance")},
                                    {QStringLiteral("poiSubtypeKey"), QStringLiteral("cafe")},
                                    {QStringLiteral("alternateName"), QStringLiteral("Kaffee")},
                                    {QStringLiteral("osmId"), QString::number(rawId)}}));
    SearchHistory reloadedPoi(recordedPath);
    const auto persistedPoi = reloadedPoi.backupEntries().first().toObject();
    QCOMPARE(persistedPoi.value(QStringLiteral("pointDescription")).toString(), QStringLiteral("poi#Cafe"));
    QCOMPARE(persistedPoi.value(QStringLiteral("objectType")).toString(), QStringLiteral("POI"));
    QCOMPARE(persistedPoi.value(QStringLiteral("poiCategoryKey")).toString(), QStringLiteral("sustenance"));
    QCOMPARE(persistedPoi.value(QStringLiteral("poiSubtypeKey")).toString(), QStringLiteral("cafe"));
    QCOMPARE(persistedPoi.value(QStringLiteral("alternateName")).toString(), QStringLiteral("Kaffee"));
    QCOMPARE(persistedPoi.value(QStringLiteral("displayName")).toString(), QStringLiteral("Cafe"));
    QCOMPARE(persistedPoi.value(QStringLiteral("osmId")).toInteger(), rawId);
    const auto reopenedRows = reloadedPoi.filteredHistory(nullptr, QStringLiteral("Cafe"));
    QCOMPARE(reopenedRows.size(), 1);
    const auto reopenedRow = reopenedRows.first().toMap();
    MapSearch categorySearch;
    const auto categoryKey = categorySearch.historyPoiCategory(
        reopenedRow.value(QStringLiteral("historyPoiCategoryKey")).toString(),
        reopenedRow.value(QStringLiteral("historyPoiSubtypeKey")).toString());
    QCOMPARE(categoryKey, QStringLiteral("sustenance"));
    QCOMPARE(categorySearch.historyPoiCategoryTitle(categoryKey), QStringLiteral("Food"));
    class GermanCategoryTranslator final : public QTranslator {
    public:
        QString translate(const char *context, const char *sourceText, const char *,
                          int) const override
        {
            return QByteArray(context) == "HistoryPoiCategory" && QByteArray(sourceText) == "Food"
                ? QStringLiteral("Gastronomie") : QString();
        }
    } germanTranslator;
    QVERIFY(QCoreApplication::installTranslator(&germanTranslator));
    QCOMPARE(categorySearch.historyPoiCategoryTitle(categoryKey), QStringLiteral("Gastronomie"));
    QCoreApplication::removeTranslator(&germanTranslator);
    QCOMPARE(categorySearch.historyPoiCategoryTitle(categoryKey), QStringLiteral("Food"));
    QVERIFY(reloadedPoi.recordPoi(QStringLiteral("Cafe"), QStringLiteral("Coffee shop"), QPointF(16.0, 52.0),
                                  {{QStringLiteral("poiCategoryKey"), QStringLiteral("sustenance")},
                                   {QStringLiteral("poiSubtypeKey"), QStringLiteral("cafe")},
                                   {QStringLiteral("alternateName"), QStringLiteral("Café")},
                                   {QStringLiteral("osmId"), QString::number(rawId)},
                                   {QStringLiteral("openingHours"), QStringLiteral("24/7")}}));
    QCOMPARE(reloadedPoi.count(), 1);
    QCOMPARE(reloadedPoi.backupEntries().first().toObject().value(QStringLiteral("longitude")).toDouble(), 16.0);
    QVERIFY(reloadedPoi.recordPoi(QStringLiteral("Cafe"), {}, QPointF(16.0, 52.0), {}));
    SearchHistory metadataRetained(recordedPath);
    const auto retainedPoi = metadataRetained.backupEntries().first().toObject();
    QCOMPARE(retainedPoi.value(QStringLiteral("poiCategoryKey")).toString(), QStringLiteral("sustenance"));
    QCOMPARE(retainedPoi.value(QStringLiteral("poiSubtypeKey")).toString(), QStringLiteral("cafe"));
    QCOMPARE(retainedPoi.value(QStringLiteral("alternateName")).toString(), QStringLiteral("Café"));
    QCOMPARE(retainedPoi.value(QStringLiteral("typeName")).toString(), QStringLiteral("Coffee shop"));
    QCOMPARE(retainedPoi.value(QStringLiteral("address")).toString(), QStringLiteral("Coffee shop"));
    QCOMPARE(retainedPoi.value(QStringLiteral("osmId")).toInteger(), rawId);
    QCOMPARE(retainedPoi.value(QStringLiteral("openingHours")).toString(), QStringLiteral("24/7"));
    QVERIFY(metadataRetained.recordPoi(QStringLiteral("Cafe"), QStringLiteral("Bakery"), QPointF(16.0, 52.0),
                                       {{QStringLiteral("poiSubtypeKey"), QStringLiteral("bakery")}}));
    const auto updatedPoi = metadataRetained.backupEntries().first().toObject();
    QCOMPARE(updatedPoi.value(QStringLiteral("poiCategoryKey")).toString(), QStringLiteral("sustenance"));
    QCOMPARE(updatedPoi.value(QStringLiteral("poiSubtypeKey")).toString(), QStringLiteral("bakery"));
    QCOMPARE(updatedPoi.value(QStringLiteral("typeName")).toString(), QStringLiteral("Bakery"));
    QVERIFY(metadataRetained.recordPoi(QStringLiteral("Cafe"), {}, QPointF(17.0, 53.0), {}));
    QCOMPARE(metadataRetained.count(), 1);
    const auto movedPoi = metadataRetained.backupEntries().first().toObject();
    QCOMPARE(movedPoi.value(QStringLiteral("longitude")).toDouble(), 17.0);
    QVERIFY(movedPoi.value(QStringLiteral("alternateName")).toString().isEmpty());
    QVERIFY(movedPoi.value(QStringLiteral("poiCategoryKey")).toString().isEmpty());
    QVERIFY(movedPoi.value(QStringLiteral("poiSubtypeKey")).toString().isEmpty());
    QVERIFY(movedPoi.value(QStringLiteral("typeName")).toString().isEmpty());
    QVERIFY(movedPoi.value(QStringLiteral("address")).toString().isEmpty());
    QVERIFY(!movedPoi.contains(QStringLiteral("osmId")));
    QVERIFY(!movedPoi.contains(QStringLiteral("openingHours")));
}

void SearchHistoryTest::resolvesHistoryAddressTypes()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    SearchHistory addresses(directory.filePath(QStringLiteral("history-resolved-address.json")));
    const QStringList addressTypes{QStringLiteral("CITY"), QStringLiteral("VILLAGE"),
                                   QStringLiteral("BOUNDARY"), QStringLiteral("POSTCODE"),
                                   QStringLiteral("STREET"), QStringLiteral("HOUSE"),
                                   QStringLiteral("STREET_INTERSECTION")};
    for (const auto &type : addressTypes) {
        const QJsonObject entry{{"latitude", 51.0}, {"longitude", 17.0},
                                {"pointDescription", QStringLiteral("location#") + type},
                                {"objectType", type}, {"lastAccessedTime", now}, {"source", "SEARCH"}};
        QVERIFY(addresses.importBackup(QJsonArray{entry}));
        const auto rows = addresses.filteredHistory(nullptr, type);
        const auto found = std::find_if(rows.cbegin(), rows.cend(), [&type](const QVariant &row) {
            return row.toMap().value(QStringLiteral("placeTitle")).toString() == type;
        });
        QVERIFY(found != rows.cend());
        QVERIFY(found->toMap().value(QStringLiteral("historyResolvedAddress")).toBool());
    }
    const QJsonObject overridden{{"latitude", 51.0}, {"longitude", 17.0},
                                 {"pointDescription", "poi_type#category_name"}, {"objectType", "CITY"},
                                 {"lastAccessedTime", now}, {"source", "SEARCH"}};
    QVERIFY(addresses.importBackup(QJsonArray{overridden}));
    const auto rows = addresses.filteredHistory(nullptr, QStringLiteral("category_name"));
    QCOMPARE(rows.size(), 1);
    QVERIFY(!rows.first().toMap().value(QStringLiteral("historyResolvedAddress")).toBool());
}

void SearchHistoryTest::sortsHistoryByAnalyzedTrackStart()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    // A GPX history row uses the track analysis start, not its stored history
    // coordinate; missing files and other source-backed entries sort last.
    const auto gpxPath = directory.filePath(QStringLiteral("history-start.gpx"));
    QFile gpx(gpxPath);
    QVERIFY(gpx.open(QIODevice::WriteOnly));
    QVERIFY(gpx.write("<gpx version=\"1.1\" creator=\"test\" xmlns=\"http://www.topografix.com/GPX/1/1\"><trk><trkseg><trkpt lat=\"51\" lon=\"16\"/><trkpt lat=\"51.1\" lon=\"16.1\"/></trkseg></trk></gpx>") > 0);
    gpx.close();
    Tracks historyTracks(directory.path());
    SearchHistory gpxHistory(directory.filePath(QStringLiteral("gpx-history.json")));
    const QJsonObject gpxEntry{{"latitude", 51.0}, {"longitude", 1.0},
        {"pointDescription", "gpx_file#history-start.gpx"}, {"objectType", "GPX_TRACK"},
        {"lastAccessedTime", now}, {"source", "SEARCH"}};
    const QJsonObject nearbyEntry{{"latitude", 51.0}, {"longitude", 15.0},
        {"pointDescription", "location#Other"}, {"lastAccessedTime", now - 1}, {"source", "SEARCH"}};
    QVERIFY(gpxHistory.importBackup(QJsonArray{gpxEntry, nearbyEntry}));
    auto sortedTracks = gpxHistory.historyByDistance(nullptr, {}, QGeoCoordinate(51.0, 16.0), &historyTracks);
    QCOMPARE(sortedTracks.first().toMap().value(QStringLiteral("historyTrackFile")).toString(),
             QStringLiteral("history-start.gpx"));
    QVERIFY(QFile::remove(gpxPath));
    sortedTracks = gpxHistory.historyByDistance(nullptr, {}, QGeoCoordinate(51.0, 16.0), &historyTracks);
    QCOMPARE(sortedTracks.last().toMap().value(QStringLiteral("historyTrackFile")).toString(),
             QStringLiteral("history-start.gpx"));

    // Android analyses a lone segment only when it has at least two points;
    // two nonempty segments instead create a general segment, even if each
    // contains only one point.
    const auto singlePath = directory.filePath(QStringLiteral("history-single.gpx"));
    QFile single(singlePath);
    QVERIFY(single.open(QIODevice::WriteOnly));
    QVERIFY(single.write("<gpx version=\"1.1\" creator=\"test\" xmlns=\"http://www.topografix.com/GPX/1/1\"><trk><trkseg><trkpt lat=\"51\" lon=\"16\"/></trkseg></trk></gpx>") > 0);
    single.close();
    const auto multiPath = directory.filePath(QStringLiteral("history-multi.gpx"));
    QFile multi(multiPath);
    QVERIFY(multi.open(QIODevice::WriteOnly));
    QVERIFY(multi.write("<gpx version=\"1.1\" creator=\"test\" xmlns=\"http://www.topografix.com/GPX/1/1\"><trk><trkseg><trkpt lat=\"51\" lon=\"16\"/></trkseg><trkseg><trkpt lat=\"52\" lon=\"17\"/></trkseg></trk></gpx>") > 0);
    multi.close();
    Tracks edgeTracks(directory.path());
    QVERIFY(!edgeTracks.historyStartForFile(QStringLiteral("history-single.gpx")).isValid());
    QCOMPARE(edgeTracks.historyStartForFile(QStringLiteral("history-multi.gpx")), QGeoCoordinate(51.0, 16.0));
}

void SearchHistoryTest::removesHistoryBatchAtomically()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QPointF first(24.1, 56.95);
    const QPointF second(13.738, 51.049);
    SearchHistory batch(directory.filePath(QStringLiteral("batch.json")));
    QVERIFY(batch.record(QStringLiteral("A"), {}, first));
    QVERIFY(batch.record(QStringLiteral("B"), {}, second));
    QVERIFY(batch.record(QStringLiteral("C"), {}, {10, 20}));
    QVERIFY(!batch.removeSelected({}));
    QVERIFY(!batch.removeSelected({0, 0}));
    QVERIFY(!batch.removeSelected({0, 9}));
    QCOMPARE(batch.count(), 3);
    const auto batchPath = directory.filePath(QStringLiteral("batch.json"));
    BlockedHistoryFile failedBatch(batchPath);
    QVERIFY(failedBatch.block());
    QVERIFY(!batch.removeSelected({0, 2}));
    QCOMPARE(batch.count(), 3);
    QVERIFY(!batch.error().isEmpty());
    QVERIFY(failedBatch.restore());
    QVERIFY(batch.removeSelected({0, 2}));
    QCOMPARE(batch.count(), 1);
    SearchHistory batchRestored(directory.filePath(QStringLiteral("batch.json")));
    QCOMPARE(batchRestored.count(), 1);
    const auto titleRole = batch.roleNames().key("placeTitle");
    QCOMPARE(batchRestored.data(batchRestored.index(0), titleRole).toString(),
             batch.data(batch.index(0), titleRole).toString());
}

void SearchHistoryTest::restoresSourceBackedHistoryAfterFailedRemoval()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QPointF first(24.1, 56.95);
    const auto importedPath = directory.filePath(QStringLiteral("imported.json"));
    SearchHistory imported(importedPath);
    const QJsonObject track{{"latitude", 51.0}, {"longitude", 13.0},
        {"pointDescription", "gpx_file#Deleted.gpx"}, {"objectType", "GPX_TRACK"},
        {"lastAccessedTime", qint64(1700000000000)}, {"source", "SEARCH"},
        {"relatedObjectName", "folder/Deleted.gpx"}, {"extra", "preserve"}};
    const QJsonObject download{{"latitude", 50.0}, {"longitude", 12.0},
        {"pointDescription", "location#Old map"}, {"objectType", "INDEX_ITEM"},
        {"lastAccessedTime", qint64(1700000000000)}, {"source", "SEARCH"}};
    const QJsonObject favorite{{"latitude", 49.0}, {"longitude", 11.0},
        {"pointDescription", "favorite#Old favorite"}, {"objectType", "FAVORITE"},
        {"lastAccessedTime", qint64(1700000000000)}, {"source", "SEARCH"}};
    QVERIFY(imported.importBackup(QJsonArray{track, download, favorite}));
    QVERIFY(imported.record(QStringLiteral("Unrelated"), {}, first));
    SearchHistory reopened(importedPath);
    QCOMPARE(reopened.count(), 4);
    const auto importedMatches = reopened.matching(QStringLiteral("Deleted"));
    QCOMPARE(importedMatches.size(), 1);
    QVERIFY(importedMatches.first().toMap().value(QStringLiteral("requiresSource")).toBool());
    QVERIFY(reopened.matching(QStringLiteral("Old map")).first().toMap().value(QStringLiteral("requiresSource")).toBool());
    const auto favoriteMatches = reopened.matching(QStringLiteral("favorite"));
    QCOMPARE(favoriteMatches.size(), 1);
    QVERIFY(!favoriteMatches.first().toMap().value(QStringLiteral("requiresSource")).toBool());
    const auto exported = reopened.backupEntries();
    QJsonObject exportedTrack;
    for (const auto &entry : exported)
        if (entry.toObject().value("objectType").toString() == QLatin1String("GPX_TRACK"))
            exportedTrack = entry.toObject();
    QCOMPARE(exportedTrack.value("pointDescription"), track.value("pointDescription"));
    QCOMPARE(exportedTrack.value("relatedObjectName"), track.value("relatedObjectName"));
    QCOMPARE(exportedTrack.value("extra"), track.value("extra"));
    BlockedHistoryFile failedRemoval(importedPath);
    QVERIFY(failedRemoval.block());
    QVERIFY(!reopened.remove(0));
    QCOMPARE(reopened.count(), 4);
    QVERIFY(failedRemoval.restore());
    SearchHistory afterFailure(importedPath);
    QCOMPARE(afterFailure.count(), 4);
    QVERIFY(afterFailure.matching(QStringLiteral("Deleted")).first().toMap().value(QStringLiteral("requiresSource")).toBool());
}

void SearchHistoryTest::accessesExactSearchHistoryEntry()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("history.json"));
    SearchHistory history(path);
    const auto previousAccess = QDateTime::currentMSecsSinceEpoch() - 60'000;
    const QJsonObject poi{{"latitude", 51.0}, {"longitude", 13.0},
        {"pointDescription", "poi#Same"}, {"objectType", "POI"},
        {"lastAccessedTime", previousAccess}, {"source", "SEARCH"}};
    QJsonObject favorite = poi;
    favorite.insert("pointDescription", "favorite#Same");
    favorite.insert("objectType", "FAVORITE");
    favorite.insert("extra", "preserve");
    QVERIFY(history.importBackup({poi, favorite}));

    const auto entries = history.filteredHistory(nullptr, QStringLiteral("Same"));
    QCOMPARE(entries.size(), 2);
    const auto chosen = std::find_if(entries.cbegin(), entries.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("historyPointType")).toString() == QStringLiteral("favorite");
    });
    QVERIFY(chosen != entries.cend());
    const auto token = chosen->toMap().value(QStringLiteral("historyEntryToken")).toString();
    QVERIFY(!token.isEmpty());
    const auto matches = history.matching(QStringLiteral("Same"));
    QCOMPARE(matches.size(), 2);
    QCOMPARE(std::count_if(matches.cbegin(), matches.cend(), [&token](const QVariant &match) {
        return match.toMap().value(QStringLiteral("historyEntryToken")).toString() == token;
    }), 1);

    const auto before = history.backupEntries();
    BlockedHistoryFile failedAccess(path);
    QVERIFY(failedAccess.block());
    QVERIFY(!history.accessEntry(token));
    QVERIFY(!history.error().isEmpty());
    QCOMPARE(history.backupEntries(), before);
    QVERIFY(failedAccess.restore());

    QVERIFY(history.accessEntry(token));
    QVERIFY(history.error().isEmpty());
    const auto after = history.backupEntries();
    QCOMPARE(after.size(), 2);
    for (const auto &value : after) {
        const auto entry = value.toObject();
        if (entry.value("objectType").toString() == QStringLiteral("FAVORITE")) {
            QCOMPARE(entry.value("extra").toString(), QStringLiteral("preserve"));
            QVERIFY(entry.value("lastAccessedTime").toInteger() > previousAccess);
            QVERIFY(entry.value("intervalValues").toString().section(u',', 5, 5).toDouble() > 1.0);
        } else {
            QCOMPARE(entry.value("objectType").toString(), QStringLiteral("POI"));
            QCOMPARE(entry.value("lastAccessedTime").toInteger(), previousAccess);
            const auto originalPoi = std::find_if(before.cbegin(), before.cend(), [](const QJsonValue &value) {
                return value.toObject().value("objectType").toString() == QStringLiteral("POI");
            });
            QVERIFY(originalPoi != before.cend());
            QCOMPARE(entry.value("intervalValues"), originalPoi->toObject().value("intervalValues"));
        }
    }
    SearchHistory reopened(path);
    QCOMPARE(reopened.backupEntries(), after);
    QVERIFY(!reopened.accessEntry(token));

    int favoriteRow = -1;
    const auto currentEntries = history.backupEntries();
    for (int row = 0; row < currentEntries.size(); ++row) {
        if (currentEntries.at(row).toObject().value("objectType").toString() == QStringLiteral("FAVORITE"))
            favoriteRow = row;
    }
    QVERIFY(favoriteRow >= 0);
    const auto poiEntry = std::find_if(after.cbegin(), after.cend(), [](const QJsonValue &value) {
        return value.toObject().value("objectType").toString() == QStringLiteral("POI");
    });
    QVERIFY(poiEntry != after.cend());
    const auto expectedPoi = *poiEntry;
    QVERIFY(history.remove(favoriteRow));
    QCOMPARE(history.count(), 1);
    QVERIFY(!history.accessEntry(token));
    QCOMPARE(history.backupEntries(), QJsonArray{expectedPoi});
}
