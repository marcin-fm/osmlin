#include <OsmAndCore/Map/MapPresentationEnvironment.h>
#include <OsmAndCore/Map/MapStylesCollection.h>
#include <OsmAndCore/Map/ResolvedMapStyle.h>

#include "mapview/map/MapScenariosTest.h"
#include "MapChromeTest.h"

#include "plugins/BundledPlugins.h"
#include "settings/ApplicationProfiles.h"
#include "map/MapRenderAttributes.h"
#include "map/MapSession.h"
#include "map/MapStyles.h"
#include "map/MapView.h"
#include "MapComboTouch.h"
#include "mapview/TestSupport.h"

#include <QFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace MapViewTestSupport;

void MapChromeTest::normalizesTransportOptions()
{
    const auto detail = QStringLiteral("moreDetailed");
    const auto yes = QStringLiteral("true");
    const auto no = QStringLiteral("false");
    const auto bus = QStringLiteral("busLines");
    const auto stops = QStringLiteral("transportStops");
    QCOMPARE(MapRenderAttributes::baseSettings({detail, stops}, false, 12),
             (QHash<QString, QString>{{QStringLiteral("nightMode"), no},
                                      {QStringLiteral("contourLines"), QStringLiteral("12")},
                                      {detail, yes}}));
    QCOMPARE(MapRenderAttributes::baseSettings({stops}, true, 0),
             (QHash<QString, QString>{{QStringLiteral("nightMode"), yes},
                                      {QStringLiteral("contourLines"), QStringLiteral("disabled")}}));
    auto options = MapRenderAttributes::normalizeOptions(
        {bus, detail, QStringLiteral("nightMode"), bus, stops, QStringLiteral("contourLines")});
    QCOMPARE(options, QStringList({bus, detail, stops}));
    QVariantMap overrides{{bus, yes}, {detail, no}};
    QCOMPARE(MapRenderAttributes::merged(options, overrides),
             (QVariantMap{{bus, yes}, {detail, no}, {stops, yes}}));
    MapRenderAttributes::suppressTransport(options, overrides,
        {QVariantMap{{QStringLiteral("id"), bus}},
         QVariantMap{{QStringLiteral("id"), QStringLiteral("tramLines")}}});
    QCOMPARE(options, QStringList({detail}));
    QCOMPARE(overrides, (QVariantMap{{bus, no}, {detail, no}, {QStringLiteral("tramLines"), no}}));
    QCOMPARE(MapRenderAttributes::merged(options, overrides), overrides);
}

void MapScenariosTest::configuresRenderAttributes()
{
    const auto collection = MapStyles::bundled();
    const auto style = collection->getResolvedStyleByName(QStringLiteral("default"));
    QVERIFY(style);
    const auto detail = QStringLiteral("moreDetailed");
    const auto hide = QStringLiteral("hideBuildings");
    const auto street = QStringLiteral("streetLighting");
    const auto night = QStringLiteral("streetLightingNight");
    const auto road = QStringLiteral("roadStyle");
    const auto roadValue = QStringLiteral("highContrastRoads");
    const auto yes = QStringLiteral("true");
    const auto no = QStringLiteral("false");
    const auto row = [&](const QString &group, const QString &id) {
        for (const auto &item : MapRenderAttributes::choices(*style, group)) {
            const auto map = item.toMap();
            if (map.value(QStringLiteral("id")).toString() == id)
                return map;
        }
        return QVariantMap();
    };
    QVERIFY(row(QStringLiteral("details"), detail).value(QStringLiteral("boolean")).toBool());
    QVERIFY(row(QStringLiteral("details"), street).value(QStringLiteral("nightOption")).toBool());
    QVERIFY(row(QStringLiteral("details"), night).isEmpty());
    QVERIFY(row(QStringLiteral("hide"), hide).value(QStringLiteral("boolean")).toBool());
    QVERIFY(row(QStringLiteral("other"), road).value(QStringLiteral("values")).toStringList().contains(roadValue));
    QVERIFY(row(QStringLiteral("other"), QStringLiteral("alpineHiking")).isEmpty());
    QVERIFY(row(QStringLiteral("other"), QStringLiteral("contourLines")).isEmpty());
    const auto depth = QStringLiteral("depth");
    const auto depthContours = QStringLiteral("depthContours");
    const auto depthWidth = QStringLiteral("depthContourWidth");
    const auto depthColor = QStringLiteral("depthContourColorScheme");
    QVERIFY(row(depth, depthContours).value(QStringLiteral("boolean")).toBool());
    QVERIFY(row(depth, depthWidth).value(QStringLiteral("values")).toStringList().contains(QStringLiteral("thick")));
    QVERIFY(row(depth, depthColor).value(QStringLiteral("values")).toStringList().contains(QStringLiteral("red")));
    QVERIFY(row(QStringLiteral("details"), depthContours).isEmpty());

    QVariantMap preferences;
    QVERIFY(!MapRenderAttributes::setValue(preferences, *style, night, yes));
    QVERIFY(!MapRenderAttributes::setValue(preferences, *style, road, QStringLiteral("invalid")));
    QVERIFY(!MapRenderAttributes::setValue(preferences, *style, detail, QStringLiteral("1")));
    QVERIFY(MapRenderAttributes::setValue(preferences, *style, detail, no));
    QVERIFY(MapRenderAttributes::setValue(preferences, *style, hide, yes));
    QVERIFY(MapRenderAttributes::setValue(preferences, *style, road, roadValue));
    QVERIFY(MapRenderAttributes::setValue(preferences, *style, street, yes));
    QVERIFY(MapRenderAttributes::setValue(preferences, *style, night, yes));
    preferences.insert(QStringLiteral("contourLines"), QStringLiteral("13"));
    preferences.insert(QStringLiteral("unknown"), yes);
    QHash<QString, QString> values{{detail, yes}};
    MapRenderAttributes::apply(values, *style, preferences);
    QCOMPARE(values.value(detail), no);
    QCOMPARE(values.value(hide), yes);
    QCOMPARE(values.value(road), roadValue);
    QCOMPARE(values.value(night), yes);
    QVERIFY(!values.contains(QStringLiteral("contourLines")));
    QVERIFY(!values.contains(QStringLiteral("unknown")));

    OsmAnd::MapPresentationEnvironment environment(style);
    environment.setSettings(values);
    const auto parsed = environment.getSettings();
    const auto actualRoad = parsed.constFind(style->getValueDefinitionIdByName(road));
    QVERIFY(actualRoad != parsed.cend());
    QCOMPARE(style->getStringById(actualRoad->asSimple.asUInt), roadValue);
    QVERIFY(MapRenderAttributes::setValue(preferences, *style, road, {}));
    QVERIFY(MapRenderAttributes::setValue(preferences, *style, street, no));
    QVERIFY(!preferences.contains(road));
    QVERIFY(!preferences.contains(night));

    OsmAnd::MapStylesCollection custom;
    QVERIFY(custom.addStyleFromByteArray(R"(
        <renderingStyle name="Custom" version="1">
            <renderingProperty attr="cycleSigns" type="boolean" category="details"/>
            <renderingProperty attr="surface" type="string" possibleValues="paved,unpaved"/>
            <renderingProperty attr="internal" type="boolean" category="ui_hidden"/>
            <renderingProperty attr="busLines" type="boolean" category="transport"/>
            <renderingProperty attr="transportStops" type="boolean" category="transport"/>
            <renderingProperty attr="transportStyle" type="string" category="transport" possibleValues="a,b"/>
        </renderingStyle>
    )", QStringLiteral("custom.render.xml")));
    const auto customStyle = custom.getResolvedStyleByName(QStringLiteral("custom"));
    QVERIFY(customStyle);
    const auto surface = QStringLiteral("surface");
    QCOMPARE(MapRenderAttributes::choices(*customStyle, QStringLiteral("details")).size(), 1);
    QCOMPARE(MapRenderAttributes::choices(*customStyle, QStringLiteral("other")).size(), 1);
    const auto transport = MapRenderAttributes::choices(*customStyle, QStringLiteral("transport"));
    QCOMPARE(transport.size(), 1);
    QCOMPARE(transport.first().toMap().value(QStringLiteral("id")).toString(), QStringLiteral("busLines"));
    QVERIFY(!MapRenderAttributes::setValue(preferences, *customStyle, QStringLiteral("internal"), yes));
    QVERIFY(!MapRenderAttributes::setValue(preferences, *customStyle, QStringLiteral("transportStops"), yes));
    QVERIFY(!MapRenderAttributes::setValue(preferences, *customStyle, QStringLiteral("transportStyle"), QStringLiteral("a")));
    QVERIFY(!MapRenderAttributes::setValue(preferences, *customStyle, QStringLiteral("busLines"), QStringLiteral("invalid")));
    QVERIFY(MapRenderAttributes::setValue(preferences, *customStyle, QStringLiteral("busLines"), yes));
    QVERIFY(MapRenderAttributes::setValue(preferences, *customStyle, surface, QStringLiteral("unpaved")));
    values.clear();
    MapRenderAttributes::apply(values, *customStyle, preferences);
    QCOMPARE(values.size(), 2);
    QCOMPARE(values.value(surface), QStringLiteral("unpaved"));
    QCOMPARE(values.value(QStringLiteral("busLines")), yes);
}

void MapChromeTest::restoresTransportOverridesByProfile()
{
    const auto collection = MapStyles::bundled();
    const auto style = collection->getResolvedStyleByName(QStringLiteral("default"));
    QVERIFY(style);
    const auto yes = QStringLiteral("true");
    const auto no = QStringLiteral("false");
    // Transport overrides follow the same profile and restart path as map details.
    const auto choices = MapRenderAttributes::choices(*style, QStringLiteral("transport"));
    QVERIFY(!choices.isEmpty());
    const auto id = choices.first().toMap().value(QStringLiteral("id")).toString();
    QVERIFY(!id.isEmpty());
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings stored(directory.filePath(QStringLiteral("transport.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(stored);
    {
        MapView map;
        MapSession session(map, stored, &profiles);
        QVERIFY(map.setRenderAttribute(id, yes));
        profiles.setActive(QStringLiteral("pedestrian"));
        QVERIFY(!map.renderAttributeOverrides().contains(id));
        QVERIFY(map.setRenderAttribute(id, no));
        profiles.setActive(QStringLiteral("default"));
        QCOMPARE(map.renderAttributeOverrides().value(id).toString(), yes);
    }
    MapView reopened;
    MapSession session(reopened, stored, &profiles);
    QCOMPARE(reopened.renderAttributeOverrides().value(id).toString(), yes);
    profiles.setActive(QStringLiteral("pedestrian"));
    QCOMPARE(reopened.renderAttributeOverrides().value(id).toString(), no);
}

void MapScenariosTest::showsDepthContoursWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    BundledPlugins plugins(settings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({
        {QStringLiteral("width"), 390},
        {QStringLiteral("height"), 720},
        {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
    });
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    QVERIFY(!map->hasDepthMaps());

    auto *configure = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(configure && QMetaObject::invokeMethod(configure, "trigger"));
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("mapConfigurationList"));
    auto *list = item("mapConfigurationList");
    const auto depthIndex = [list] {
        const auto entries = list->property("model").toList();
        for (int i = 0; i < entries.size(); ++i) {
            if (entries.at(i).toMap().value(QStringLiteral("attributeGroup")) == QStringLiteral("depth"))
                return i;
        }
        return -1;
    };
    QCOMPARE(depthIndex(), -1);
    QVERIFY(plugins.setEnabled(QStringLiteral("nauticalPlugin.plugin"), true));
    QTRY_VERIFY(depthIndex() >= 0);
    QVERIFY(QMetaObject::invokeMethod(list, "positionViewAtIndex",
        Q_ARG(int, depthIndex()), Q_ARG(int, 2))); // ListView.Center
    window->grabWindow();
    auto *touch = QTest::createTouchDevice();
    const auto tap = MapComboTouch::makeTap(window, touch);
    QTRY_VERIFY(item("showDepthContours") && !item("showDepthContours")->property("checked").toBool());
    QVERIFY(tap(QStringLiteral("showDepthContours")));
    QTRY_COMPARE(map->renderAttributes().value(QStringLiteral("depthContours")).toString(), QStringLiteral("true"));
    QVERIFY(tap(QStringLiteral("mapAttributes-depth")));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("mapRenderAttributesDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("depthContours") && item("depthContours")->isVisible());
    QTRY_VERIFY(item("mapAttribute-depthContourWidth") && item("mapAttribute-depthContourWidth")->isVisible());
    // Let Qt Quick lay out and render the newly opened popup before sending touch input.
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(tap(QStringLiteral("depthContours")));
    QTRY_COMPARE(map->renderAttributes().value(QStringLiteral("depthContours")).toString(), QStringLiteral("false"));
    QTRY_VERIFY(item("mapAttribute-depthContourWidth") && !item("mapAttribute-depthContourWidth")->isVisible());
    QVERIFY(tap(QStringLiteral("depthContours")));
    QTRY_COMPARE(map->renderAttributes().value(QStringLiteral("depthContours")).toString(), QStringLiteral("true"));
    QTRY_VERIFY(item("mapAttribute-depthContourWidth")->isVisible());
    QVERIFY(!map->setRenderAttribute(QStringLiteral("depthContourWidth"), QStringLiteral("invalid")));
    QVERIFY(map->setRenderAttribute(QStringLiteral("depthContourWidth"), QStringLiteral("thick")));
    QCOMPARE(item("mapAttribute-depthContourWidth")->property("currentText").toString(), QStringLiteral("thick"));
    saveScreenshot(window, QStringLiteral("phone-depth-contours.png"));
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    window->grabWindow();
    QVERIFY(tap(QStringLiteral("mapAttributes-depth")));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QTRY_VERIFY(item("mapAttribute-depthContourWidth") && item("mapAttribute-depthContourWidth")->isVisible());
    QCOMPARE(item("mapAttribute-depthContourWidth")->property("currentText").toString(), QStringLiteral("thick"));
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());

    // The enabled value is an explicit override, not a style default.
    QCOMPARE(map->renderAttributeOverrides().value(QStringLiteral("depthContours")).toString(), QStringLiteral("true"));

    // Keep the depth group populated while replacing its boolean switch.
    // The built-in nautical add-on may supply other depth settings.
    const auto customPath = directory.filePath(QStringLiteral("CustomDepth.render.xml"));
    QFile custom(customPath);
    QVERIFY(custom.open(QIODevice::WriteOnly));
    QVERIFY(custom.write(R"(<renderingStyle name="CustomDepth" version="1">
        <renderingProperty attr="depthContours" type="string" possibleValues="hidden,shown"/>
        <renderingProperty attr="depthContourWidth" type="string" possibleValues="thin,thick"/>
    </renderingStyle>)") > 0);
    custom.close();
    map->setMapStyleDirectory(directory.filePath(QStringLiteral("styles")));
    QCOMPARE(map->importMapStyle(QUrl::fromLocalFile(customPath)), QStringLiteral("customdepth"));
    QVERIFY(map->setMapAppearance(QStringLiteral("customdepth"), 100, 100));
    const auto depthParameter = [map] {
        const auto attributes = map->renderAttributeGroups().value(QStringLiteral("depth")).toList();
        for (const auto &attribute : attributes) {
            const auto parameter = attribute.toMap();
            if (parameter.value(QStringLiteral("id")) == QStringLiteral("depthContours"))
                return parameter;
        }
        return QVariantMap{};
    };
    QTRY_COMPARE(depthParameter().value(QStringLiteral("values")).toStringList(),
                 QStringList({QStringLiteral("hidden"), QStringLiteral("shown")}));
    QVERIFY(!depthParameter().value(QStringLiteral("boolean")).toBool());
    QTRY_COMPARE(depthIndex(), -1);
    QVERIFY(map->setMapAppearance(QStringLiteral("default"), 100, 100));
    QTRY_VERIFY(depthIndex() >= 0);
    QCOMPARE(map->renderAttributeOverrides().value(QStringLiteral("depthContours")).toString(), QStringLiteral("true"));
    QCOMPARE(map->renderAttributes().value(QStringLiteral("depthContours")).toString(), QStringLiteral("true"));
    QCOMPARE(map->renderAttributes().value(QStringLiteral("depthContourWidth")).toString(), QStringLiteral("thick"));
    QVERIFY(plugins.setEnabled(QStringLiteral("nauticalPlugin.plugin"), false));
    QTRY_COMPARE(depthIndex(), -1);
    QVERIFY(plugins.setEnabled(QStringLiteral("nauticalPlugin.plugin"), true));
    QTRY_VERIFY(depthIndex() >= 0);
}
