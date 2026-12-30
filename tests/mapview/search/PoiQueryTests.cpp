#include <OsmAndCore/QtExtensions.h>

#include "MapViewTest.h"
#include "PoiFilterTest.h"
#include "SearchTestSupport.h"
#include "history/SearchHistoryTest.h"
#include "places/Favorites.h"
#include "routing/RoutePoiCorridor.h"
#include "routing/places/RoutePlaces.h"
#include "routing/places/RoutePoiSearch.h"
#include "search/MapSearch.h"
#include "search/SearchHistory.h"
#include "settings/ApplicationProfiles.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <QPromise>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <OsmAndCore/ObfsCollection.h>
#include <OsmAndCore/SimpleQueryController.h>

#include <algorithm>
#include <memory>

void SearchHistoryTest::recordsAlternateNamesFromIndexedPoiSearch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    // Eiffel's English name is in the OBF name index, not its French native
    // name. This exercises retrieval, rather than only ranking a found POI.
    const auto eiffel = searchMap(QStringLiteral("eiffel"), directory);
    QVERIFY(eiffel.isLocalFile());
    auto paris = std::make_shared<OsmAnd::ObfsCollection>();
    paris->addFile(QFileInfo(eiffel.toLocalFile()));
    MapSearch multilingual;
    const auto role = multilingual.roleNames().key("placeTitle");
    multilingual.setCenter(QPointF(2.2945, 48.8584));
    multilingual.setCollection(paris);
    multilingual.setQuery(QStringLiteral("Eiffel Tower"));
    QTRY_VERIFY(!multilingual.busy());
    bool foundTower = false;
    for (int row = 0; row < multilingual.rowCount(); ++row) {
        const auto names = multilingual.osmPoi(row).value(QStringLiteral("names")).toMap();
        if (names.value(QString()).toString() == QLatin1String("Tour Eiffel")
            && names.value(QStringLiteral("en")).toString() == QLatin1String("Eiffel Tower"))
            foundTower = true;
    }
    QVERIFY(foundTower);
    multilingual.setQuery(QString::fromUtf8("Ајфелов торањ"));
    QTRY_VERIFY(!multilingual.busy());
    bool foundAlternate = false;
    for (int row = 0; row < multilingual.rowCount(); ++row) {
        const auto details = multilingual.osmPoi(row);
        if (details.value(QStringLiteral("names")).toMap().value(QString()).toString() == QLatin1String("Tour Eiffel")
            && details.value(QStringLiteral("alternateNames")).toMap().value(QStringLiteral("sr")).toString()
                == QString::fromUtf8("Ајфелов торањ")) {
            foundAlternate = true;
            const auto metadata = multilingual.historyPoiMetadata(row);
            const auto alternate = metadata.value(QStringLiteral("alternateName")).toString();
            QCOMPARE(alternate, QString::fromUtf8("Ајфелов торањ"));
            const auto rawId = metadata.value(QStringLiteral("osmId")).toString().toLongLong();
            QVERIFY(rawId > 0);
            SearchHistory recorded(directory.filePath(QStringLiteral("eiffel-history.json")));
            const auto title = multilingual.data(multilingual.index(row), role).toString();
            const auto detail = multilingual.data(multilingual.index(row), multilingual.roleNames().key("placeDetail")).toString();
            const auto location = multilingual.data(multilingual.index(row), multilingual.roleNames().key("placeLocation")).toPointF();
            QVERIFY(recorded.recordPoi(title, detail, location, metadata));
            SearchHistory reopened(directory.filePath(QStringLiteral("eiffel-history.json")));
            QCOMPARE(reopened.backupEntries().first().toObject().value(QStringLiteral("alternateName")).toString(),
                     alternate);
            QCOMPARE(reopened.backupEntries().first().toObject().value(QStringLiteral("osmId")).toInteger(), rawId);
        }
    }
    QVERIFY(foundAlternate);
    multilingual.setCategory({});
    multilingual.setQuery(QStringLiteral("Q243"));
    QTRY_VERIFY(!multilingual.busy());
    bool foundIndexed = false;
    for (int row = 0; row < multilingual.rowCount(); ++row) {
        if (multilingual.osmPoi(row).value(QStringLiteral("names")).toMap().value(QString()).toString()
            != QLatin1String("Tour Eiffel"))
            continue;
        const auto metadata = multilingual.historyPoiMetadata(row);
        QCOMPARE(metadata.value(QStringLiteral("alternateName")).toString(), QStringLiteral("Q243"));
        SearchHistory history(directory.filePath(QStringLiteral("eiffel-indexed-history.json")));
        QVERIFY(history.recordPoi(multilingual.data(multilingual.index(row), role).toString(),
                                  multilingual.data(multilingual.index(row), multilingual.roleNames().key("placeDetail")).toString(),
                                  multilingual.data(multilingual.index(row), multilingual.roleNames().key("placeLocation")).toPointF(), metadata));
        SearchHistory reloaded(directory.filePath(QStringLiteral("eiffel-indexed-history.json")));
        QCOMPARE(reloaded.backupEntries().first().toObject().value(QStringLiteral("alternateName")).toString(),
                 QStringLiteral("Q243"));
        foundIndexed = true;
    }
    QVERIFY(foundIndexed);
    multilingual.setQuery(QStringLiteral("No such Eiffel landmark 927461"));
    QTRY_VERIFY(!multilingual.busy());
    for (int row = 0; row < multilingual.rowCount(); ++row) {
        const auto names = multilingual.osmPoi(row).value(QStringLiteral("names")).toMap();
        QVERIFY(names.value(QString()).toString() != QLatin1String("Tour Eiffel"));
    }
}

void SearchHistoryTest::filtersTourismInEnglishAndFrench()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto eiffel = searchMap(QStringLiteral("eiffel"), directory);
    QVERIFY(eiffel.isLocalFile());
    auto paris = std::make_shared<OsmAnd::ObfsCollection>();
    paris->addFile(QFileInfo(eiffel.toLocalFile()));
    QSettings filterSettings(directory.filePath(QStringLiteral("eiffel-filter.ini")), QSettings::IniFormat);
    const auto previousLocale = QLocale();
    const auto restoreLocale = qScopeGuard([previousLocale] { QLocale::setDefault(previousLocale); });
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    MapSearch multilingual;
    multilingual.setCenter(QPointF(2.2945, 48.8584));
    multilingual.setCollection(paris);
    multilingual.setSettings(filterSettings);
    const auto filterId = multilingual.saveCustomFilter({}, QStringLiteral("Eiffel lookup"), QStringLiteral("Tourist attraction Q243"),
                                                        {{QStringLiteral("tourism"), QVariant::fromValue(nullptr)}});
    QVERIFY2(!filterId.isEmpty(), qPrintable(multilingual.filterError()));
    multilingual.setQuery({});
    multilingual.setCategory(filterId);
    QTRY_VERIFY(!multilingual.busy());
    bool foundFiltered = false;
    for (int row = 0; row < multilingual.rowCount(); ++row)
        foundFiltered |= multilingual.osmPoi(row).value(QStringLiteral("names")).toMap().value(QString()).toString()
            == QLatin1String("Tour Eiffel");
    QVERIFY(foundFiltered);
    QLocale::setDefault(QLocale(QLocale::French, QLocale::France));
    const auto frenchId = multilingual.saveCustomFilter({}, QStringLiteral("French Eiffel lookup"),
        QStringLiteral("Attraction touristique Q243"),
        {{QStringLiteral("tourism"), QVariant::fromValue(nullptr)}});
    multilingual.setCategory(frenchId);
    QTRY_VERIFY(!multilingual.busy());
    bool foundFrench = false;
    for (int row = 0; row < multilingual.rowCount(); ++row)
        foundFrench |= multilingual.osmPoi(row).value(QStringLiteral("names")).toMap().value(QString()).toString()
            == QLatin1String("Tour Eiffel");
    QVERIFY(!frenchId.isEmpty());
    QVERIFY(foundFrench);
}

void StartupSearchScenariosTest::searchesNamedPointsOfInterest()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = searchMap(QStringLiteral("poi_biergarten"), directory);
    QVERIFY(file.isLocalFile());

    auto collection = std::make_shared<OsmAnd::ObfsCollection>();
    collection->addFile(QFileInfo(file.toLocalFile()));
    MapSearch search;
    QCOMPARE(search.historyPoiCategory(QStringLiteral("sustenance"), QStringLiteral("parking")),
             QStringLiteral("sustenance"));
    QCOMPARE(search.historyPoiCategory(QStringLiteral("not_a_category"), QStringLiteral("sustenance")),
             QStringLiteral("sustenance"));
    QVERIFY(!search.historyPoiCategory({}, QStringLiteral("parking")).isEmpty());
    QVERIFY(search.historyPoiCategory({}, QStringLiteral("not_a_known_poi_type")).isEmpty());
    const auto parking = search.poiQuery(QStringLiteral("parking"));
    QVERIFY(parking);
    QVERIFY(std::any_of(parking->categories.cbegin(), parking->categories.cend(),
                        [](const auto &types) { return types.contains(QStringLiteral("parking")); }));
    search.setCenter(QPointF(13.73815, 51.04933));
    search.setCollection(collection);
    search.setQuery(QStringLiteral("unsupported previous query"));
    search.setQuery(QStringLiteral("Biergarten"));
    QTRY_VERIFY(!search.busy());
    const auto role = search.roleNames().key("placeTitle");
    QVERIFY(search.rowCount() > 0);
    bool foundPoi = false;
    for (int row = 0; row < search.rowCount(); ++row)
        foundPoi |= search.data(search.index(row), role).toString().startsWith(QStringLiteral("Biergarten"))
            && !search.data(search.index(row), search.roleNames().key("categorySuggestion")).toBool();
    QVERIFY(foundPoi);
    const auto accessibleBiergartens = MapSearch::readPluginFilters(QStringLiteral("search-test"),
        QJsonArray{QJsonObject{{QStringLiteral("filterId"), QStringLiteral("accessible-biergartens")},
                               {QStringLiteral("name"), QStringLiteral("Accessible beer gardens")},
                               {QStringLiteral("acceptedTypes"), QStringLiteral("{\"sustenance\":[\"biergarten\"]}")},
                               {QStringLiteral("filterByName"), QStringLiteral("wheelchair:yes")}}});
    QVERIFY(accessibleBiergartens && accessibleBiergartens->size() == 1);
    QVERIFY(accessibleBiergartens->first().name.isEmpty());
    MapSearch filteredSearch;
    filteredSearch.setCenter(QPointF(13.73815, 51.04933));
    filteredSearch.setCollection(collection);
    filteredSearch.setPluginFilters(QStringLiteral("search-test"), *accessibleBiergartens);
    filteredSearch.setCategory(accessibleBiergartens->firstKey());
    QTRY_VERIFY(!filteredSearch.busy());
    // The accessible Stausee result is 49 km from the fixture's search origin.
    while (filteredSearch.searchRadius() < 60'000) {
        QVERIFY(filteredSearch.canSearchMore());
        filteredSearch.searchMore();
        QTRY_VERIFY(!filteredSearch.busy());
    }
    QStringList accessibleNames;
    for (int row = 0; row < filteredSearch.rowCount(); ++row)
        accessibleNames.append(filteredSearch.data(filteredSearch.index(row), role).toString());
    QVERIFY(accessibleNames.contains(QStringLiteral("Biergarten am Stausee")));
    QVERIFY(!accessibleNames.contains(QStringLiteral("Biergarten Elbsegler")));
    QVERIFY(search.canSearchMore());
    const auto namedCount = search.rowCount();
    search.searchMore();
    QCOMPARE(search.searchRadius(), 20000);
    QCOMPARE(search.rowCount(), namedCount);
    // Refreshing the same search source keeps the expanded radius.
    search.setCollection(collection);
    QCOMPARE(search.searchRadius(), 20000);
    // A replacement discards the old results before searching the new maps.
    search.setCollection(std::make_shared<OsmAnd::ObfsCollection>());
    QCOMPARE(search.searchRadius(), 10000);
    const auto categorySuggestionRole = search.roleNames().key("categorySuggestion");
    QVERIFY(search.rowCount() > 0);
    for (int row = 0; row < search.rowCount(); ++row)
        QVERIFY(search.data(search.index(row), categorySuggestionRole).toBool());
    QTRY_VERIFY(!search.busy());
    QVERIFY(search.rowCount() > 0);
    for (int row = 0; row < search.rowCount(); ++row)
        QVERIFY(search.data(search.index(row), categorySuggestionRole).toBool());
    search.setCollection(collection);
    QTRY_VERIFY(!search.busy());
    QCOMPARE(search.rowCount(), namedCount);
    search.searchMore();
    QCOMPARE(search.searchRadius(), 20000);
    QCOMPARE(search.rowCount(), namedCount);
    // Replacing an in-flight expansion must never restore the old results.
    search.setQuery(QStringLiteral("unsupported query"));
    QCOMPARE(search.searchRadius(), 10000);
    QTRY_VERIFY(!search.busy());
    QCOMPARE(search.rowCount(), 0);
    search.setQuery(QStringLiteral("unsupported query"));
    QTRY_VERIFY(!search.busy());
    QCOMPARE(search.rowCount(), 0);
    QVERIFY(search.canSearchMore());
    search.searchMore();
    QCOMPARE(search.searchRadius(), 20000);
    search.browseAddresses(MapSearch::Address);
    QCOMPARE(search.searchRadius(), 10000);
    for (const auto mode : {MapSearch::Address, MapSearch::City, MapSearch::Postcode}) {
        search.browseAddresses(mode);
        search.setQuery(QStringLiteral("unlikely nonexistent address"));
        QTRY_VERIFY(!search.busy());
        QCOMPARE(search.rowCount(), 0);
        QVERIFY(search.canSearchMore());
        search.searchMore();
        QCOMPARE(search.searchRadius(), 20000);
        // A new query cancels the expansion and resets its radius.
        search.setQuery(QStringLiteral("another nonexistent address"));
        QCOMPARE(search.searchRadius(), 10000);
        QTRY_VERIFY(!search.busy());
        QCOMPARE(search.rowCount(), 0);
    }
    search.browseAddresses(MapSearch::Everywhere);
    search.setQuery(QStringLiteral("51.5, -0.1"));
    QTRY_VERIFY(!search.busy());
    QVERIFY(!search.canSearchMore());
    search.searchMore();
    QCOMPARE(search.searchRadius(), 10000);
    search.setCollection({});
    QVERIFY(!search.canSearchMore());
    search.searchMore();
    QCOMPARE(search.searchRadius(), 10000);
    search.setCollection(collection);
    // Android also matches the registry key, even when the displayed title differs.
    search.setQuery(QStringLiteral("sustenance"));
    const auto suggestionRole = search.roleNames().key("categorySuggestion");
    bool foundSustenance = false;
    for (int row = 0; row < search.rowCount(); ++row) {
        if (search.data(search.index(row), suggestionRole).toBool()
            && search.data(search.index(row), role).toString() == QStringLiteral("Food and drink"))
            foundSustenance = true;
    }
    QVERIFY(foundSustenance);
    search.setPluginFilters(QStringLiteral("search-test"), {
        {QStringLiteral("test-coffee"), {QStringLiteral("Coffee fixture"), {},
                                         {{QStringLiteral("sustenance"), {}}}, {}}}
    });
    search.setQuery(QStringLiteral("Coffee"));
    int suggestion = -1;
    for (int row = 0; row < search.rowCount(); ++row)
        if (search.data(search.index(row), suggestionRole).toBool()
            && search.data(search.index(row), role).toString() == QStringLiteral("Coffee fixture"))
            suggestion = row;
    QVERIFY(suggestion >= 0);
    search.enterCategorySuggestion(-1);
    QCOMPARE(search.query(), QStringLiteral("Coffee"));
    search.enterCategorySuggestion(suggestion);
    QCOMPARE(search.query(), QString());
    QCOMPARE(search.category(), QStringLiteral("test-coffee"));
    QTRY_VERIFY(!search.busy());
    search.setCategory({});

    search.setQuery({});
    search.setCategory(QStringLiteral("sustenance"));
    QTRY_VERIFY(!search.busy());
    QVERIFY(search.rowCount() > 0);
    const auto count = search.rowCount();
    const auto first = search.data(search.index(0), role);
    QVERIFY(search.canSearchMore());
    search.searchMore();
    QVERIFY(search.busy());
    QCOMPARE(search.rowCount(), count);
    QCOMPARE(search.data(search.index(0), role), first);
    QTRY_VERIFY(!search.busy());
    QVERIFY(search.rowCount() >= count);
    for (const int radius : {60000, 120000, 360000, 720000, 2160000}) {
        QVERIFY(search.canSearchMore());
        search.searchMore();
        QCOMPARE(search.searchRadius(), radius);
        QTRY_VERIFY(!search.busy());
    }
    QVERIFY(!search.canSearchMore());
    search.searchMore();
    QCOMPARE(search.searchRadius(), 2160000);
    search.setQuery(QStringLiteral("unsupported query"));
    QCOMPARE(search.searchRadius(), 10000);
    QTRY_VERIFY(!search.busy());
    QCOMPARE(search.rowCount(), 0);

    search.setQuery(QStringLiteral("Biergarten"));
    QTRY_VERIFY(!search.busy());
    QVERIFY(search.rowCount() > 0);
    QVERIFY(search.canSearchMore());
    search.searchMore();
    QCOMPARE(search.searchRadius(), 20000);
    search.setCollection(collection);
    QCOMPARE(search.searchRadius(), 20000);
    search.setCollection(std::make_shared<OsmAnd::ObfsCollection>());
    QCOMPARE(search.query(), QStringLiteral("Biergarten"));
    QCOMPARE(search.searchRadius(), 10000);
    QCOMPARE(search.rowCount(), 0);
    QTRY_VERIFY(!search.busy());
    QCOMPARE(search.rowCount(), 0);
    search.setCollection(collection);
    QTRY_VERIFY(!search.busy());
    QVERIFY(search.rowCount() > 0);
}

static void findBiergartenLocation(MapSearch &search, const std::shared_ptr<OsmAnd::ObfsCollection> &collection,
                                   QPointF &location)
{
    search.setCenter(QPointF(13.73815, 51.04933));
    search.setCollection(collection);
    search.setQuery(QStringLiteral("Biergarten"));
    QTRY_VERIFY(!search.busy());
    const auto locationRole = search.roleNames().key("placeLocation");
    const auto suggestionRole = search.roleNames().key("categorySuggestion");
    const auto placeRow = [&] {
        for (int row = 0; row < search.rowCount(); ++row) {
            const auto index = search.index(row);
            if (!search.data(index, suggestionRole).toBool()
                && !search.data(index, locationRole).toPointF().isNull())
                return row;
        }
        return -1;
    };
    QTRY_VERIFY(placeRow() >= 0);
    location = search.data(search.index(placeRow()), locationRole).toPointF();
}

void PoiFilterTest::matchesRouteTilesAcrossDateline()
{
    const RoutePoiCorridor dateline({{179.997, 0}, {-179.997, 0}}, 100);
    QVERIFY(dateline.containsTile(0, 32768, 16));
    QVERIFY(dateline.containsTile(65535, 32767, 16));
    QVERIFY(dateline.containsTile(0, 16384, 15));
    QVERIFY(dateline.containsTile(131071, 65536, 17));
    QVERIFY(!dateline.containsTile(32768, 32768, 16));
    QVERIFY(!dateline.containsTile(-1, 32768, 16));
}

void MapViewTest::findsPoisAlongRoute()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = searchMap(QStringLiteral("poi_biergarten"), directory);
    QVERIFY(file.isLocalFile());
    auto collection = std::make_shared<OsmAnd::ObfsCollection>();
    collection->addFile(QFileInfo(file.toLocalFile()));
    MapSearch search;
    QPointF location;
    findBiergartenLocation(search, collection, location);
    if (QTest::currentTestFailed())
        return;
    const QList<QPointF> route{location - QPointF(0.001, 0), location + QPointF(0.001, 0)};
    const auto query = search.poiQuery(QStringLiteral("sustenance"));
    QVERIFY(query);
    const auto controller = std::make_shared<OsmAnd::SimpleQueryController>();
    controller->abort();
    QVERIFY(RoutePoiSearch::find(*query, route, 100, controller).isEmpty());

    QSettings settings(directory.filePath(QStringLiteral("route-settings.ini")), QSettings::IniFormat);
    Favorites favorites(directory.filePath(QStringLiteral("route-favorites.gpx")));
    ApplicationProfiles profiles(settings);
    RoutePlaces places(settings, profiles, favorites);
    places.setSearch(&search);
    places.setPoiFilter(QStringLiteral("sustenance"));
    places.m_route = route;
    places.queuePoiSearch();
    QTRY_VERIFY(!places.poiBusy());
    QVERIFY(std::any_of(places.m_poiMatches.cbegin(), places.m_poiMatches.cend(), [&location](const auto &match) {
        return match.place.location == location && match.deviation < 1;
    }));
    places.m_route = {{0, 0}, {0.01, 0}};
    places.queuePoiSearch();
    QTRY_VERIFY(!places.poiBusy());
    QVERIFY(places.m_poiMatches.isEmpty());
    places.m_route = route;

    // Hold the old worker at completion, then let its cancellation launch an
    // actual replacement query over the OBF through the normal watcher path.
    places.m_poiController = std::make_shared<OsmAnd::SimpleQueryController>();
    const auto oldController = places.m_poiController;
    QPromise<QList<RouteProximity::Match>> oldWorker;
    oldWorker.start();
    places.m_poiWorker.setFuture(oldWorker.future());
    places.setPoiBusy(true);
    places.queuePoiSearch();
    QVERIFY(oldController->isAborted());
    const auto stale = RouteProximity::find(route, {{QStringLiteral("Stale"), {}, location}}, 100);
    QCOMPARE(stale.size(), 1);
    oldWorker.addResult(stale);
    oldWorker.finish();
    QTRY_VERIFY(!places.poiBusy());
    QVERIFY(!places.m_poiController);
    QVERIFY(std::any_of(places.m_poiMatches.cbegin(), places.m_poiMatches.cend(),
        [&location](const auto &match) { return match.place.location == location; }));
    QVERIFY(std::none_of(places.m_poiMatches.cbegin(), places.m_poiMatches.cend(),
        [](const auto &match) { return match.place.title == QStringLiteral("Stale"); }));
}
