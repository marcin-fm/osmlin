#include <OsmAndCore/QtExtensions.h>

#include "PoiFilterTest.h"
#include "SearchTestSupport.h"
#include "mapview/TestSupport.h"
#include "map/MapView.h"
#include "search/MapSearch.h"
#include "search/PoiConditions.h"
#include "search/PoiTypePhrase.h"
#include "search/SearchHistory.h"
#include "search/poi-interpretation/PoiInterpretation.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

#include <OsmAndCore/Data/Amenity.h>
#include <algorithm>
#include <memory>

using namespace MapViewTestSupport;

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

void PoiFilterTest::observesFailedFilterWriteBeforeRollback()
{
    QSettings blocked(QStringLiteral("/dev/null/filter-observation.ini"), QSettings::IniFormat);
    MapSearch search;
    search.setSettings(blocked);
    const auto id = QStringLiteral("user_observed");
    QVariantMap duringError;
    connect(&search, &MapSearch::filterErrorChanged, &search, [&] {
        if (!search.filterError().isEmpty())
            duringError = search.customFilter(id);
    });

    const QVariantMap categories{{QStringLiteral("sustenance"), QVariant::fromValue(nullptr)}};
    QVERIFY(search.saveCustomFilter({}, QStringLiteral("Observed"), {}, categories).isEmpty());
    QCOMPARE(duringError.value(QStringLiteral("title")).toString(), QStringLiteral("Observed"));
    QVERIFY(search.customFilter(id).isEmpty());
    QVERIFY(!blocked.contains(QStringLiteral("search/poiFilters")));
}

void PoiFilterTest::observesFilterRemovalNotifications()
{
    MapSearch search;
    const QVariantMap categories{{QStringLiteral("sustenance"), QVariant::fromValue(nullptr)}};
    const auto id = search.saveCustomFilter({}, QStringLiteral("Observed"), {}, categories);
    QVERIFY(!id.isEmpty());
    search.selectCategory(id);
    QCOMPARE(search.recentCategories().size(), 1);

    QStringList events;
    connect(&search, &MapSearch::categoryChanged, &search, [&] {
        events.append(QStringLiteral("category:%1:%2:%3")
            .arg(search.category(), QString::number(search.recentCategories().size()),
                 QString::number(search.customFilter(id).size())));
    });
    connect(&search, &MapSearch::categoriesChanged, &search, [&] {
        events.append(QStringLiteral("categories:%1:%2:%3")
            .arg(search.category(), QString::number(search.recentCategories().size()),
                 QString::number(search.customFilter(id).size())));
    });
    QVERIFY(search.removeCustomFilter(id));
    QCOMPARE(events, (QStringList{QStringLiteral("category::0:0"),
                                  QStringLiteral("categories::0:0"),
                                  QStringLiteral("categories::0:0")}));
}

void PoiFilterTest::refreshesSelectedPoiFilterAtSynchronization()
{
    MapView map;
    auto *search = map.search();
    const QVariantMap categories{{QStringLiteral("sustenance"), QStringList{QStringLiteral("biergarten")}}};
    const auto id = search->saveCustomFilter({}, QStringLiteral("Overlay timing"), QStringLiteral("first"), categories);
    QVERIFY(!id.isEmpty());
    map.setPoiFilters({id});

    PoiOverlayConfiguration::Snapshot snapshot;
    QVERIFY(map.m_poiOverlay.synchronize(snapshot, *search));
    QCOMPARE(snapshot.queries.size(), 1);
    QCOMPARE(snapshot.queries.first().name, QStringLiteral("first"));
    QVERIFY(!map.m_poiOverlay.synchronize(snapshot, *search));

    QStringList namesDuringNotification;
    connect(search, &MapSearch::categoriesChanged, &map, [&] {
        namesDuringNotification.append(snapshot.queries.isEmpty() ? QStringLiteral("<none>") : snapshot.queries.first().name);
    });
    QCOMPARE(search->saveCustomFilter(id, QStringLiteral("Overlay timing"), QStringLiteral("second"), categories), id);
    QCOMPARE(namesDuringNotification, QStringList{QStringLiteral("first")});
    QCOMPARE(snapshot.queries.first().name, QStringLiteral("first"));
    QVERIFY(map.m_poiOverlay.synchronize(snapshot, *search));
    QCOMPARE(snapshot.queries.size(), 1);
    QCOMPARE(snapshot.queries.first().name, QStringLiteral("second"));
    QVERIFY(!map.m_poiOverlay.synchronize(snapshot, *search));

    QVERIFY(search->removeCustomFilter(id));
    QCOMPARE(namesDuringNotification, (QStringList{QStringLiteral("first"), QStringLiteral("second")}));
    QCOMPARE(map.poiFilters(), QStringList{id});
    QCOMPARE(snapshot.queries.first().name, QStringLiteral("second"));
    QVERIFY(map.m_poiOverlay.synchronize(snapshot, *search));
    QVERIFY(snapshot.queries.isEmpty());
    QVERIFY(!map.m_poiOverlay.synchronize(snapshot, *search));
}

void PoiFilterTest::preservesNamedPlaceIdentity()
{
    MapSearch::Result address{QStringLiteral("Station"), {}, {13, 51}, 0, true};
    address.source = MapSearch::Result::Source::Address;
    QVERIFY(address.sameSourcePlace(MapSearch::Result::Source::Address, {13, 51}, QStringLiteral("station")));
    QVERIFY(!address.sameSourcePlace(MapSearch::Result::Source::Poi, {13, 51}, QStringLiteral("station")));
    QVERIFY(!address.sameSourcePlace(MapSearch::Result::Source::Address, {14, 51}, QStringLiteral("station")));

    auto poi = address;
    poi.source = MapSearch::Result::Source::Poi;
    poi.poiCategoryKey = QStringLiteral("transport");
    poi.poiSubtypeKey = QStringLiteral("station");
    poi.poiObjectId = 42;
    const auto duplicate = [&](const QString &category, const QString &subtype, std::optional<quint64> id) {
        return poi.sameSourcePlace(MapSearch::Result::Source::Poi, poi.location, poi.title, category, subtype, id);
    };
    QVERIFY(duplicate(QStringLiteral("transport"), QStringLiteral("platform"), 43));
    QVERIFY(!duplicate(QStringLiteral("sustenance"), QStringLiteral("cafe"), 43));
    QVERIFY(!duplicate(QStringLiteral("sustenance"), QStringLiteral("cafe"), 42));
    QVERIFY(!duplicate(QStringLiteral("sustenance"), QStringLiteral("cafe"), std::nullopt));
    QVERIFY(!duplicate(QStringLiteral("building"), QStringLiteral("historic_building"), 43));
    QVERIFY(duplicate(QStringLiteral("building"), QStringLiteral("historic_building"), 42));
    QVERIFY(duplicate({}, {}, std::nullopt));
}

void PoiFilterTest::mergesPlaceMetadataWithoutReranking()
{
    MapSearch::Result city{QStringLiteral("Station"), {}, {13, 51}, 20, false};
    city.source = MapSearch::Result::Source::Address;
    city.alternateName = QStringLiteral("Original");
    auto copy = city;
    copy.distance = 1;
    copy.prefix = true;
    copy.alternateName = QStringLiteral("Other");
    copy.navigationAddress = QStringLiteral("North");
    copy.wikipedia = true;
    QVERIFY(city.mergeDuplicate(copy));
    QCOMPARE(city.distance, 20.0);
    QVERIFY(!city.prefix);
    QCOMPARE(city.alternateName, QStringLiteral("Original"));
    QCOMPARE(city.navigationAddress, QStringLiteral("North"));
    QVERIFY(city.wikipedia);

    copy.navigationAddress = QStringLiteral("South");
    copy.shareAddress = QStringLiteral("Unrelated");
    QVERIFY(!city.mergeDuplicate(copy));
    QVERIFY(city.shareAddress.isEmpty());
}

void PoiFilterTest::storesCustomPoiFilters()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("search.ini")), QSettings::IniFormat);
    MapSearch search;
    search.setSettings(settings);
    const QString category = QStringLiteral("sustenance");
    const QString type = QStringLiteral("biergarten");
    const QString title = QStringLiteral("Beer gardens");
    const QVariantMap all{{category, QVariant::fromValue(nullptr)}};
    QVERIFY(search.saveCustomFilter({}, title, {}, {}).isEmpty());
    QVERIFY(search.saveCustomFilter({}, title, {}, {{category, QStringList{}}}).isEmpty());
    QVERIFY(search.saveCustomFilter({}, title, {}, {{category, QStringList{QStringLiteral("unknown")}}}).isEmpty());
    QVERIFY(search.saveCustomFilter({}, QStringLiteral("  "), {}, all).isEmpty());
    QVERIFY(search.saveCustomFilter(QStringLiteral("shop"), title, {}, all).isEmpty());
    QVERIFY(!search.removeCustomFilter(QStringLiteral("shop")));
    const auto id = search.saveCustomFilter({}, title, {}, all);
    QCOMPARE(id, QStringLiteral("user_beer_gardens"));
    QVERIFY(search.customFilter(id).value(QStringLiteral("categories")).toMap().value(category).isNull());
    const QVariantMap subset{{category, QStringList{type, type, QStringLiteral("unknown")}}};
    QVERIFY(search.saveCustomFilter({}, title, QStringLiteral("ignored"), subset).isEmpty());
    QCOMPARE(search.customFilter(id).value(QStringLiteral("name")).toString(), QString());
    QCOMPARE(search.saveCustomFilter(id, title, QStringLiteral("  Am   Ufer "), subset), id);
    QCOMPARE(search.customFilter(id).value(QStringLiteral("name")).toString(), QStringLiteral("Am Ufer"));
    QCOMPARE(search.customFilter(id).value(QStringLiteral("categories")).toMap().value(category).toStringList(),
             QStringList{type});
    const QVariantMap conditions{{QStringLiteral("openNow"), true},
                                 {QStringLiteral("attributes"), QVariantMap{
                                     {QStringLiteral("wheelchair_accessibility"),
                                      QStringList{QStringLiteral("wheelchair_yes"), QStringLiteral("invalid")}},
                                     {QStringLiteral("fee"), QStringList{QStringLiteral("fee_no")}},
                                     {QStringLiteral("invalid"), QStringList{QStringLiteral("invalid")}}}}};
    QCOMPARE(search.saveCustomFilter(id, QStringLiteral("Riverside"), QStringLiteral("Ufer"), subset, conditions), id);
    const auto savedConditions = search.customFilter(id).value(QStringLiteral("conditions")).toMap();
    QVERIFY(savedConditions.value(QStringLiteral("openNow")).toBool());
    const QVariantMap expectedAttributes{{QStringLiteral("wheelchair_accessibility"),
                                          QStringList{QStringLiteral("wheelchair_yes")}}};
    QCOMPARE(savedConditions.value(QStringLiteral("attributes")).toMap(), expectedAttributes);

    QSettings reloadedSettings(settings.fileName(), QSettings::IniFormat);
    MapSearch reloaded;
    reloaded.setSettings(reloadedSettings);
    QCOMPARE(reloaded.customFilter(id), search.customFilter(id));
    QCOMPARE(reloaded.customFilter(id).value(QStringLiteral("title")).toString(), QStringLiteral("Riverside"));
    reloaded.setCategory(id);
    QCOMPARE(reloaded.category(), id);
    reloaded.selectCategory(QStringLiteral("sustenance"));
    reloaded.selectCategory(id);
    reloaded.selectCategory(QStringLiteral("sustenance"));
    QCOMPARE(reloaded.recentCategories().size(), 2);
    QCOMPARE(reloaded.recentCategories().at(0).toMap().value(QStringLiteral("key")).toString(),
             QStringLiteral("sustenance"));
    reloaded.selectCategory(QStringLiteral("not-a-filter"));
    QCOMPARE(reloaded.recentCategories().size(), 2);
    reloadedSettings.sync();
    QSettings recentSettings(settings.fileName(), QSettings::IniFormat);
    MapSearch recentReload;
    recentReload.setSettings(recentSettings);
    QCOMPARE(recentReload.recentCategories(), reloaded.recentCategories());
    recentReload.removeRecentCategory(QStringLiteral("missing"));
    QCOMPARE(recentReload.recentCategories().size(), 2);
    recentReload.removeRecentCategory(id);
    QCOMPARE(recentReload.recentCategories().size(), 1);
    QVERIFY(!recentReload.customFilter(id).isEmpty());
    recentSettings.sync();
    QSettings removedSettings(settings.fileName(), QSettings::IniFormat);
    MapSearch removedRecent;
    removedRecent.setSettings(removedSettings);
    QCOMPARE(removedRecent.recentCategories(), recentReload.recentCategories());
    recentReload.selectCategory(id);
    recentSettings.setValue(QStringLiteral("search/historyEnabled"), false);
    recentReload.selectCategory(QStringLiteral("shop"));
    QCOMPARE(recentReload.recentCategories().size(), 2);
    recentReload.clearRecentCategories();
    QVERIFY(recentReload.recentCategories().isEmpty());
    recentSettings.sync();
    QSettings clearedSettings(settings.fileName(), QSettings::IniFormat);
    MapSearch cleared;
    cleared.setSettings(clearedSettings);
    QVERIFY(cleared.recentCategories().isEmpty());
    QVERIFY(!cleared.customFilter(id).isEmpty());
    recentSettings.setValue(QStringLiteral("search/historyEnabled"), true);
    recentReload.selectCategory(QStringLiteral("shop"));
    QCOMPARE(recentReload.recentCategories().size(), 1);
    reloaded.selectCategory(QStringLiteral("sustenance"));
    reloaded.selectCategory(id);
    reloaded.setCategory(id);
    QVERIFY(reloaded.removeCustomFilter(id));
    QVERIFY(reloaded.category().isEmpty());
    MapSearch afterRemoval;
    afterRemoval.setSettings(reloadedSettings);
    QVERIFY(afterRemoval.customFilter(id).isEmpty());
    QCOMPARE(afterRemoval.recentCategories().size(), 1);
}

void PoiFilterTest::rejectsUnwritablePoiSettings()
{
    const auto id = QStringLiteral("user_beer_gardens");
    const auto title = QStringLiteral("Beer gardens");
    const QVariantMap all{{QStringLiteral("sustenance"), QVariant::fromValue(nullptr)}};
    QSettings blocked(QStringLiteral("/dev/null/poi.ini"), QSettings::IniFormat);
    MapSearch writeFailed;
    writeFailed.setSettings(blocked);
    QVERIFY(writeFailed.saveCustomFilter({}, title, {}, all).isEmpty());
    QVERIFY(!writeFailed.filterError().isEmpty());
    QVERIFY(writeFailed.customFilter(id).isEmpty());
    writeFailed.selectCategory(QStringLiteral("sustenance"));
    QCOMPARE(writeFailed.category(), QStringLiteral("sustenance"));
    QVERIFY(writeFailed.recentCategories().isEmpty());
    QVERIFY(!writeFailed.filterError().isEmpty());
    QVERIFY(!blocked.contains(QStringLiteral("search/recentPoiFilters")));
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

void PoiFilterTest::reconcilesLatePluginRecents()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings pluginSettings(directory.filePath(QStringLiteral("plugin.ini")), QSettings::IniFormat);
    const auto pluginKey = QStringLiteral("plugin:example/food");
    pluginSettings.setValue(QStringLiteral("search/recentPoiFilters"),
                            QStringList{QStringLiteral("deleted-filter"), pluginKey, pluginKey,
                                        QStringLiteral("sustenance")});
    MapSearch latePlugin;
    latePlugin.setSettings(pluginSettings);
    QCOMPARE(latePlugin.recentCategories().size(), 1);
    latePlugin.setPluginFilters(QStringLiteral("example"), {{pluginKey, {QStringLiteral("Plugin food"), {},
        {{QStringLiteral("sustenance"), {}}}, {}}}});
    QCOMPARE(latePlugin.recentCategories().size(), 2);
    QCOMPARE(latePlugin.recentCategories().first().toMap().value(QStringLiteral("key")).toString(), pluginKey);
    latePlugin.setPluginFilters(QStringLiteral("example"), {});
    QCOMPARE(latePlugin.recentCategories().size(), 1);
    latePlugin.clearRecentCategories();
    latePlugin.setPluginFilters(QStringLiteral("example"), {{pluginKey, {QStringLiteral("Plugin food"), {},
        {{QStringLiteral("sustenance"), {}}}, {}}}});
    QVERIFY(latePlugin.recentCategories().isEmpty());
    latePlugin.setCategory(QStringLiteral("sustenance"));
    QVERIFY(!latePlugin.canSearchMore());
    latePlugin.searchMore();
    QCOMPARE(latePlugin.searchRadius(), 10000);
}

void PoiFilterTest::prefersSelectedAdditionalToRawTag()
{
    // Selected additionals take precedence over conflicting raw tags.
    {
        // Android checks the selected additional key first; a raw tag is not a
        // substitute for a non-text additional, even when its value matches.
        const auto conflictTime = QDateTime(QDate(2026, 12, 1), QTime(12, 0), QTimeZone::UTC);
        const auto rawKey = QStringLiteral("wheelchair");
        const auto selectedKey = QStringLiteral("wheelchair_yes");
        PoiConditions conflict;
        conflict.groups.insert(rawKey, {{selectedKey, rawKey, QStringLiteral("yes")}});
        OsmAnd::Amenity conflictingPlace(nullptr);
        conflictingPlace.decodedValuesOverride.insert(rawKey, QStringLiteral("yes"));
        QVERIFY(!conflict.matches(conflictingPlace, conflictTime));
        conflictingPlace.decodedValuesOverride.insert(selectedKey, QStringLiteral(""));
        conflictingPlace.decodedValuesOverride[rawKey] = QStringLiteral("no");
        QVERIFY(conflict.matches(conflictingPlace, conflictTime));
        conflictingPlace.decodedValuesOverride.remove(selectedKey);
        QVERIFY(!conflict.matches(conflictingPlace, conflictTime));

    }
}

static void verifyContactChoices(OsmAnd::Amenity &place)
{
    place.decodedValuesOverride.insert(QStringLiteral("phone"), QStringLiteral(" +1 234 ; , 555-123 "));
    place.decodedValuesOverride.insert(QStringLiteral("email"), QStringLiteral("a@example.org; b@example.org"));
    place.decodedValuesOverride.insert(QStringLiteral("website"), QStringLiteral("example.org; javascript:alert(1)"));
    const auto contacts = PoiInterpretation::details(place).value(QStringLiteral("contacts")).toList();
    QCOMPARE(contacts.size(), 3);
    const auto phones = contacts.at(0).toMap().value(QStringLiteral("choices")).toList();
    QCOMPARE(phones.size(), 2);
    QCOMPARE(phones.at(0).toMap().value(QStringLiteral("text")).toString(), QStringLiteral("+1 234"));
    QCOMPARE(phones.at(0).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("tel:+1234"));
    QCOMPARE(contacts.at(1).toMap().value(QStringLiteral("choices")).toList().size(), 2);
    const auto sites = contacts.at(2).toMap().value(QStringLiteral("choices")).toList();
    QCOMPARE(sites.at(0).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://example.org"));
    QVERIFY(sites.at(1).toMap().value(QStringLiteral("url")).toString().isEmpty());
}

void PoiFilterTest::validatesContactUrls()
{
    QCOMPARE(PoiInterpretation::contactUrl(QStringLiteral("email"), QStringLiteral("a@example.org")).toString(),
             QStringLiteral("mailto:a@example.org"));
    QVERIFY(PoiInterpretation::contactUrl(QStringLiteral("phone"), QStringLiteral("123?x=1")).isEmpty());
    QVERIFY(PoiInterpretation::contactUrl(QStringLiteral("email"), QStringLiteral("a@example.org?subject=x")).isEmpty());
    QVERIFY(PoiInterpretation::contactUrl(QStringLiteral("website"), QStringLiteral("https://user@example.org")).isEmpty());
    QVERIFY(PoiInterpretation::contactUrl(QStringLiteral("website"), QStringLiteral("file:///etc/passwd")).isEmpty());
}

void PoiFilterTest::interpretsLocalizedNamesAndContacts()
{
    OsmAnd::Amenity place(nullptr);
    place.nativeName = QStringLiteral("Local name");
    place.localizedNames.insert(QStringLiteral("name:de"), QStringLiteral("Deutscher Name"));
    place.decodedValuesOverride.insert(QStringLiteral("alt_name:fr"), QStringLiteral("Ancien; Autre"));
    place.decodedValuesOverride.insert(QStringLiteral("alt_name"), QStringLiteral("Historic"));
    const auto details = PoiInterpretation::details(place);
    QVERIFY(!details.contains(QStringLiteral("contacts")));
    verifyContactChoices(place);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(details.value(QStringLiteral("names")).toMap().value(QStringLiteral("de")).toString(),
             QStringLiteral("Deutscher Name"));
    QCOMPARE(details.value(QStringLiteral("alternateNames")).toMap().value(QStringLiteral("fr")).toString(),
             QStringLiteral("Ancien; Autre"));
    QVERIFY(PoiInterpretation::matchesName(place, QStringLiteral("Autre")));
    QVERIFY(PoiInterpretation::matchesName(place, QStringLiteral("Historic")));
    QVERIFY(!PoiInterpretation::matchesName(place, QStringLiteral("Missing")));
    place.decodedValuesOverride.insert(QStringLiteral("wikidata"), QStringLiteral("Q243"));
    place.decodedValuesOverride.insert(QStringLiteral("operator"), QStringLiteral("Example Operator"));
    QVERIFY(PoiInterpretation::matchesName(place, QStringLiteral("Q243")));
    QVERIFY(PoiInterpretation::matchesName(place, QStringLiteral("Operator")));
    QVERIFY(!PoiInterpretation::matchesName(place, QStringLiteral("Q244")));
    QVERIFY(PoiInterpretation::matchesName(place, QStringLiteral("Attraction Q243"), QStringLiteral("Attraction")));
    QVERIFY(!PoiInterpretation::matchesName(place, QStringLiteral("Attraction Q244"), QStringLiteral("Attraction")));
    QCOMPARE(PoiInterpretation::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("Deutsch"), false),
             QStringLiteral("Deutscher Name"));
    QCOMPARE(PoiInterpretation::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("Autre"), true),
             QStringLiteral("Autre"));
    QVERIFY(PoiInterpretation::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("Local"), true).isEmpty());
    QVERIFY(PoiInterpretation::matchedAlternateName(place, QStringLiteral("Local name"), {}, false).isEmpty());
    QVERIFY(PoiInterpretation::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("Deutsch"), true).isEmpty());
    place.decodedValuesOverride.insert(QStringLiteral("brand"), QStringLiteral("Example Brand"));
    place.decodedValuesOverride.insert(QStringLiteral("ref"), QStringLiteral("AB123"));
    place.decodedValuesOverride.insert(QStringLiteral("wikidata"), QStringLiteral("Q123456"));
    place.decodedValuesOverride.insert(QStringLiteral("artist_name"), QStringLiteral("Excluded Artist"));
    place.decodedValuesOverride.insert(QStringLiteral("addr:housename"), QStringLiteral("Excluded House"));
    QCOMPARE(PoiInterpretation::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("Example"), true),
             QStringLiteral("Example Brand"));
    QCOMPARE(PoiInterpretation::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("AB123"), true),
             QStringLiteral("AB123"));
    QCOMPARE(PoiInterpretation::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("Q123456"), true),
             QStringLiteral("Q123456"));
    QVERIFY(PoiInterpretation::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("Excluded"), true).isEmpty());
    QVERIFY(PoiInterpretation::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("Operator"), true).isEmpty());
    place.decodedValuesOverride.insert(QStringLiteral("official_name"), QStringLiteral("Matching official"));
    place.decodedValuesOverride.insert(QStringLiteral("brand"), QStringLiteral("Matching brand"));
    QCOMPARE(PoiInterpretation::matchedAlternateName(place, QStringLiteral("Local name"), QStringLiteral("Matching"), true),
             QStringLiteral("Matching brand"));
    QVERIFY(!details.contains(QStringLiteral("openingHours")));
}

void PoiFilterTest::matchesCustomPoiConditions()
{
    OsmAnd::Amenity place(nullptr);
    const QDateTime midday(QDate(2026, 11, 30), QTime(12, 0), QTimeZone::UTC);
    const auto hours = QStringLiteral("opening_hours");
    const auto weekdayHours = QStringLiteral("Mo-Fr 10:00-14:00");
    QCOMPARE(PoiConditions::openingStatus(weekdayHours, midday), std::optional<bool>(true));
    QCOMPARE(PoiConditions::openingStatus(weekdayHours, midday.addSecs(3 * 3600)), std::optional<bool>(false));
    QVERIFY(!PoiConditions::openingStatus(QStringLiteral("unknown"), midday));
    QVERIFY(!PoiConditions::openingStatus(weekdayHours, QDateTime()));
    place.decodedValuesOverride[hours] = QStringLiteral("unknown");
    const auto unparsed = PoiInterpretation::details(place);
    QCOMPARE(unparsed.value(QStringLiteral("openingHours")).toString(), QStringLiteral("unknown"));
    QVERIFY(!unparsed.contains(QStringLiteral("openNow")));
    place.decodedValuesOverride[hours] = QStringLiteral("24/7");
    const auto alwaysOpen = PoiInterpretation::details(place);
    QCOMPARE(alwaysOpen.value(QStringLiteral("openingHours")).toString(), QStringLiteral("24/7"));
    QCOMPARE(alwaysOpen.value(QStringLiteral("openNow")), QVariant(true));
    place.decodedValuesOverride.remove(hours);
    const auto wheelchair = QStringLiteral("wheelchair");
    const auto seating = QStringLiteral("outdoor_seating");
    const auto cuisine = QStringLiteral("cuisine");
    const auto wheelchairYes = QStringLiteral("wheelchair_yes");
    const auto wheelchairLimited = QStringLiteral("wheelchair_limited");
    const auto seatingYes = QStringLiteral("outdoor_seating_yes");
    const auto cuisineRegional = QStringLiteral("cuisine_regional");
    PoiConditions conditions;
    QVERIFY(conditions.matches(place, midday));
    conditions.openNow = true;
    QVERIFY(!conditions.matches(place, midday));
    place.decodedValuesOverride[hours] = QStringLiteral("Mo-Fr 10:00-14:00");
    QVERIFY(conditions.matches(place, midday));
    QVERIFY(!conditions.matches(place, midday.addSecs(3 * 3600)));
    QVERIFY(!conditions.matches(place, midday.addDays(5)));
    place.decodedValuesOverride[hours] = QStringLiteral("unknown");
    QVERIFY(!conditions.matches(place, midday));
    conditions.openAlways = true;
    place.decodedValuesOverride[hours] = QStringLiteral("Mo-Fr 10:00-14:00");
    QVERIFY(!conditions.matches(place, midday));
    place.decodedValuesOverride[hours] = QStringLiteral("Mo-Su 00:00-24:00");
    QVERIFY(conditions.matches(place, midday));
    place.decodedValuesOverride[hours] = QStringLiteral("24/7");
    conditions.groups.insert(wheelchair, {
        {wheelchairYes, wheelchair, QStringLiteral("yes")},
        {wheelchairLimited, wheelchair, QStringLiteral("limited")}});
    conditions.groups.insert(seating, {{seatingYes, seating, QStringLiteral("yes")}});
    conditions.groups.insert(cuisine, {{cuisineRegional, cuisine, QStringLiteral("regional"), true}});
    place.decodedValuesOverride[wheelchairLimited] = QStringLiteral("");
    place.decodedValuesOverride[cuisine] = QStringLiteral("german; REGIONAL ");
    QVERIFY(!conditions.matches(place, midday));
    place.decodedValuesOverride[seatingYes] = QStringLiteral("yes");
    QVERIFY(conditions.matches(place, midday));
    place.decodedValuesOverride.remove(wheelchairLimited);
    place.decodedValuesOverride[wheelchair] = QStringLiteral("yes");
    QVERIFY(!conditions.matches(place, midday));
    place.decodedValuesOverride[wheelchairYes] = QStringLiteral("yes");
    QVERIFY(conditions.matches(place, midday));
    place.decodedValuesOverride[cuisine] = QStringLiteral("german; regionally inspired");
    QVERIFY(!conditions.matches(place, midday));

}

namespace {
template<typename Item, typename Tap>
void enterPoiName(QQuickWindow *window, const Item &item, const Tap &tap,
                  MapSearch *search, const QString &filter)
{
    const auto name = QStringLiteral("tourist attraction q243");
    QVERIFY(tap("customPoiNameConstraint"));
    for (const auto key : {Qt::Key_T, Qt::Key_O, Qt::Key_U, Qt::Key_R, Qt::Key_I, Qt::Key_S, Qt::Key_T, Qt::Key_Space})
        QTest::keyClick(window, key);
    QTest::keyClick(window, Qt::Key_A);
    for (const auto key : {Qt::Key_T, Qt::Key_T, Qt::Key_R, Qt::Key_A, Qt::Key_C, Qt::Key_T, Qt::Key_I,
                           Qt::Key_O, Qt::Key_N, Qt::Key_Space})
        QTest::keyClick(window, key);
    QTest::keyClick(window, Qt::Key_Q);
    for (const auto key : {Qt::Key_2, Qt::Key_4, Qt::Key_3})
        QTest::keyClick(window, key);
    QVERIFY(item("customPoiNameConstraint"));
    QCOMPARE(item("customPoiNameConstraint")->property("text").toString(), name);
    QVERIFY(tap("saveCustomPoiFilter"));
    QTRY_COMPARE(search->customFilter(filter).value(QStringLiteral("name")).toString(), name);
}
}

void PoiFilterTest::editsCustomPoiFiltersWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto poiMap = searchMap(QStringLiteral("poi_biergarten"), directory);
    QVERIFY(poiMap.isLocalFile());
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QSettings settings(directory.filePath(QStringLiteral("search.ini")), QSettings::IniFormat);
    map->search()->setSettings(settings);
    const QList<QUrl> maps{testMap(), poiMap};
    map->restoreMaps(maps, {13.73815, 51.04933}, 16);
    QTRY_COMPARE(map->openedMaps(), maps);

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch, &item](const char *name) {
        auto *control = item(name);
        if (!control || !control->isVisible())
            return false;
        const auto position = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
        return true;
    };
    const auto id = QStringLiteral("user_beer_gardens");
    auto *action = window->findChild<QObject *>(QStringLiteral("searchAction"));
    // Create and search a custom filter.
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    QVERIFY(tap("searchCategories"));
    QTRY_VERIFY(item("newCustomPoiFilter") && item("newCustomPoiFilter")->isVisible());
    QVERIFY(tap("newCustomPoiFilter"));
    QTRY_VERIFY(item("customPoiFilterTitle") && item("customPoiFilterTitle")->isVisible());
    QVERIFY(tap("saveCustomPoiFilter"));
    QTRY_VERIFY(!map->search()->filterError().isEmpty());
    QVERIFY(item("customPoiFilterTitle")->setProperty("text", QStringLiteral("Beer gardens")));
    QVERIFY(item("customPoiCategoryQuery")->setProperty("text", QStringLiteral("Food")));
    QTRY_VERIFY(item("customPoiCategory-sustenance") && item("customPoiCategory-sustenance")->isVisible());
    QVERIFY(tap("customPoiCategory-sustenance"));
    QTRY_VERIFY(item("customPoiTypeQuery") && item("customPoiTypeQuery")->isVisible());
    QTRY_VERIFY(item("confirmCustomPoiTypes") && item("confirmCustomPoiTypes")->isVisible());
    QVERIFY(item("customPoiTypeQuery")->setProperty("text", QStringLiteral("Biergarten")));
    QTRY_VERIFY(item("customPoiType-biergarten") && item("customPoiType-biergarten")->isVisible());
    waitForLayers(window);
    QVERIFY(!window->grabWindow().isNull());
    saveScreenshot(window, QStringLiteral("phone-custom-poi-types.png"));
    QVERIFY(tap("customPoiType-biergarten"));
    QTRY_VERIFY(item("customPoiType-biergarten")->property("checked").toBool());
    QVERIFY(tap("confirmCustomPoiTypes"));
    QTRY_VERIFY(!item("customPoiTypeQuery") || !item("customPoiTypeQuery")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-custom-poi-filter.png"));
    QVERIFY(tap("saveCustomPoiFilter"));
    QTRY_COMPARE(map->search()->category(), id);
    QTRY_VERIFY(!map->search()->busy());
    QVERIFY(map->search()->rowCount() > 0);
    const auto detailRole = map->search()->roleNames().key("placeDetail");
    const auto titleRole = map->search()->roleNames().key("placeTitle");
    for (int row = 0; row < map->search()->rowCount(); ++row) {
        const auto index = map->search()->index(row);
        const auto detail = map->search()->data(index, detailRole).toString();
        const auto title = map->search()->data(index, titleRole).toString();
        QVERIFY(detail == QStringLiteral("Biergarten") || title == QStringLiteral("Biergarten"));
    }

    // Edit conditions and remove the recent filter.
    QVERIFY(tap("clearPoiCategory"));
    QTRY_VERIFY(item("removeRecentPoiCategory-user_beer_gardens") && item("removeRecentPoiCategory-user_beer_gardens")->isVisible());
    QVERIFY(tap("removeRecentPoiCategory-user_beer_gardens"));
    QTRY_VERIFY(!item("removeRecentPoiCategory-user_beer_gardens")
                || !item("removeRecentPoiCategory-user_beer_gardens")->isVisible());
    QVERIFY(!map->search()->customFilter(id).isEmpty());
    QTRY_VERIFY(item("editCustomPoiFilter-user_beer_gardens") && item("editCustomPoiFilter-user_beer_gardens")->isVisible());
    QVERIFY(tap("editCustomPoiFilter-user_beer_gardens"));
    QTRY_VERIFY(item("customPoiNameConstraint") && item("customPoiNameConstraint")->isVisible());
    QVERIFY(tap("customPoiConditions"));
    QTRY_VERIFY(item("customPoiOpenAlways") && item("customPoiOpenAlways")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(tap("customPoiOpenAlways"));
    QTRY_VERIFY(item("customPoiOpenAlways")->property("checked").toBool());
    auto *group = item("customPoiConditionGroup");
    QVERIFY(group && group->isVisible());
    const auto groups = group->property("model").toList();
    const auto wanted = std::find_if(groups.cbegin(), groups.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("key")).toString() == QStringLiteral("wheelchair_accessibility");
    });
    QVERIFY(wanted != groups.cend());
    QVERIFY(group->setProperty("currentIndex", int(wanted - groups.cbegin())));
    QTRY_VERIFY(item("customPoiCondition-wheelchair_yes") && item("customPoiCondition-wheelchair_yes")->isVisible());
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(tap("customPoiCondition-wheelchair_yes"));
    QTRY_VERIFY(item("customPoiCondition-wheelchair_yes")->property("checked").toBool());
    saveScreenshot(window, QStringLiteral("phone-custom-poi-conditions.png"));
    QVERIFY(tap("confirmCustomPoiConditions"));
    QTRY_VERIFY(!item("customPoiOpenAlways") || !item("customPoiOpenAlways")->isVisible());
    QVERIFY(tap("saveCustomPoiFilter"));
    QTRY_COMPARE(map->search()->category(), id);
    QTRY_VERIFY(!map->search()->busy());
    const auto conditions = map->search()->customFilter(id).value(QStringLiteral("conditions")).toMap();
    QVERIFY(conditions.value(QStringLiteral("openAlways")).toBool());
    QCOMPARE(conditions.value(QStringLiteral("attributes")).toMap().value(QStringLiteral("wheelchair_accessibility")).toStringList(),
             QStringList{QStringLiteral("wheelchair_yes")});
    QCOMPARE(map->search()->rowCount(), 0);

    // Constrain the name and delete the filter.
    QVERIFY(tap("clearPoiCategory"));
    QTRY_VERIFY(item("editCustomPoiFilter-user_beer_gardens") && item("editCustomPoiFilter-user_beer_gardens")->isVisible());
    QVERIFY(tap("editCustomPoiFilter-user_beer_gardens"));
    QTRY_VERIFY(item("customPoiNameConstraint") && item("customPoiNameConstraint")->isVisible());
    QVERIFY(item("customPoiNameConstraint")->setProperty("text", QStringLiteral("No such Biergarten")));
    QVERIFY(tap("saveCustomPoiFilter"));
    QTRY_COMPARE(map->search()->category(), id);
    QTRY_VERIFY(!map->search()->busy());
    QCOMPARE(map->search()->rowCount(), 0);
    QVERIFY(tap("clearPoiCategory"));
    QTRY_VERIFY(item("removeCustomPoiFilter-user_beer_gardens") && item("removeCustomPoiFilter-user_beer_gardens")->isVisible());
    QVERIFY(tap("removeCustomPoiFilter-user_beer_gardens"));
    QTRY_VERIFY(item("confirmRemoveCustomPoiFilter") && item("confirmRemoveCustomPoiFilter")->isVisible());
    QVERIFY(tap("confirmRemoveCustomPoiFilter"));
    QTRY_VERIFY(map->search()->customFilter(id).isEmpty());


    // Search by a typed name.
    const auto eiffel = searchMap(QStringLiteral("eiffel"), directory);
    QVERIFY(eiffel.isLocalFile());
    auto *searchPage = item("searchPage");
    QVERIFY(searchPage && QMetaObject::invokeMethod(searchPage, "closeRequested"));
    QTRY_VERIFY(!item("searchPage") || !item("searchPage")->isVisible());
    const QList<QUrl> parisMaps{testMap(), eiffel};
    map->restoreMaps(parisMaps, {2.2945, 48.8584}, 16);
    QTRY_COMPARE(map->openedMaps(), parisMaps);
    QTRY_VERIFY(QLineF(map->center(), QPointF(2.2945, 48.8584)).length() < 0.001);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(item("searchPage") && item("searchPage")->isVisible());
    QVERIFY(tap("searchCategories"));
    const auto eiffelFilter = map->search()->saveCustomFilter({}, QStringLiteral("Eiffel lookup"), {},
        {{QStringLiteral("tourism"), QVariant::fromValue(nullptr)}});
    QVERIFY(!eiffelFilter.isEmpty());
    QTRY_VERIFY(item("editCustomPoiFilter-user_eiffel_lookup") && item("editCustomPoiFilter-user_eiffel_lookup")->isVisible());
    QVERIFY(tap("editCustomPoiFilter-user_eiffel_lookup"));
    QTRY_VERIFY(item("customPoiNameConstraint") && item("customPoiNameConstraint")->isVisible());
    enterPoiName(window, item, tap, map->search(), eiffelFilter);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(map->search()->category(), eiffelFilter);
    QTRY_VERIFY(!map->search()->busy());
    bool foundTower = false;
    for (int row = 0; row < map->search()->rowCount(); ++row)
        foundTower |= map->search()->osmPoi(row).value(QStringLiteral("names")).toMap().value(QString()).toString()
            == QLatin1String("Tour Eiffel");
    QVERIFY(foundTower);
    saveScreenshot(window, QStringLiteral("phone-custom-poi-type-prefix-result.png"));

}

void PoiFilterTest::searchesEnglishFallbackPoiTypeSuggestions()
{
    const auto previousLocale = QLocale();
    const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
    const QLocale french(QLocale::French);
    QVERIFY(poiTypePhrases(french).value(QStringLiteral("historic_building")).toString().isEmpty());
    QCOMPARE(localizedPoiTypePhrases(QStringLiteral("historic_building"), french),
             QStringLiteral("Historic building"));

    QLocale::setDefault(french);
    MapSearch search;
    const auto suggestionRole = search.roleNames().key("categorySuggestion");
    const auto titleRole = search.roleNames().key("placeTitle");
    const auto matchingTitleRows = [&] {
        QPair<int, int> counts;
        for (int row = 0; row < search.rowCount(); ++row) {
            const auto index = search.index(row);
            if (search.data(index, titleRole).toString() == u"Historic building") {
                if (search.data(index, suggestionRole).toBool())
                    ++counts.first;
                else
                    ++counts.second;
            }
        }
        return counts;
    };

    search.setQuery(QStringLiteral("Historic building"));
    QTRY_COMPARE(matchingTitleRows().first, 1);
    QCOMPARE(matchingTitleRows().second, 0);
}
