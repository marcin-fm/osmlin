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

void PluginTest::skiPluginProfileLifecycle()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings, &profiles);
    MapView map;
    MapSession session(map, settings, &profiles);
    const auto id = QStringLiteral("skimaps.plugin");
    const auto skiAvailable = [&] {
        for (const auto &entry : profiles.profiles()) {
            const auto profile = entry.toMap();
            if (profile.value("id").toString() == QLatin1String("ski"))
                return profile.value("available").toBool();
        }
        return false;
    };
    QVERIFY(!plugins.activeIds().contains(id));
    QVERIFY(!skiAvailable());
    QVERIFY(plugins.setEnabled(id, true));
    QVERIFY(skiAvailable());
    profiles.setActive(QStringLiteral("ski"));
    QCOMPARE(profiles.routingProfile(), QStringLiteral("ski"));
    QCOMPARE(map.mapStyle(), QStringLiteral("skimap"));
    QVERIFY(map.setMapAppearance(QStringLiteral("default"), 100, 100));
    QVERIFY(plugins.setEnabled(id, false));
    QVERIFY(!skiAvailable());
    QVERIFY(profiles.active() != QLatin1String("ski"));
    QVERIFY(profiles.setAvailable(QStringLiteral("ski"), true));
    QVERIFY(plugins.setEnabled(id, true));
    profiles.setActive(QStringLiteral("ski"));
    QCOMPARE(map.mapStyle(), QStringLiteral("default"));
    settings.setValue(QStringLiteral("map/appearance/ski/style"), QStringLiteral("missing-style"));
    profiles.setActive(QStringLiteral("default"));
    profiles.setActive(QStringLiteral("ski"));
    QCOMPARE(map.mapStyle(), QStringLiteral("skimap"));
    QVERIFY(plugins.setEnabled(id, false));
    QVERIFY(skiAvailable());
}

void PluginTest::nauticalPluginProfileLifecycle()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto id = QStringLiteral("nauticalPlugin.plugin");
    const auto boat = QStringLiteral("boat");
    settings.setValue(QStringLiteral("plugins/nauticalPlugin.plugin/enabled"), true);
    {
        ApplicationProfiles profiles(settings);
        BundledPlugins plugins(settings, &profiles);
        QVERIFY(plugins.activeIds().contains(id));
        profiles.setActive(boat);
        QCOMPARE(profiles.routingProfile(), boat);
    }
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings, &profiles);
    MapView map;
    MapSession session(map, settings, &profiles);
    profiles.setActive(boat);
    QCOMPARE(profiles.routingProfile(), boat);
    QCOMPARE(map.mapStyle(), QStringLiteral("nautical"));
    QVERIFY(map.setRenderAttribute(QStringLiteral("depthContours"), QStringLiteral("true")));
    QVERIFY(map.setRenderAttribute(QStringLiteral("depthContourWidth"), QStringLiteral("thick")));
    QVERIFY(!map.setRenderAttribute(QStringLiteral("depthContourWidth"), QStringLiteral("invalid")));
    QVERIFY(plugins.setEnabled(id, false));
    profiles.setActive(boat);
    QVERIFY(profiles.active() != boat);

    QVERIFY(profiles.setAvailable(boat, true));
    QVERIFY(plugins.setEnabled(id, true));
    QVERIFY(plugins.setEnabled(id, false));
    profiles.setActive(boat);
    QCOMPARE(profiles.active(), boat);
    QCOMPARE(map.mapStyle(), QStringLiteral("nautical"));
    QCOMPARE(map.renderAttributes().value(QStringLiteral("depthContours")).toString(), QStringLiteral("true"));
    QCOMPARE(map.renderAttributes().value(QStringLiteral("depthContourWidth")).toString(), QStringLiteral("thick"));
    MapView reopened;
    MapSession reopenedSession(reopened, settings, &profiles);
    QCOMPARE(reopened.mapStyle(), QStringLiteral("nautical"));
    QCOMPARE(reopened.renderAttributes().value(QStringLiteral("depthContourWidth")).toString(), QStringLiteral("thick"));

    const auto ais = QStringLiteral("osmand.aistracker");
    const auto available = [&profiles, &boat] {
        for (const auto &entry : profiles.profiles()) {
            const auto profile = entry.toMap();
            if (profile.value(QStringLiteral("id")).toString() == boat)
                return profile.value(QStringLiteral("available")).toBool();
        }
        return false;
    };
    // Both enable orders must retain the shared profile until the final owner leaves.
    for (const auto &first : {id, ais}) {
        const auto second = first == id ? ais : id;
        QVERIFY(profiles.setAvailable(boat, false));
        QVERIFY(plugins.setEnabled(first, true));
        QVERIFY(plugins.setEnabled(second, true));
        QVERIFY(plugins.setEnabled(first, false));
        QVERIFY(available());
        QVERIFY(plugins.setEnabled(second, false));
        QVERIFY(!available());
        QVERIFY(plugins.setEnabled(first, true));
        QVERIFY(plugins.setEnabled(second, true));
        QVERIFY(plugins.setEnabled(second, false));
        QVERIFY(available());
        QVERIFY(plugins.setEnabled(first, false));
        QVERIFY(!available());
    }

    // Transfer ownership across a restart, retaining an active profile.
    {
        const QTemporaryDir restartDirectory;
        QVERIFY(restartDirectory.isValid());
        QSettings restartSettings(restartDirectory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        {
            ApplicationProfiles initialProfiles(restartSettings);
            BundledPlugins initialPlugins(restartSettings, &initialProfiles);
            QVERIFY(initialPlugins.setEnabled(ais, true));
            QVERIFY(initialPlugins.setEnabled(id, true));
            QVERIFY(initialPlugins.setEnabled(ais, false));
            initialProfiles.setRememberLast(true);
            initialProfiles.setActive(boat);
            QCOMPARE(initialProfiles.active(), boat);
        }
        ApplicationProfiles restartedProfiles(restartSettings);
        BundledPlugins restartedPlugins(restartSettings, &restartedProfiles);
        QCOMPARE(restartedProfiles.active(), boat);
        QVERIFY(restartedPlugins.setEnabled(id, false));
        QVERIFY(restartedProfiles.active() != boat);
    }

    // A profile already available, or explicitly toggled by the user, is not owned.
    QVERIFY(profiles.setAvailable(boat, true));
    QVERIFY(plugins.setEnabled(ais, true));
    QVERIFY(plugins.setEnabled(id, true));
    QVERIFY(plugins.setEnabled(ais, false));
    QVERIFY(plugins.setEnabled(id, false));
    QVERIFY(available());
    QVERIFY(profiles.setAvailable(boat, false));
    QVERIFY(plugins.setEnabled(ais, true));
    QVERIFY(profiles.setAvailable(boat, false));
    QVERIFY(profiles.setAvailable(boat, true));
    QVERIFY(plugins.setEnabled(ais, false));
    QVERIFY(available());
}

void PluginTest::migratesBoatAvailability_data()
{
    QTest::addColumn<bool>("owned");
    QTest::newRow("manual") << false;
    QTest::newRow("plugin") << true;
}

void PluginTest::migratesBoatAvailability()
{
    QFETCH(bool, owned);
    const auto id = QStringLiteral("nauticalPlugin.plugin");
    const auto ais = QStringLiteral("osmand.aistracker");
    const auto boat = QStringLiteral("boat");
    const QTemporaryDir migrationDirectory;
    QVERIFY(migrationDirectory.isValid());
    QSettings migrationSettings(migrationDirectory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    migrationSettings.setValue(QStringLiteral("plugins/nauticalPlugin.plugin/enabled"), true);
    migrationSettings.setValue(QStringLiteral("plugins/nauticalPlugin.plugin/activatedProfile"), owned);
    migrationSettings.setValue(QStringLiteral("plugins/osmand.aistracker/enabled"), true);
    migrationSettings.setValue(QStringLiteral("profiles/available"), QStringList{QStringLiteral("default"), boat});
    ApplicationProfiles migratedProfiles(migrationSettings);
    BundledPlugins migratedPlugins(migrationSettings, &migratedProfiles);
    QVERIFY(migratedPlugins.setEnabled(id, false));
    migratedProfiles.setActive(boat);
    QCOMPARE(migratedProfiles.active(), boat);
    QVERIFY(migratedPlugins.setEnabled(ais, false));
    migratedProfiles.setActive(QStringLiteral("default"));
    migratedProfiles.setActive(boat);
    QCOMPARE(migratedProfiles.active() == boat, !owned);
}

void PluginTest::duplicateRoutingProfilesUseFirstRouter()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto id = QStringLiteral("winter_bike");
    const auto name = QStringLiteral("Winter bike");
    const auto router = QStringLiteral("bicycle");
    const QVariantMap enabled{{QStringLiteral("id"), id}, {QStringLiteral("label"), name},
                              {QStringLiteral("routingProfile"), router}, {QStringLiteral("pluginEnabled"), true}};
    auto disabled = enabled;
    disabled.insert(QStringLiteral("label"), QStringLiteral("Disabled"));
    disabled.insert(QStringLiteral("pluginEnabled"), false);
    settings.setValue(QStringLiteral("profiles/available"), QStringList{id});

    for (const bool enabledFirst : {true, false}) {
        settings.setValue(QStringLiteral("profiles/custom"), enabledFirst
                              ? QVariantList{enabled, disabled} : QVariantList{disabled, enabled});
        ApplicationProfiles profiles(settings);
        RoutePlanner planner;
        planner.setApplicationProfiles(&profiles);
        MeasureRoute measurement;
        measurement.setApplicationProfiles(&profiles);

        const auto routes = planner.applicationRoutingProfiles();
        const auto measures = measurement.routingProfiles();
        if (!enabledFirst) {
            QVERIFY(routes.isEmpty());
            QVERIFY(measures.isEmpty());
            continue;
        }
        QCOMPARE(routes, (QVariantList{QVariantMap{{QStringLiteral("id"), id}, {QStringLiteral("name"), name},
                                                   {QStringLiteral("routingProfile"), router}}}));
        QCOMPARE(measures, (QVariantList{QVariantMap{{QStringLiteral("id"), id}, {QStringLiteral("name"), name},
                                                     {QStringLiteral("offlineRouter"), true}}}));
    }
}

void PluginTest::isolatesPluginRoutersByOwner()
{
    const auto firstOwner = QStringLiteral("example.router_owner_first");
    const auto secondOwner = QStringLiteral("example.router_owner_second");
    const auto fileName = QStringLiteral("shared.xml");
    const auto firstId = QStringLiteral("plugin:example.router_owner_first/shared.xml/bicycle");
    const auto secondId = QStringLiteral("plugin:example.router_owner_second/shared.xml/bicycle");
    const auto firstRouter = QByteArrayLiteral(
        "<osmand_routing_config defaultProfile=\"bicycle\">"
        "<routingProfile name=\"bicycle\" baseProfile=\"bicycle\">"
        "<parameter id=\"first_owner_parameter\" name=\"First owner\" type=\"boolean\" default=\"true\"/>"
        "</routingProfile></osmand_routing_config>");
    const auto secondRouter = QByteArrayLiteral(
        "<osmand_routing_config defaultProfile=\"bicycle\">"
        "<routingProfile name=\"bicycle\" baseProfile=\"bicycle\">"
        "<parameter id=\"second_owner_parameter\" name=\"Second owner\" type=\"boolean\" default=\"false\"/>"
        "</routingProfile></osmand_routing_config>");
    const auto clearRouters = qScopeGuard([&] {
        RouteProvider::setPluginRouters(firstOwner, {});
        RouteProvider::setPluginRouters(secondOwner, {});
    });

    RouteProvider::setPluginRouters(firstOwner, {{fileName, firstRouter}});
    RouteProvider::setPluginRouters(secondOwner, {{fileName, secondRouter}});
    QCOMPARE(RouteProvider::pluginRouterId(firstOwner, QStringLiteral("shared.xml/bicycle")), firstId);
    QCOMPARE(RouteProvider::pluginRouterId(secondOwner, QStringLiteral("shared.xml/bicycle")), secondId);
    const auto firstParameters = RouteProvider::availableParameters(firstId);
    const auto secondParameters = RouteProvider::availableParameters(secondId);
    QCOMPARE(firstParameters.size(), 1);
    QCOMPARE(firstParameters.first().id, QStringLiteral("first_owner_parameter"));
    QCOMPARE(secondParameters.size(), 1);
    QCOMPARE(secondParameters.first().id, QStringLiteral("second_owner_parameter"));

    RouteProvider::setPluginRouters(firstOwner, {});
    QVERIFY(RouteProvider::pluginRouterId(firstOwner, QStringLiteral("shared.xml/bicycle")).isEmpty());
    QVERIFY(!RouteProvider::supportsProfile(firstId));
    QCOMPARE(RouteProvider::pluginRouterId(secondOwner, QStringLiteral("shared.xml/bicycle")), secondId);
    const auto survivingParameters = RouteProvider::availableParameters(secondId);
    QCOMPARE(survivingParameters.size(), 1);
    QCOMPARE(survivingParameters.first().id, QStringLiteral("second_owner_parameter"));
}

void PluginTest::readsAndroidOpeningHoursWithTranslator()
{
    FrenchPluginTokens translator;
    QVERIFY(QCoreApplication::installTranslator(&translator));
    const auto removeTranslator = qScopeGuard([&] { QCoreApplication::removeTranslator(&translator); });
    // Android serializes acceptedTypes as a JSON string and combines the
    // opening-hours tokens with ordinary name words in filterByName.
    {
        const QLocale previousLocale;
        const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
        QLocale::setDefault(QLocale::c());
        const auto parsed = MapSearch::readPluginFilters(QStringLiteral("example.filters"),
            QJsonArray{QJsonObject{{QStringLiteral("filterId"), QStringLiteral("shops")},
                                   {QStringLiteral("name"), QStringLiteral("Open shops")},
                                   {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                                   {QStringLiteral("filterByName"), QStringLiteral("coffee OPEN_NOW open_24/7")}}});
        QVERIFY(parsed);
        QCOMPARE(parsed->size(), 1);
        QVERIFY(parsed->contains(QStringLiteral("plugin:example.filters/shops")));
        const auto filter = parsed->value(QStringLiteral("plugin:example.filters/shops"));
        QCOMPARE(filter.name, QStringLiteral("coffee"));
        QVERIFY(filter.conditions.openNow);
        QVERIFY(filter.conditions.openAlways);
    }
}
