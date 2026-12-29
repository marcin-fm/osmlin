#include <OsmAndCore/QtExtensions.h>

#include "mapview/search/PoiFilterTest.h"
#include "search/MapSearch.h"
#include "search/SearchHistory.h"

#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

void PoiFilterTest::coupledClearPreservesFilterEdits_data()
{
    QTest::addColumn<bool>("blocked");
    QTest::addColumn<QString>("editAt");
    QTest::addColumn<bool>("clearAgain");
    QTest::addColumn<QStringList>("expectedEvents");
    QTest::addColumn<QStringList>("expectedKeys");
    QTest::newRow("restore-unchanged") << true << QString() << false
        << QStringList{"empty", "failure", "sustenance"} << QStringList{"sustenance"};
    QTest::newRow("edit-on-clear") << true << QString("empty") << false
        << QStringList{"empty", "shop", "failure"} << QStringList{"shop"};
    QTest::newRow("edit-on-failure") << true << QString("failure") << false
        << QStringList{"empty", "failure", "shop"} << QStringList{"shop"};
    QTest::newRow("clear-again-on-clear") << true << QString("empty") << true
        << QStringList{"empty", "shop", "empty", "failure"} << QStringList{};
    QTest::newRow("clear-again-on-failure") << true << QString("failure") << true
        << QStringList{"empty", "failure", "shop", "empty"} << QStringList{};
    QTest::newRow("successful-clear") << false << QString("empty") << false
        << QStringList{"empty", "shop", "reset"} << QStringList{"shop"};
}

void PoiFilterTest::coupledClearPreservesFilterEdits()
{
    QFETCH(bool, blocked);
    QFETCH(QString, editAt);
    QFETCH(bool, clearAgain);
    QFETCH(QStringList, expectedEvents);
    QFETCH(QStringList, expectedKeys);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("filters.ini"), QSettings::IniFormat);
    MapSearch search;
    search.setSettings(settings);
    search.selectCategory("sustenance");
    QCOMPARE(search.recentCategories().size(), 1);
    const auto path = directory.filePath("history.json");
    SearchHistory history(path);
    QVERIFY(history.record("Original", {}, {11, 21}));
    const auto original = history.backupEntries();
    if (blocked) {
        QVERIFY(QFile::rename(path, directory.filePath("saved.json")));
        QVERIFY(QDir().mkdir(path));
    }

    QStringList events;
    const auto observe = [&](const QString &event) {
        events.append(event);
        if (event == editAt && events.count(event) == 1) {
            search.selectCategory("shop");
            if (clearAgain)
                search.clearRecentCategories();
        }
    };
    QObject context;
    connect(&search, &MapSearch::categoriesChanged, &context, [&] {
        const auto recent = search.recentCategories();
        observe(recent.isEmpty() ? QStringLiteral("empty") : recent.first().toMap().value("key").toString());
    });
    connect(&history, &SearchHistory::errorChanged, &context, [&] { observe("failure"); });
    connect(&history, &SearchHistory::modelReset, &context, [&] { observe("reset"); });
    QCOMPARE(search.clearSearchHistory(&history), !blocked);
    QCOMPARE(events, expectedEvents);
    QCOMPARE(!history.error().isEmpty(), blocked);
    QCOMPARE(history.backupEntries(), blocked ? original : QJsonArray{});
    QVERIFY(search.filterError().isEmpty());
    if (blocked) {
        QVERIFY(QDir().rmdir(path));
        QVERIFY(QFile::rename(directory.filePath("saved.json"), path));
    }
    SearchHistory reopened(path);
    QVERIFY(reopened.available());
    QCOMPARE(reopened.backupEntries(), history.backupEntries());
    const auto copy = directory.filePath("copy.ini");
    QVERIFY(QFile::copy(settings.fileName(), copy));
    QSettings reloaded(copy, QSettings::IniFormat);
    QVERIFY(reloaded.contains("search/recentPoiFilters"));
    QCOMPARE(reloaded.value("search/recentPoiFilters").toStringList(), expectedKeys);
    MapSearch restored;
    restored.setSettings(reloaded);
    QCOMPARE(restored.recentCategories(), search.recentCategories());
}

void PoiFilterTest::filterEditDuringErrorRecoverySupersedesClear()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("filters.ini"), QSettings::IniFormat);
    MapSearch search;
    search.setSettings(settings);
    search.selectCategory("sustenance");
    QCOMPARE(search.recentCategories().size(), 1);
    QVERIFY(search.saveCustomFilter({}, "Invalid", {}, {}).isEmpty());
    QVERIFY(!search.filterError().isEmpty());
    const auto path = directory.filePath("history.json");
    SearchHistory history(path);
    QVERIFY(history.record("Original", {}, {11, 21}));
    const auto original = history.backupEntries();
    QStringList events;
    QObject context;
    connect(&search, &MapSearch::filterErrorChanged, &context, [&] {
        QVERIFY(search.filterError().isEmpty());
        events.append("recovered");
        search.selectCategory("shop");
    });
    connect(&search, &MapSearch::categoriesChanged, &context, [&] { events.append("filters"); });
    connect(&history, &SearchHistory::modelReset, &context, [&] { events.append("reset"); });
    QVERIFY(!search.clearSearchHistory(&history));
    QCOMPARE(events, QStringList({"recovered", "filters"}));
    const auto recent = search.recentCategories();
    QCOMPARE(recent.size(), 2);
    QCOMPARE(recent.first().toMap().value("key").toString(), "shop");
    QCOMPARE(recent.last().toMap().value("key").toString(), "sustenance");
    QCOMPARE(history.backupEntries(), original);
    SearchHistory preserved(path);
    QCOMPARE(preserved.backupEntries(), original);
    const auto copy = directory.filePath("reopened.ini");
    QVERIFY(QFile::copy(settings.fileName(), copy));
    QSettings reloaded(copy, QSettings::IniFormat);
    MapSearch reopened;
    reopened.setSettings(reloaded);
    QCOMPARE(reopened.recentCategories(), recent);
}

void PoiFilterTest::failedClearRespectsSettingsReload()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings original(directory.filePath("original.ini"), QSettings::IniFormat);
    QSettings replacement(directory.filePath("replacement.ini"), QSettings::IniFormat);
    MapSearch search;
    search.setSettings(original);
    search.selectCategory("sustenance");
    QCOMPARE(search.recentCategories().size(), 1);
    const auto path = directory.filePath("history.json");
    QVERIFY(QDir().mkdir(path));
    SearchHistory history(path);
    QVERIFY(!history.available());
    QObject context;
    connect(&search, &MapSearch::categoriesChanged, &context, [&] {
        search.setSettings(replacement);
    }, Qt::SingleShotConnection);
    QVERIFY(!search.clearSearchHistory(&history));
    QVERIFY(search.recentCategories().isEmpty());
    QVERIFY(!replacement.contains("search/recentPoiFilters"));
    QVERIFY(original.value("search/recentPoiFilters").toStringList().isEmpty());
}

void PoiFilterTest::failedClearReportsFilterRestoreFailure()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = directory.filePath("filters.ini");
    QSettings settings(file, QSettings::IniFormat);
    MapSearch search;
    search.setSettings(settings);
    search.selectCategory("sustenance");
    QCOMPARE(settings.status(), QSettings::NoError);
    QCOMPARE(search.recentCategories().size(), 1);
    const auto path = directory.filePath("history.json");
    QVERIFY(QDir().mkdir(path));
    SearchHistory history(path);
    QVERIFY(!history.available());
    QObject context;
    connect(&search, &MapSearch::categoriesChanged, &context, [&] {
        QVERIFY(QFile::rename(file, directory.filePath("cleared.ini")));
        QVERIFY(QDir().mkdir(file));
    }, Qt::SingleShotConnection);
    QVERIFY(!search.clearSearchHistory(&history));
    QVERIFY(search.recentCategories().isEmpty());
    QVERIFY(!history.error().isEmpty());
    QCOMPARE(search.filterError(), MapSearch::tr("Could not restore recent POI filters after clearing history failed."));
    QVERIFY(settings.status() != QSettings::NoError);
}

void PoiFilterTest::historyLostDuringFilterClear()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapSearch search;
    search.selectCategory("sustenance");
    const auto path = directory.filePath("history.json");
    auto history = std::make_unique<SearchHistory>(path);
    QVERIFY(history->record("Original", {}, {11, 21}));
    const auto original = history->backupEntries();
    QObject context;
    connect(&search, &MapSearch::categoriesChanged, &context, [&] { history.reset(); }, Qt::SingleShotConnection);
    QVERIFY(!search.clearSearchHistory(history.get()));
    QVERIFY(!history);
    QCOMPARE(search.recentCategories().size(), 1);
    QCOMPARE(search.recentCategories().first().toMap().value("key").toString(), "sustenance");
    SearchHistory reopened(path);
    QCOMPARE(reopened.backupEntries(), original);
}

void PoiFilterTest::searchLostDuringFilterRecovery()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("filters.ini"), QSettings::IniFormat);
    auto search = std::make_unique<MapSearch>();
    search->setSettings(settings);
    search->selectCategory("sustenance");
    QVERIFY(search->saveCustomFilter({}, "Invalid", {}, {}).isEmpty());
    QVERIFY(!search->filterError().isEmpty());
    SearchHistory history(directory.filePath("history.json"));
    QVERIFY(history.record("Original", {}, {11, 21}));
    QObject context;
    connect(search.get(), &MapSearch::filterErrorChanged, &context, [&] { search.reset(); });
    QVERIFY(!search->clearSearchHistory(&history));
    QVERIFY(!search);
    QCOMPARE(history.count(), 1);
    QCOMPARE(settings.value("search/recentPoiFilters").toStringList(), QStringList{"sustenance"});
}

void PoiFilterTest::rollsBackCoupledHistoryClear()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    // Both stores retain their data when either half of a coupled clear fails.
    QSettings blockedClear(QStringLiteral("/dev/null/clear.ini"), QSettings::IniFormat);
    blockedClear.setValue(QStringLiteral("search/recentPoiFilters"), QStringList{QStringLiteral("sustenance")});
    MapSearch blockedSearch;
    blockedSearch.setSettings(blockedClear);
    SearchHistory validHistory(directory.filePath(QStringLiteral("clear-history.json")), nullptr);
    QVERIFY(validHistory.record(QStringLiteral("Place"), {}, QPointF(1, 2)));
    QVERIFY(!blockedSearch.clearSearchHistory(&validHistory));
    QCOMPARE(validHistory.rowCount(), 1);
    QCOMPARE(blockedSearch.recentCategories().size(), 1);

    QSettings rollbackSettings(directory.filePath(QStringLiteral("clear-rollback.ini")), QSettings::IniFormat);
    MapSearch rollbackSearch;
    rollbackSearch.setSettings(rollbackSettings);
    const QVariantMap all{{QStringLiteral("sustenance"), QVariant::fromValue(nullptr)}};
    const auto id = rollbackSearch.saveCustomFilter({}, QStringLiteral("Beer gardens"), {}, all);
    QCOMPARE(id, QStringLiteral("user_beer_gardens"));
    const auto saved = rollbackSearch.customFilter(id);
    QVERIFY(!saved.isEmpty());
    rollbackSearch.selectCategory(id);
    QFile corrupt(directory.filePath(QStringLiteral("corrupt-history.json")));
    QVERIFY(corrupt.open(QIODevice::WriteOnly));
    QCOMPARE(corrupt.write("invalid"), qint64(7));
    corrupt.close();
    SearchHistory corruptHistory(corrupt.fileName(), nullptr);
    QVERIFY(!rollbackSearch.clearSearchHistory(&corruptHistory));
    QCOMPARE(rollbackSearch.recentCategories().size(), 1);
    QCOMPARE(rollbackSearch.customFilter(id), saved);
    QCOMPARE(rollbackSearch.recentCategories().first().toMap().value(QStringLiteral("key")).toString(), id);
    const auto copy = directory.filePath(QStringLiteral("after-failed-clear.ini"));
    QVERIFY(QFile::copy(rollbackSettings.fileName(), copy));
    QSettings snapshot(copy, QSettings::IniFormat);
    QCOMPARE(snapshot.value(QStringLiteral("search/recentPoiFilters")).toStringList(), QStringList{id});
    QCOMPARE(snapshot.status(), QSettings::NoError);
    MapSearch fromDisk;
    fromDisk.setSettings(snapshot);
    QCOMPARE(fromDisk.customFilter(id), saved);
    QCOMPARE(fromDisk.recentCategories().size(), 1);
    QCOMPARE(fromDisk.recentCategories().first().toMap().value(QStringLiteral("key")).toString(), id);
    QSettings rollbackReload(rollbackSettings.fileName(), QSettings::IniFormat);
    MapSearch restoredSearch;
    restoredSearch.setSettings(rollbackReload);
    QCOMPARE(restoredSearch.recentCategories().size(), 1);
    QCOMPARE(restoredSearch.customFilter(id), saved);
    QCOMPARE(restoredSearch.recentCategories().first().toMap().value(QStringLiteral("key")).toString(), id);
    QVERIFY(corrupt.open(QIODevice::ReadOnly));
    QCOMPARE(corrupt.readAll(), QByteArray("invalid"));
    QVERIFY(rollbackSearch.clearSearchHistory(&validHistory));
    QCOMPARE(validHistory.rowCount(), 0);
    QVERIFY(rollbackSearch.recentCategories().isEmpty());
    QCOMPARE(rollbackSearch.customFilter(id), saved);
}
