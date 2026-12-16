#include <OsmAndCore/Map/MapPresentationEnvironment.h>
#include <OsmAndCore/Map/MapStylesCollection.h>
#include <OsmAndCore/Map/ResolvedMapStyle.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"

#include "settings/ApplicationProfiles.h"
#include "map/MapSession.h"
#include "map/MapView.h"
#include "routing/RouteLayers.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>

using namespace MapViewTestSupport;

void MapViewTest::configuresRouteLayers()
{
    const auto collection = MapStyles::bundled();
    const auto regular = collection->getResolvedStyleByName(QStringLiteral("default"));
    const auto winter = collection->getResolvedStyleByName(QStringLiteral("skimap"));
    QVERIFY(regular);
    QVERIFY(winter);
    const auto cycle = QStringLiteral("showCycleRoutes");
    const auto nodes = QStringLiteral("showCycleNodeNetworkRoutes");
    const auto mountain = QStringLiteral("showMtbRoutes");
    const auto classic = QStringLiteral("showMtbScale");
    const auto imba = QStringLiteral("showMtbScaleIMBATrails");
    const auto hiking = QStringLiteral("hikingRoutesOSMC");
    const auto hikingNodes = QStringLiteral("walkingRoutesOSMCNodes");
    const auto alpine = QStringLiteral("alpineHiking");
    const auto alpineScale = QStringLiteral("alpineHikingScaleScheme");
    const auto piste = QStringLiteral("pisteRoutes");
    const auto slopes = QStringLiteral("showSkiSlopes");
    const auto yes = QStringLiteral("true");
    const auto no = QStringLiteral("false");
    const auto classes = RouteLayers::classChoices(*regular);
    QVERIFY(!classes.isEmpty());
    const auto classId = classes.first().toMap().value(QStringLiteral("id")).toString();

    RouteLayers layers;
    QVERIFY(!layers.setEnabled(QStringLiteral("notAPreference"), true));
    QVERIFY(!layers.setOption(cycle, QStringLiteral("sometimes")));
    QVERIFY(layers.setEnabled(cycle, true));
    QVERIFY(layers.setOption(cycle, yes));
    QVERIFY(layers.setEnabled(mountain, true));
    QVERIFY(layers.setOption(mountain, imba));
    QVERIFY(layers.setEnabled(hiking, true));
    QVERIFY(layers.setOption(hiking, hikingNodes));
    QVERIFY(layers.setEnabled(alpine, true));
    QVERIFY(layers.setOption(alpine, QStringLiteral("caiScale")));
    QVERIFY(layers.setEnabled(piste, true));
    QVERIFY(!layers.setClassEnabled(QStringLiteral("unrelated"), false));
    QVERIFY(layers.setClassEnabled(classId, false));
    QVERIFY(RouteLayers::fromSettings(layers.settings()) == layers);

    QHash<QString, QString> settings;
    layers.addTo(settings, *regular);
    QCOMPARE(settings.value(classId), no);
    QCOMPARE(settings.value(cycle), yes);
    QCOMPARE(settings.value(nodes), yes);
    QCOMPARE(settings.value(mountain), yes);
    QCOMPARE(settings.value(classic), no);
    QCOMPARE(settings.value(imba), yes);
    QCOMPARE(settings.value(hiking), hikingNodes);
    QCOMPARE(settings.value(alpineScale), QStringLiteral("caiScale"));
    QVERIFY(!settings.contains(piste));
    QVERIFY(!settings.contains(slopes));
    OsmAnd::MapPresentationEnvironment environment(regular);
    environment.setSettings(settings);
    const auto parsed = environment.getSettings();
    const auto parsedHiking = parsed.constFind(regular->getValueDefinitionIdByName(hiking));
    QVERIFY(parsedHiking != parsed.cend());
    QCOMPARE(regular->getStringById(parsedHiking->asSimple.asUInt), hikingNodes);

    OsmAnd::MapStylesCollection limitedCollection;
    QVERIFY(limitedCollection.addStyleFromByteArray(R"(
        <renderingStyle name="Limited hiking" version="1">
            <renderingProperty attr="hikingRoutesOSMC" type="string" possibleValues="walkingRoutesScopeOSMC"/>
            <renderingProperty attr="showCycleRoutes" type="boolean"/>
        </renderingStyle>
    )", QStringLiteral("limited-hiking.render.xml")));
    const auto limited = limitedCollection.getResolvedStyleByName(QStringLiteral("limited-hiking"));
    QVERIFY(limited);
    settings.clear();
    layers.addTo(settings, *limited);
    QCOMPARE(settings.value(hiking), QStringLiteral("walkingRoutesScopeOSMC"));
    QCOMPARE(settings.value(cycle), yes);
    QVERIFY(!settings.contains(nodes));
    QCOMPARE(layers.settings().value(QStringLiteral("options")).toMap().value(hiking).toString(), hikingNodes);

    OsmAnd::MapStylesCollection noHikingOptionsCollection;
    QVERIFY(noHikingOptionsCollection.addStyleFromByteArray(R"(
        <renderingStyle name="Hiking without options" version="1">
            <renderingProperty attr="hikingRoutesOSMC" type="string" possibleValues="unrecognizedHikingOption"/>
        </renderingStyle>
    )", QStringLiteral("hiking-without-options.render.xml")));
    const auto noHikingOptions =
        noHikingOptionsCollection.getResolvedStyleByName(QStringLiteral("hiking-without-options"));
    QVERIFY(noHikingOptions);
    const auto hikingParameter = noHikingOptions->getParameter(hiking);
    QVERIFY(hikingParameter);
    QCOMPARE(hikingParameter->getDataType(), OsmAnd::MapStyleValueDataType::String);
    const auto unsupportedHiking = RouteLayers::choices(*noHikingOptions);
    const auto hikingChoice = std::find_if(unsupportedHiking.cbegin(), unsupportedHiking.cend(),
        [&hiking](const QVariant &choice) {
            return choice.toMap().value(QStringLiteral("id")).toString() == hiking;
        });
    QVERIFY(hikingChoice != unsupportedHiking.cend());
    QVERIFY(!hikingChoice->toMap().value(QStringLiteral("supported")).toBool());
    RouteLayers noHikingLayers;
    const auto noHikingSettings = noHikingLayers.settings();
    QVERIFY(!noHikingLayers.setEnabled(hiking, true, noHikingOptions.get()));
    QCOMPARE(noHikingLayers.settings(), noHikingSettings);

    QVERIFY(layers.setEnabled(cycle, false));
    QVERIFY(layers.setEnabled(mountain, false));
    QVERIFY(layers.setEnabled(hiking, false));
    settings.clear();
    layers.addTo(settings, *winter);
    QCOMPARE(settings.value(nodes), no);
    QCOMPARE(settings.value(imba), no);
    QVERIFY(!settings.contains(hiking));
    QCOMPARE(settings.value(piste), yes);
    QCOMPARE(settings.value(slopes), yes);
    const auto remembered = layers.settings();
    QCOMPARE(remembered.value(QStringLiteral("options")).toMap().value(hiking).toString(), hikingNodes);

    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings stored(directory.filePath(QStringLiteral("layers.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(stored);
    {
        MapView map;
        MapSession session(map, stored, &profiles);
        map.setShowPoiLabels(true);
        map.setRenderOption(QStringLiteral("transportStops"), true);
        map.setShowTransport(false);
        QVERIFY(map.renderOptions().contains(QStringLiteral("transportStops")));
        QVERIFY(map.setRouteLayerEnabled(hiking, true));
        QVERIFY(map.setRouteClassEnabled(classId, false));
        QVERIFY(!map.setRouteClassEnabled(QStringLiteral(".route.invalid"), false));

        QSignalSpy applied(&map, &MapView::routeLayerSettingsApplied);
        QSignalSpy changed(&map, &MapView::routeLayerSettingsChanged);
        QVERIFY(applied.isValid());
        QVERIFY(changed.isValid());
        const auto beforeOption = map.routeLayerSettings();
        QVERIFY(!map.setRouteLayerOption(hiking, QStringLiteral("invalidHikingOption")));
        QCOMPARE(map.routeLayerSettings(), beforeOption);
        QCOMPARE(applied.count(), 0);
        QCOMPARE(changed.count(), 0);
        QVERIFY(map.setRouteLayerOption(hiking, hikingNodes));
        QCOMPARE(applied.count(), 1);
        QCOMPARE(changed.count(), 1);
        QVERIFY(map.setRouteLayerOption(hiking, hikingNodes));
        QCOMPARE(applied.count(), 2);
        QCOMPARE(changed.count(), 1);
        applied.clear();
        changed.clear();
        const auto before = map.routeLayerSettings();
        QVERIFY(!map.setRouteLayerEnabled(piste, true));
        QCOMPARE(applied.count(), 0);
        QVERIFY(map.setRouteLayerEnabled(piste, false));
        QCOMPARE(applied.count(), 1);
        QVERIFY(map.setRouteLayerEnabled(hiking, true));
        QCOMPARE(applied.count(), 2);
        QCOMPARE(changed.count(), 0);
        QCOMPARE(map.routeLayerSettings(), before);

        profiles.setActive(QStringLiteral("pedestrian"));
        QVERIFY(map.routeLayerSettings().value(QStringLiteral("enabled")).toStringList().isEmpty());
        QVERIFY(map.setRouteLayerEnabled(cycle, true));
        QVERIFY(map.setRouteLayerOption(cycle, yes));
        QCOMPARE(map.routeLayerSettings().value(QStringLiteral("enabled")).toStringList(), QStringList{cycle});
        profiles.setActive(QStringLiteral("default"));
        QCOMPARE(map.routeLayerSettings().value(QStringLiteral("enabled")).toStringList(), QStringList{hiking});
        QVERIFY(map.setRouteLayerEnabled(hiking, false));
    }
    MapView reopened;
    {
        MapSession session(reopened, stored, &profiles);
        QVERIFY(reopened.showPoiLabels());
        QVERIFY(!reopened.showTransport());
        QVERIFY(reopened.renderOptions().contains(QStringLiteral("transportStops")));
        reopened.setShowTransport(true);
        QVERIFY(reopened.renderOptions().contains(QStringLiteral("transportStops")));
    }
    MapSession session(reopened, stored, &profiles);
    QVERIFY(reopened.routeLayerSettings().value(QStringLiteral("enabled")).toStringList().isEmpty());
    QVERIFY(reopened.setRouteLayerEnabled(hiking, true));
    QCOMPARE(reopened.routeLayerSettings().value(QStringLiteral("options")).toMap().value(hiking).toString(), hikingNodes);
    QCOMPARE(reopened.routeLayerSettings().value(QStringLiteral("classes")).toMap().value(classId).toBool(), false);
}

void MapViewTest::showsRouteLayersWithTouch()
{
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(hasMapDetail(mapImage(window)));

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const char *name) {
        QTRY_VERIFY2(item(name) && item(name)->isVisible() && item(name)->isEnabled(), name);
        revealControl(item(name));
        window->grabWindow();
        const auto point = sceneCenter(item(name));
        QVERIFY2(QRect(QPoint(), window->size()).contains(point), name);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    auto *configure = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(configure && QMetaObject::invokeMethod(configure, "trigger"));
    waitForLayers(window);
    QTRY_VERIFY(item("mapConfigurationList"));
    auto *list = item("mapConfigurationList");
    const auto entries = list->property("model").toList();
    int routeIndex = 0;
    while (routeIndex < entries.size()
        && !entries.at(routeIndex).toMap().value(QStringLiteral("routeLayers")).toBool())
        ++routeIndex;
    QVERIFY(routeIndex < entries.size());
    QVERIFY(QMetaObject::invokeMethod(list, "positionViewAtIndex",
        Q_ARG(int, routeIndex), Q_ARG(int, 2))); // ListView.Center
    window->grabWindow();
    tap("routeLayers");
    auto *dialog = window->findChild<QObject *>(QStringLiteral("routeLayersDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    const bool compact = dialog->property("compactLayout").toBool();
    tap("routeLayer-showCycleRoutes");
    QTRY_VERIFY(item("routeLayer-showCycleRoutes")->property("checked").toBool());
    if (compact)
        tap("routeLayerDetails-showCycleRoutes");
    const auto *cycleChoice = compact ? "routeLayerOption-showCycleRoutes-1" : "routeLayerNodes";
    tap(cycleChoice);
    QTRY_VERIFY(item(cycleChoice)->property("checked").toBool());
    if (compact)
        tap("routeLayerList");
    tap("routeLayer-showMtbRoutes");
    tap(compact ? "routeLayerDetails-showMtbRoutes" : "routeLayerOption-showMtbRoutes");
    tap("routeLayerOption-showMtbRoutes-1");
    QCOMPARE(map->routeLayerSettings().value(QStringLiteral("options")).toMap()
                 .value(QStringLiteral("showMtbRoutes")).toString(), QStringLiteral("showMtbScaleIMBATrails"));
    saveScreenshot(window, QStringLiteral("phone-route-layers.png"));
    if (compact)
        tap("routeLayerList");
    tap("routeLayer-showCycleRoutes");
    if (compact)
        tap("routeLayerDetails-showCycleRoutes");
    QTRY_VERIFY(!item(cycleChoice)->isVisible());
    tap("routeLayer-showCycleRoutes");
    QTRY_VERIFY(item(cycleChoice)->isVisible() && item(cycleChoice)->property("checked").toBool());
    if (compact) {
        tap("routeLayerList");
        tap("routeLayerDetails-pisteRoutes");
    }
    tap("switchToWinterRouteStyle");
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("skimap"));
    window->grabWindow();
    tap("routeLayer-pisteRoutes");
    QTRY_VERIFY(map->routeLayerSettings().value(QStringLiteral("enabled")).toStringList()
                    .contains(QStringLiteral("pisteRoutes")));
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    window->grabWindow();
    tap("routeLayers");
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("routeLayer-pisteRoutes") && item("routeLayer-pisteRoutes")->property("checked").toBool());
}
