#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/GpxDocument.h>

#include "mapview/CheckedTouch.h"
#include "mapview/plugins/PluginTest.h"
#include "mapview/plugins/PluginPackageTestSupport.h"
#include "mapview/TestSupport.h"
#include "PluginFilterTokens.h"
#include "fixtures/MapDownloadFixtures.h"
#include "map/MapSession.h"
#include "map/MapView.h"
#include "plugins/BundledPlugins.h"
#include "plugins/PluginPackages.h"
#include "routing/measurement/MeasureRoute.h"
#include "routing/RoutePlanner.h"
#include "routing/RouteProvider.h"
#include "search/MapSearch.h"
#include "search/PoiAdditionalNames.h"
#include "settings/ApplicationProfiles.h"
#include "settings/UnitFormatter.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QLineF>
#include <QLocale>
#include <QQuickItem>
#include <QScopeGuard>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTranslator>
#include <QtTest>

#include <algorithm>

using namespace MapViewTestSupport;
using PluginPackageTestSupport::writeBytes;

namespace {
struct WinterPackage {
    void writeOriginal();
    void openWinterSearch(QQuickWindow *window, QPointingDevice *touch, QObject *layers, MapView *map);
    void activateInWindow();
    void verifyDamagedRestore();
    void verifyFilterOwnership(MapView &map, ApplicationProfiles &profiles, PluginPackages &restored);
    void replacePackage(MapView &map, ApplicationProfiles &profiles, PluginPackages &restored);
    void reinstall(MapView &map, ApplicationProfiles &profiles, PluginPackages &restored, const QString &key);

    const QTemporaryDir directory;
    const QString storage = directory.filePath(QStringLiteral("packages"));
    const QString file = directory.filePath(QStringLiteral("winter.osf"));
    const QByteArray manifest = QByteArrayLiteral(R"json({"version":3,"items":[
        {"type":"PLUGIN","pluginId":"example.winter","name":{"":"Winter routes"}},
        {"type":"FILE","pluginId":"example.winter","subtype":"routing_config","file":"/routing/winter.xml"},
        {"type":"PROFILE","pluginId":"example.winter","file":"/profile_winter.json",
         "appMode":{"stringKey":"winter_bike","userProfileName":"Winter bike","parent":"bicycle","routingProfile":"winter.xml/bicycle"}},
        {"type":"POI_UI_FILTERS","pluginId":"example.winter","items":[
         {"filterId":"winter_shops","name":"Winter shops","filterByName":"ski wheelchair:yes ouvert","acceptedTypes":"{\"sustenance\":[\"biergarten\"]}"},
         {"filterId":"bad","name":"Unsupported","acceptedTypes":"{\"nonexistent_category\":null}"}]},
        {"type":"POI_UI_FILTERS","pluginId":"example.winter","file":"missing-pois.json"},
        {"type":"QUICK_ACTIONS","pluginId":"example.winter","buttonState":{"id":"winter","enabled":true},
         "items":[{"name":"Find winter shops","actionType":"search.view.showhide","params":"{}"},
                  {"actionType":"nav.destination.replace","params":"{\"select_location_manually\":\"false\"}"},
                  {"name":"Unsupported","actionType":"unsupported"}]},
        {"type":"QUICK_ACTIONS","pluginId":"example.winter","buttonState":{"id":"hidden","enabled":false},
         "items":[{"type":50}]},
        {"type":"POI_UI_FILTERS","pluginId":"example.other","items":[
         {"filterId":"unowned","name":"Unowned","acceptedTypes":"{\"shop\":null}"}]},
        {"type":"PROFILE","pluginId":"example.other","appMode":{"stringKey":"unowned"}}
    ]})json");
    const QByteArray router = QByteArrayLiteral(R"xml(
        <osmand_routing_config defaultProfile="bicycle">
            <routingProfile name="bicycle" baseProfile="bicycle">
                <parameter id="avoid_ice" name="Avoid ice" type="boolean" default="true"/>
                <way attribute="access"><select value="1"/></way>
                <way attribute="speed"><select value="15" type="speed"/></way>
            </routingProfile>
        </osmand_routing_config>)xml");
    QSettings settings{directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat};
    const QString owner = QStringLiteral("example.winter");
    const QString routingId = QStringLiteral("plugin:example.winter/winter.xml/bicycle");
    const QString profileId = QStringLiteral("winter_bike");
    const QString changedFilterId = QStringLiteral("plugin:example.winter/winter_gear");
    void verifySearchTerms(MapView *map);
    void chooseMeasurementProfile(QQuickWindow *window, QPointingDevice *touch);
    void verifyProfileRows(RoutePlanner &planner, MeasureRoute &measurement);
    const QString filterId = QStringLiteral("plugin:example.winter/winter_shops");
    bool hasFilter(const MapSearch &search) const
    {
        const auto categories = search.categories();
        return std::any_of(categories.cbegin(), categories.cend(), [this](const QVariant &entry) {
            const auto category = entry.toMap();
            return category.value(QStringLiteral("key")).toString() == filterId
                && category.value(QStringLiteral("title")).toString() == QStringLiteral("Winter shops");
        });
    }
    static auto entries(const ApplicationProfiles &profiles, const QString &id)
    {
        const auto allProfiles = profiles.profiles();
        return std::count_if(allProfiles.cbegin(), allProfiles.cend(), [&id](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("id")).toString() == id;
        });
    }
};

void WinterPackage::writeOriginal()
{
    QVERIFY(RouteProvider::validatePluginRouters({{QStringLiteral("winter.xml"), router}}));
    QVERIFY(!RouteProvider::validatePluginRouters({
        {QStringLiteral("winter.xml"), QByteArrayLiteral(
            "<osmand_routing_config><parameter id=\"invalid\"/></osmand_routing_config>")}}));
    QVERIFY(writeBytes(file, MapDownloadFixtures::archiveBytes({
        {"winter.osf/items.json", manifest},
        {"winter.osf/routing/winter.xml", router},
        {"winter.osf/profile_winter.json", R"json({"default_metric_system":"MILES_AND_FEET"})json"}
    })));
}


void WinterPackage::verifySearchTerms(MapView *map)
{
    const auto query = map->search()->poiQuery(filterId);
    QVERIFY(query);
    QCOMPARE(query->name, QStringLiteral("ski"));
    QVERIFY(query->conditions.openNow);
    QCOMPARE(query->conditions.groups.value(QStringLiteral("wheelchair_accessibility")).size(), 1);
    OsmAnd::Amenity candidate(nullptr);
    OsmAnd::Amenity::DecodedCategory category;
    category.category = QStringLiteral("sustenance");
    category.subcategory = QStringLiteral("biergarten");
    candidate.decodedCategoriesOverride.append(category);
    candidate.nativeName = QStringLiteral("Ski cafe");
    candidate.decodedValuesOverride.insert(QStringLiteral("opening_hours"), QStringLiteral("24/7"));
    candidate.decodedValuesOverride.insert(QStringLiteral("wheelchair_yes"), QStringLiteral("yes"));
    QVERIFY(query->matches(candidate));
    candidate.decodedValuesOverride[QStringLiteral("opening_hours")] = QStringLiteral("off");
    QVERIFY(!query->matches(candidate));
    candidate.decodedValuesOverride[QStringLiteral("opening_hours")] = QStringLiteral("24/7");
    candidate.decodedValuesOverride.remove(QStringLiteral("wheelchair_yes"));
    candidate.decodedValuesOverride.insert(QStringLiteral("wheelchair_no"), QStringLiteral("no"));
    QVERIFY(!query->matches(candidate));
    candidate.decodedValuesOverride.remove(QStringLiteral("wheelchair_no"));
    candidate.decodedValuesOverride.insert(QStringLiteral("wheelchair_yes"), QStringLiteral("yes"));
    candidate.nativeName = QStringLiteral("Other cafe");
    QVERIFY(!query->matches(candidate));
    auto attributeQuery = *query;
    attributeQuery.name = QStringLiteral("cafe CONTACT:PHONE");
    candidate.decodedValuesOverride.insert(QStringLiteral("contact_phone"), QStringLiteral("+33 1 23"));
    QVERIFY(attributeQuery.matches(candidate));
    candidate.decodedValuesOverride.remove(QStringLiteral("contact_phone"));
    QVERIFY(!attributeQuery.matches(candidate));
    candidate.decodedValuesOverride.insert(QStringLiteral("contact_phone"), QStringLiteral(""));
    QVERIFY(attributeQuery.matches(candidate));
    attributeQuery.name = QStringLiteral("missing CONTACT:PHONE");
    QVERIFY(!attributeQuery.matches(candidate));
    attributeQuery.name = QStringLiteral("CONTACT:PHONE");
    QVERIFY(attributeQuery.matches(candidate));
    candidate.nativeName = QStringLiteral("Ski cafe");
    candidate.decodedCategoriesOverride.clear();
    QVERIFY(!query->matches(candidate));
}

void WinterPackage::chooseMeasurementProfile(QQuickWindow *window, QPointingDevice *touch)
{
    const auto tap = [window, touch](QQuickItem *target) {
        return CheckedTouch::tapControl(window, touch, target);
    };
    auto *measureAction = window->findChild<QObject *>(QStringLiteral("measureRouteAction"));
    QVERIFY(measureAction && QMetaObject::invokeMethod(measureAction, "trigger"));
    auto *measurement = window->findChild<MeasureRoute *>();
    QVERIFY(measurement);
    QVERIFY(measurement->append(QPointF(24.159547, 56.92607)));
    QVERIFY(measurement->append(QPointF(24.164, 56.925)));
    QVERIFY(measurement->append(QPointF(24.169659, 56.923128)));
    const auto originalMeasurementPoints = measurement->points();
    auto *approximate = sceneItem(window->contentItem(), QStringLiteral("approximateMeasurement"));
    QTRY_VERIFY(approximate && approximate->isVisible() && approximate->isEnabled());
    QVERIFY(tap(approximate));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("measurementApproximationDialog"));
    QTRY_VERIFY(dialog && dialog->property("opened").toBool());
    auto *selector = sceneItem(window->contentItem(), QStringLiteral("approximationProfile"));
    QVERIFY(selector);
    auto *distance = sceneItem(window->contentItem(), QStringLiteral("approximationDistance"));
    QVERIFY(distance && distance->isVisible());
    const auto distanceEnd = distance->mapToScene(QPointF(distance->width() - 3, distance->height() / 2)).toPoint();
    QTest::touchEvent(window, touch).press(0, distanceEnd, window);
    QTest::touchEvent(window, touch).release(0, distanceEnd, window);
    QTRY_COMPARE(distance->property("value").toInt(), 100);
    int pluginIndex = -1;
    const auto rows = measurement->routingProfiles();
    for (int i = 0; i < rows.size(); ++i)
        if (rows.at(i).toMap().value(QStringLiteral("id")).toString() == profileId)
            pluginIndex = i;
    QVERIFY(pluginIndex >= 0);
    QVERIFY(tap(selector));
    const auto readyChoice = [window, selector, pluginIndex] {
        auto *choice = visibleComboBoxPopupChoice(selector, pluginIndex);
        QPointF center;
        return CheckedTouch::centerVisibleThroughClips(choice, center)
            && window->contentItem()->contains(center) ? choice : nullptr;
    };
    QTRY_VERIFY(readyChoice());
    QVERIFY(tap(readyChoice()));
    QTRY_COMPARE(selector->property("currentValue").toString(), profileId);
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
    QVERIFY2(measurement->approximationPreview(), qPrintable(measurement->approximationError()));
    QCOMPARE(measurement->points(), originalMeasurementPoints);
    saveScreenshot(window, QStringLiteral("phone-measurement-plugin-profile.png"));
    auto *cancel = sceneItem(window->contentItem(), QStringLiteral("cancelApproximation"));
    QVERIFY(cancel && cancel->isVisible());
    QVERIFY(tap(cancel));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QCOMPARE(measurement->points(), originalMeasurementPoints);
    QVERIFY(QMetaObject::invokeMethod(window, "stopMeasurement"));
    QVERIFY(layersReady(window));
}

void WinterPackage::verifyProfileRows(RoutePlanner &planner, MeasureRoute &measurement)
{
    const auto plannerRows = planner.applicationRoutingProfiles();
    QStringList plannerIds;
    for (const auto &entry : plannerRows) {
        const auto row = entry.toMap();
        plannerIds.append(row.value(QStringLiteral("id")).toString());
        QCOMPARE(row.keys(), (QStringList{QStringLiteral("id"), QStringLiteral("name"),
                                          QStringLiteral("routingProfile")}));
    }
    QCOMPARE(plannerIds, (QStringList{QStringLiteral("car"), QStringLiteral("bicycle"),
                                      QStringLiteral("pedestrian"), QStringLiteral("public_transport"),
                                      profileId}));
    QCOMPARE(plannerRows.last().toMap(),
             (QVariantMap{{QStringLiteral("id"), profileId}, {QStringLiteral("name"), QStringLiteral("Winter bike")},
                          {QStringLiteral("routingProfile"), routingId}}));

    const auto measurementRows = measurement.routingProfiles();
    QStringList measurementIds;
    for (const auto &entry : measurementRows) {
        const auto row = entry.toMap();
        measurementIds.append(row.value(QStringLiteral("id")).toString());
        QCOMPARE(row.keys(), (QStringList{QStringLiteral("id"), QStringLiteral("name"),
                                          QStringLiteral("offlineRouter")}));
    }
    QCOMPARE(measurementIds, (QStringList{QStringLiteral("car"), QStringLiteral("bicycle"),
                                          QStringLiteral("pedestrian"), profileId}));
    QCOMPARE(measurementRows.last().toMap(),
             (QVariantMap{{QStringLiteral("id"), profileId}, {QStringLiteral("name"), QStringLiteral("Winter bike")},
                          {QStringLiteral("offlineRouter"), true}}));
}

void WinterPackage::openWinterSearch(QQuickWindow *window, QPointingDevice *touch, QObject *layers, MapView *map)
{
    const auto tap = [window, touch](QQuickItem *target) {
        return CheckedTouch::tapControl(window, touch, target);
    };
    auto *quickActions = sceneItem(window->contentItem(), QStringLiteral("quickActionsButton"));
    QTRY_VERIFY(quickActions && quickActions->isVisible() && quickActions->isEnabled());
    QVERIFY(tap(quickActions));
    auto *menu = window->findChild<QObject *>(QStringLiteral("quickActionsMenu"));
    QVERIFY(menu);
    QTRY_VERIFY(menu->property("opened").toBool());
    auto *content = menu->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    const auto packageAction = [content] {
        return sceneItem(content, QStringLiteral("quickActionRun-plugin:example.winter/winter/0"));
    };
    QTRY_VERIFY(packageAction() && packageAction()->isVisible());
    map->search()->setCategory({});
    QVERIFY(tap(packageAction()));
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    QVERIFY(layersReady(window));
    auto *currentPage = layers->property("currentItem").value<QObject *>();
    QVERIFY(currentPage);
    QCOMPARE(currentPage->property("search").value<MapSearch *>(), map->search());
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchCategories")));
    QVERIFY(tap(sceneItem(window->contentItem(), QStringLiteral("searchCategories"))));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchCategory-") + filterId));
    map->search()->setCategory({});
    QVERIFY(tap(sceneItem(window->contentItem(), QStringLiteral("searchCategory-") + filterId)));
    QTRY_COMPARE(map->search()->category(), filterId);
}

void WinterPackage::activateInWindow()
{
    ApplicationProfiles profiles(settings);
    PluginPackages packages(storage);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("startupMaps"), QVariantList{
                                      QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}},
                                 {QStringLiteral("pluginPackages"), QVariant::fromValue(&packages)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->search()->setSettings(settings);
    const auto personal = map->search()->saveCustomFilter({}, QStringLiteral("Personal shops"), {},
        {{QStringLiteral("shop"), QVariant::fromValue(nullptr)}}, {});
    QVERIFY(!personal.isEmpty());
    packages.restoreEnabledStyles(*map, settings, nullptr, &profiles);
    QVERIFY(packages.importPackage(QUrl::fromLocalFile(file)));
    QVERIFY(!packages.importPackage(QUrl::fromLocalFile(file)));
    QCOMPARE(packages.packages().size(), 1);
    QCOMPARE(entries(profiles, profileId), 0);
    QVERIFY(!hasFilter(*map->search()));
    QVERIFY(packages.quickActions().isEmpty());

    auto *action = window->findChild<QObject *>(QStringLiteral("pluginsAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    const auto button = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("stylePlugin-example.winter"));
    };
    auto *page = sceneItem(window->contentItem(), QStringLiteral("pluginsPage"));
    QVERIFY(page);
    auto *scroll = page->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll && QMetaObject::invokeMethod(scroll, "cancelFlick"));
    window->grabWindow();
    const auto bottom = scroll->property("originY").toReal() + scroll->property("contentHeight").toReal()
        + scroll->property("bottomMargin").toReal() - scroll->height();
    QVERIFY(scroll->setProperty("contentY", bottom));
    QTRY_VERIFY(button() && scroll->mapRectToScene(scroll->boundingRect()).contains(sceneCenter(button())));
    auto *touch = QTest::createTouchDevice();
    const auto point = sceneCenter(button());
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_COMPARE(entries(profiles, profileId), 1);
    QCOMPARE(entries(profiles, QStringLiteral("unowned")), 0);
    QVERIFY(hasFilter(*map->search()));
    verifySearchTerms(map);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(!map->search()->customFilter(personal).isEmpty());
    map->search()->setCategory(QStringLiteral("plugin:example.other/unowned"));
    QVERIFY(map->search()->category().isEmpty());
    map->search()->setCategory(filterId);
    QCOMPARE(map->search()->category(), filterId);
    saveScreenshot(window, QStringLiteral("phone-plugin-app-profiles.png"));

    QCOMPARE(packages.quickActions().size(), 2);
    QCOMPARE(packages.quickActions().at(1).toMap().value(QStringLiteral("type")).toString(),
             QStringLiteral("nav.destination.replace"));
    QVERIFY(!packages.quickActions().at(1).toMap().value(QStringLiteral("manualLocation")).toBool());
    auto *pageStack = window->property("pageStack").value<QObject *>();
    QVERIFY(pageStack);
    auto *layers = pageStack->property("layers").value<QObject *>();
    QVERIFY(layers && QMetaObject::invokeMethod(layers, "clear"));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(map->mapAvailable());
    chooseMeasurementProfile(window, touch);
    if (QTest::currentTestFailed())
        return;
    openWinterSearch(window, touch, layers, map);
    if (QTest::currentTestFailed())
        return;

    profiles.setActive(profileId);
    profiles.setStartup(profileId);
    QCOMPARE(profiles.active(), profileId);
    QCOMPARE(profiles.routingProfile(), routingId);
    const auto parameters = RouteProvider::availableParameters(routingId);
    QCOMPARE(parameters.size(), 1);
    QCOMPARE(parameters.first().id, QStringLiteral("avoid_ice"));
    QVERIFY(parameters.first().enabledByDefault);
    const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
    const QPointF start(24.159547, 56.92607);
    const QPointF end(24.169659, 56.923128);
    const auto route = RouteProvider::calculate({fixture}, start, end, routingId);
    QVERIFY2(route.error.isEmpty(), qPrintable(route.error));
    QVERIFY(route.points.size() > 2);
    QVERIFY(QLineF(route.points.first(), start).length() < 0.001);
    QVERIFY(QLineF(route.points.last(), end).length() < 0.001);
    QVERIFY(route.distance > 0 && route.duration > 0);
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::MilesFeet);
    profiles.setDistanceUnit(UnitFormatter::KilometersMeters);
}

void WinterPackage::verifyDamagedRestore()
{
    // A damaged package must not disable previously stored profile settings.
    const auto stored = QDir(storage).entryList({QStringLiteral("*.osf")}, QDir::Files);
    QCOMPARE(stored.size(), 1);
    const auto storedPath = QDir(storage).filePath(stored.first());
    QFile storedFile(storedPath);
    QVERIFY(storedFile.open(QIODevice::ReadOnly));
    const auto savedPackage = storedFile.readAll();
    storedFile.close();
    QVERIFY(writeBytes(storedPath, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    {
        MapView failedMap;
        ApplicationProfiles failedProfiles(settings);
        PluginPackages failedRestore(storage);
        failedRestore.restoreEnabledStyles(failedMap, settings, nullptr, &failedProfiles);
        QVERIFY(!failedRestore.error().isEmpty());
        QCOMPARE(entries(failedProfiles, profileId), 1);
        QCOMPARE(failedProfiles.active(), profileId);
        QCOMPARE(failedProfiles.distanceUnit(), UnitFormatter::KilometersMeters);
    }
    QVERIFY(writeBytes(storedPath, savedPackage));
}

void WinterPackage::verifyFilterOwnership(MapView &map, ApplicationProfiles &profiles, PluginPackages &restored)
{
    QVERIFY(hasFilter(*map.search()));
    const auto query = map.search()->poiQuery(filterId);
    QVERIFY(query);
    QVERIFY(query->conditions.openNow);
    QCOMPARE(query->conditions.groups.value(QStringLiteral("wheelchair_accessibility")).size(), 1);
    const auto personalFilters = map.search()->categories();
    QVERIFY(std::any_of(personalFilters.cbegin(), personalFilters.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("title")).toString() == QStringLiteral("Personal shops");
    }));
    QCOMPARE(restored.quickActions().size(), 2);
    map.search()->setCategory(filterId);
    QCOMPARE(map.search()->category(), filterId);
    QVERIFY(restored.setStylePluginEnabled(owner, false));
    QVERIFY(restored.quickActions().isEmpty());
    QVERIFY(!RouteProvider::supportsProfile(routingId));
    QVERIFY(!hasFilter(*map.search()));
    QVERIFY(!map.search()->poiQuery(filterId));
    const auto retainedFilters = map.search()->categories();
    QVERIFY(std::any_of(retainedFilters.cbegin(), retainedFilters.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("title")).toString() == QStringLiteral("Personal shops");
    }));
    QVERIFY(map.search()->category().isEmpty());
    QCOMPARE(entries(profiles, profileId), 0);
    QVERIFY(profiles.active() != profileId);
    QVERIFY(profiles.startup() != profileId);
    QVERIFY(restored.setStylePluginEnabled(owner, true));
    const auto reenabledQuery = map.search()->poiQuery(filterId);
    QVERIFY(reenabledQuery);
    OsmAnd::Amenity reenabledCandidate(nullptr);
    OsmAnd::Amenity::DecodedCategory reenabledCategory;
    reenabledCategory.category = QStringLiteral("sustenance");
    reenabledCategory.subcategory = QStringLiteral("biergarten");
    reenabledCandidate.decodedCategoriesOverride.append(reenabledCategory);
    reenabledCandidate.nativeName = QStringLiteral("Ski cafe");
    reenabledCandidate.decodedValuesOverride.insert(QStringLiteral("opening_hours"), QStringLiteral("24/7"));
    QVERIFY(!reenabledQuery->matches(reenabledCandidate));
    reenabledCandidate.decodedValuesOverride.insert(QStringLiteral("wheelchair_yes"), QStringLiteral("yes"));
    QVERIFY(reenabledQuery->matches(reenabledCandidate));
    QCOMPARE(entries(profiles, profileId), 1);
    profiles.setActive(profileId);
    QCOMPARE(profiles.active(), profileId);
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::KilometersMeters);
    QVERIFY(profiles.setAvailable(profileId, false));
    QVERIFY(restored.setStylePluginEnabled(owner, false));
    QVERIFY(restored.setStylePluginEnabled(owner, true));
    QCOMPARE(entries(profiles, profileId), 1);
    profiles.setActive(profileId);
    QVERIFY(profiles.active() != profileId);
}

void WinterPackage::replacePackage(MapView &map, ApplicationProfiles &profiles, PluginPackages &restored)
{
    const auto key = restored.packages().first().toMap().value(QStringLiteral("key")).toString();
    QVERIFY(restored.setStylePluginEnabled(owner, false));
    const auto changedFile = directory.filePath(QStringLiteral("winter-changed.osf"));
    auto changedManifest = manifest;
    changedManifest.replace("winter_shops", "winter_gear");
    changedManifest.replace("Winter shops", "Winter gear");
    QVERIFY(writeBytes(changedFile, MapDownloadFixtures::archiveBytes({
        {"winter.osf/items.json", changedManifest},
        {"winter.osf/routing/winter.xml", router},
        {"winter.osf/profile_winter.json", R"json({"default_metric_system":"MILES_AND_FEET"})json"}
    })));
    const auto brokenFile = directory.filePath(QStringLiteral("winter-broken.osf"));
    QVERIFY(writeBytes(brokenFile, MapDownloadFixtures::archiveBytes({
        {"winter.osf/items.json", changedManifest},
        {"winter.osf/profile_winter.json", R"json({"default_metric_system":"MILES_AND_FEET"})json"}
    })));
    QVERIFY(!restored.updatePackage(key, QUrl::fromLocalFile(brokenFile)));
    QVERIFY(restored.setStylePluginEnabled(owner, true));
    QVERIFY(hasFilter(*map.search()));
    QVERIFY(!map.search()->poiQuery(changedFilterId));
    QVERIFY(restored.setStylePluginEnabled(owner, false));
    QVERIFY(restored.updatePackage(key, QUrl::fromLocalFile(changedFile)));
    QVERIFY(restored.setStylePluginEnabled(owner, true));
    QVERIFY(!hasFilter(*map.search()));
    QVERIFY(!map.search()->poiQuery(filterId));
    const auto changedFilter = map.search()->poiQuery(changedFilterId);
    QVERIFY(changedFilter);
    QVERIFY(changedFilter->conditions.openNow);
    const auto changedFilters = map.search()->categories();
    QVERIFY(std::any_of(changedFilters.cbegin(), changedFilters.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("title")).toString() == QStringLiteral("Personal shops");
    }));
    QCOMPARE(entries(profiles, profileId), 1);
    QVERIFY(profiles.setAvailable(profileId, true));
    profiles.setActive(profileId);
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::KilometersMeters);
    {
        MapView restartedMap;
        restartedMap.search()->setSettings(settings);
        ApplicationProfiles restartedProfiles(settings);
        PluginPackages restarted(storage);
        restarted.restoreEnabledStyles(restartedMap, settings, nullptr, &restartedProfiles);
        QVERIFY2(restarted.error().isEmpty(), qPrintable(restarted.error()));
        QVERIFY(!restartedMap.search()->poiQuery(filterId));
        QVERIFY(restartedMap.search()->poiQuery(changedFilterId));
        QCOMPARE(entries(restartedProfiles, profileId), 1);
        restartedProfiles.setActive(profileId);
        QCOMPARE(restartedProfiles.distanceUnit(), UnitFormatter::KilometersMeters);
    }
    reinstall(map, profiles, restored, key);
}

void WinterPackage::reinstall(MapView &map, ApplicationProfiles &profiles, PluginPackages &restored, const QString &key)
{
    QVERIFY(restored.setStylePluginEnabled(owner, false));
    QVERIFY(restored.removePackage(key));
    QVERIFY(!RouteProvider::supportsProfile(routingId));
    QVERIFY(!map.search()->poiQuery(changedFilterId));
    QVERIFY(restored.quickActions().isEmpty());
    const auto filtersAfterRemoval = map.search()->categories();
    QVERIFY(std::any_of(filtersAfterRemoval.cbegin(), filtersAfterRemoval.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("title")).toString() == QStringLiteral("Personal shops");
    }));
    // Reinstalling the original package reuses the disabled profile and its settings.
    QVERIFY(restored.importPackage(QUrl::fromLocalFile(file)));
    QVERIFY(restored.setStylePluginEnabled(owner, true));
    QVERIFY(hasFilter(*map.search()));
    QVERIFY(!map.search()->poiQuery(changedFilterId));
    QCOMPARE(entries(profiles, profileId), 1);
    profiles.setActive(profileId);
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::KilometersMeters);
}
}

void PluginTest::activatesAndroidPluginProfiles()
{
    FrenchPluginTokens translator;
    QVERIFY(QCoreApplication::installTranslator(&translator));
    const auto removeTranslator = qScopeGuard([&] { QCoreApplication::removeTranslator(&translator); });
    WinterPackage winter;
    QVERIFY(winter.directory.isValid());
    winter.writeOriginal();
    if (QTest::currentTestFailed())
        return;
    winter.activateInWindow();
    if (QTest::currentTestFailed())
        return;
    winter.verifyDamagedRestore();
    if (QTest::currentTestFailed())
        return;

    const auto &profileId = winter.profileId;
    const auto &routingId = winter.routingId;
    const auto &owner = winter.owner;
    MapView map;
    map.search()->setSettings(winter.settings);
    ApplicationProfiles profiles(winter.settings);
    PluginPackages restored(winter.storage);
    restored.restoreEnabledStyles(map, winter.settings, nullptr, &profiles);
    QVERIFY2(restored.error().isEmpty(), qPrintable(restored.error()));
    QCOMPARE(winter.entries(profiles, profileId), 1);
    QCOMPARE(profiles.active(), profileId);
    QCOMPARE(profiles.routingProfile(), routingId);
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::KilometersMeters);
    MeasureRoute measurement;
    measurement.setApplicationProfiles(&profiles);
    measurement.setPluginPackages(&restored);
    measurement.setRoutingMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))});
    RoutePlanner planner;
    planner.setApplicationProfiles(&profiles);
    winter.verifyProfileRows(planner, measurement);
    if (QTest::currentTestFailed())
        return;

    const auto containsMeasurementProfile = [&measurement, &profileId] {
        const auto rows = measurement.routingProfiles();
        return std::any_of(rows.cbegin(), rows.cend(), [&profileId](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("id")).toString() == profileId;
        });
    };
    QVERIFY(containsMeasurementProfile());
    QCOMPARE(profiles.routingProfileFor(profileId), routingId);
    QVERIFY(measurement.append(QPointF(24.159547, 56.92607)));
    QVERIFY(measurement.append(QPointF(24.164, 56.925)));
    QVERIFY(measurement.append(QPointF(24.169659, 56.923128)));
    const auto originalPoints = measurement.points();
    QVERIFY(measurement.previewApproximation(profileId, 100));
    QTRY_VERIFY_WITH_TIMEOUT(!measurement.approximating(), 30000);
    QVERIFY2(measurement.approximationPreview(), qPrintable(measurement.approximationError()));
    // Replacing a router under the same ID invalidates a completed preview.
    RouteProvider::setPluginRouters(owner, {{QStringLiteral("winter.xml"), winter.router}});
    QVERIFY(!measurement.applyApproximation());
    QCOMPARE(measurement.points(), originalPoints);
    QVERIFY(measurement.previewApproximation(profileId, 100));
    RouteProvider::setPluginRouters(owner, {{QStringLiteral("winter.xml"), winter.router}});
    QTRY_VERIFY_WITH_TIMEOUT(!measurement.approximating(), 30000);
    QVERIFY(!measurement.approximationPreview());
    QVERIFY(!measurement.applyApproximation());
    QCOMPARE(measurement.points(), originalPoints);
    QVERIFY(measurement.previewApproximation(profileId, 100));
    // Removing the package while the worker is in flight must reject its result.
    QVERIFY(restored.setStylePluginEnabled(owner, false));
    QTRY_VERIFY_WITH_TIMEOUT(!measurement.approximating(), 30000);
    QVERIFY(!measurement.approximationPreview());
    QVERIFY(!measurement.applyApproximation());
    QVERIFY(!containsMeasurementProfile());
    QCOMPARE(measurement.points(), originalPoints);
    QVERIFY(!measurement.previewApproximation(profileId, 100));
    QVERIFY(restored.setStylePluginEnabled(owner, true));
    QVERIFY(containsMeasurementProfile());
    QVERIFY(measurement.previewApproximation(profileId, 100));
    QTRY_VERIFY_WITH_TIMEOUT(!measurement.approximating(), 30000);
    QVERIFY2(measurement.approximationPreview(), qPrintable(measurement.approximationError()));
    QVERIFY(measurement.applyApproximation());
    const auto savedMeasurement = measurement.toGpx();
    QVERIFY(savedMeasurement);
    QVERIFY(!savedMeasurement->routes.isEmpty());
    QCOMPARE(savedMeasurement->routes.first()->points.first()->getValues().value(QStringLiteral("profile")).toString(),
             profileId);
    winter.verifyFilterOwnership(map, profiles, restored);
    if (QTest::currentTestFailed())
        return;
    winter.replacePackage(map, profiles, restored);
}
