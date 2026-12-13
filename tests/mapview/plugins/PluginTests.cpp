#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/Map/OnlineRasterMapLayerProvider.h>
#include <gdal_priv.h>
#include <ogr_spatialref.h>

#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "plugins/BundledPlugins.h"
#include "settings/ApplicationProfiles.h"
#include "fixtures/MapDownloadFixtures.h"
#include "offline-maps/MapDownloads.h"
#include "search/MapSearch.h"
#include "search/PoiAdditionalNames.h"
#include "map/MapSession.h"
#include "map/MapView.h"
#include "map/LocalRasterSource.h"
#include "map/OnlineRasterSources.h"
#include "plugins/PluginPackages.h"
#include "plugins/PluginFeedNumber.h"
#include "routing/RouteProvider.h"
#include "routing/MeasureRoute.h"
#include "routing/RecordedVoice.h"
#include "tracks/Tracks.h"
#include "places/MapMarkers.h"
#include <OsmAndCore/GpxDocument.h>
#include "weather/WeatherForecast.h"

#include <QAccessible>
#include <QCryptographicHash>
#include <QBuffer>
#include <QDateTime>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QTranslator>
#include <QtTest>
#include <limits>

using namespace MapViewTestSupport;

namespace {
const auto packageManifest = QByteArrayLiteral(
    R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.poi","version":2,)"
    R"("name":{"":"Offline points","de":"Offline-Punkte"},)"
    R"("description":{"":"A <b>sample</b> package."},"regionsJson":[]},)"
    R"({"type":"FILE","pluginId":"example.poi","subtype":"other","file":"/styles/source.txt"}]})");
const auto renderManifest = QByteArrayLiteral(
    R"({"version":3,"items":[)"
    R"({"type":"FILE","pluginId":"example.styles","name":"/rendering/valley.render.xml"},)"
    R"({"type":"PLUGIN","pluginId":"example.styles","name":{"":"Valley styles"}},)"
    R"({"type":"DOWNLOADS","pluginId":"example.styles"},)"
    R"({"type":"FILE","pluginId":"example.styles","subtype":"rendering_style","file":"resources/ridge.render.xml"},)"
    R"({"type":"FILE","pluginId":"another","subtype":"rendering_style","file":"rendering/unowned.render.xml"}]})");
const auto valleyStyle = QByteArrayLiteral(R"(<renderingStyle name="Valley" depends="default"/>)");
const auto ridgeStyle = QByteArrayLiteral(R"(<renderingStyle name="Ridge" depends="valley"/>)");

bool writeBytes(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush();
}
}

void MapViewTest::persistsBundledPlugins()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("settings.ini"));
    const auto weatherId = QStringLiteral("osmand.weather");
    {
        QSettings settings(path, QSettings::IniFormat);
        settings.setValue(QStringLiteral("plugins/unknown/enabled"), true);
        BundledPlugins plugins(settings);
        const auto catalogSize = plugins.catalog().size();
        QVERIFY(!plugins.activeIds().contains(QStringLiteral("osmand.audionotes")));
        QVERIFY(!plugins.activeIds().contains(QStringLiteral("osmand.accessibility")));
        QCOMPARE(plugins.activeIds(), QStringList({
            QStringLiteral("osmand.monitoring"),
            QStringLiteral("osmand.parking.position"),
            weatherId,
            QStringLiteral("osm.editing"),
            QStringLiteral("osmand.rastermaps"),
            QStringLiteral("osmand.wikipedia"),
            QStringLiteral("osmand.srtm.paid"),
        }));

        QSignalSpy changes(&plugins, &BundledPlugins::activeIdsChanged);
        QVERIFY(!plugins.setEnabled(QStringLiteral("unknown"), true));
        QVERIFY(plugins.setEnabled(weatherId, true));
        QCOMPARE(changes.size(), 0);
        QVERIFY(plugins.setEnabled(weatherId, false));
        QCOMPARE(changes.size(), 1);
        QVERIFY(!plugins.activeIds().contains(weatherId));
        QCOMPARE(plugins.catalog().size(), catalogSize);
    }
    {
        QSettings settings(path, QSettings::IniFormat);
        BundledPlugins plugins(settings);
        QVERIFY(!plugins.activeIds().contains(weatherId));
        QVERIFY(!plugins.activeIds().contains(QStringLiteral("unknown")));
        QVERIFY(plugins.setEnabled(weatherId, true));
    }
    QSettings settings(path, QSettings::IniFormat);
    BundledPlugins plugins(settings);
    QVERIFY(plugins.activeIds().contains(weatherId));
}

void MapViewTest::skiPluginProfileLifecycle()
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

void MapViewTest::nauticalPluginProfileLifecycle()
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
    // Existing installations can have either manual or plugin-owned availability.
    for (const bool owned : {false, true}) {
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

void MapViewTest::togglesBundledPluginsWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    BundledPlugins plugins(settings);
    PluginPackages packages(directory.filePath(QStringLiteral("packages")));
    WeatherForecast weather(settings, directory.filePath(QStringLiteral("weather")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 540},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("pluginPackages"), QVariant::fromValue(&packages)},
                                 {QStringLiteral("weather"), QVariant::fromValue(&weather)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    auto *weatherAction = window->findChild<QObject *>(QStringLiteral("weatherAction"));
    auto *pluginsAction = window->findChild<QObject *>(QStringLiteral("pluginsAction"));
    QVERIFY(map && weatherAction && pluginsAction);
    QCOMPARE(map->weather(), &weather);
    QVERIFY(weatherAction->property("visible").toBool());
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer && QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *content = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    const auto findPlugin = [pluginsAction](auto &&find, QQuickItem *parent) -> QQuickItem * {
        if (parent->property("tAction").value<QObject *>() == pluginsAction
            && parent->property("pressed").isValid() && parent->isVisible())
            return parent;
        for (auto *child : parent->childItems()) {
            if (auto *match = find(find, child))
                return match;
        }
        return nullptr;
    };
    QTRY_VERIFY(findPlugin(findPlugin, content));
    auto *entry = findPlugin(findPlugin, content);
    revealControl(entry);
    saveScreenshot(window, QStringLiteral("phone-drawer-plugins-icon.png"));
    auto *drawerTouch = QTest::createTouchDevice();
    const auto entryPoint = sceneCenter(entry);
    QTest::touchEvent(window, drawerTouch).press(0, entryPoint, window);
    QTest::touchEvent(window, drawerTouch).release(0, entryPoint, window);
    waitForLayers(window);

    const auto weatherActions = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("pluginActions-osmand.weather"));
    };
    const auto weatherToggle = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("togglePlugin-osmand.weather"));
    };
    QTRY_VERIFY(weatherActions() && weatherActions()->isVisible());
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](QQuickItem *control) {
        const auto point = sceneCenter(control);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    const auto toggleWeather = [&](const QString &label, const QString &state, const QString &screenshot) {
        revealControl(weatherActions());
        QVERIFY(!window->grabWindow().isNull());
        auto *accessible = QAccessible::queryAccessibleInterface(weatherActions());
        QVERIFY(accessible);
        QCOMPARE(accessible->role(), QAccessible::Button);
        QCOMPARE(accessible->text(QAccessible::Name), QStringLiteral("Actions for Weather"));
        QCOMPARE(accessible->text(QAccessible::Description), state);
        tap(weatherActions());
        QTRY_VERIFY(weatherToggle() && weatherToggle()->isVisible());
        QCOMPARE(weatherToggle()->property("text").toString(), label);
        saveScreenshot(window, screenshot);
        tap(weatherToggle());
        QTRY_VERIFY(!weatherToggle() || !weatherToggle()->isVisible());
    };
    toggleWeather(QStringLiteral("Disable"), QStringLiteral("Enabled"), QStringLiteral("phone-plugins-disable-menu.png"));
    QTRY_VERIFY(!plugins.activeIds().contains(QStringLiteral("osmand.weather")));
    QVERIFY(!weatherAction->property("visible").toBool());
    QVERIFY(!map->weather());
    saveScreenshot(window, QStringLiteral("phone-plugins.png"));

    toggleWeather(QStringLiteral("Enable"), QStringLiteral("Disabled"), QStringLiteral("phone-plugins-enable-menu.png"));
    QTRY_VERIFY(plugins.activeIds().contains(QStringLiteral("osmand.weather")));
    QCOMPARE(QAccessible::queryAccessibleInterface(weatherActions())->text(QAccessible::Description),
             QStringLiteral("Enabled"));
    QVERIFY(weatherAction->property("visible").toBool());
    QCOMPARE(map->weather(), &weather);
    for (const auto &entry : plugins.catalog()) {
        const auto id = entry.toMap().value(QStringLiteral("id")).toString();
        auto *icon = sceneItem(window->contentItem(), QStringLiteral("plugin-icon-") + id);
        QVERIFY2(icon, qPrintable(id));
        QVERIFY2(icon->property("isMask").toBool(), qPrintable(id));
        QTRY_VERIFY(icon->property("valid").toBool());
    }

    auto *page = sceneItem(window->contentItem(), QStringLiteral("pluginsPage"));
    QVERIFY(page);
    auto *scroll = page->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll && scroll->property("atYEnd").isValid());
    saveScreenshot(window, QStringLiteral("phone-plugins-initial.png"));
    const QPoint bottom = scroll->mapToScene(QPointF(scroll->width() * 0.3, scroll->height() * 0.8)).toPoint();
    const QPoint top = scroll->mapToScene(QPointF(scroll->width() * 0.3, scroll->height() * 0.25)).toPoint();
    for (int gesture = 0; gesture < 12 && !scroll->property("atYEnd").toBool(); ++gesture) {
        QTest::touchEvent(window, touch).press(0, bottom, window);
        QTest::qWait(50);
        QTest::touchEvent(window, touch).move(0, (bottom + top) / 2, window);
        QTest::qWait(50);
        QTest::touchEvent(window, touch).move(0, top, window);
        QTest::qWait(50);
        QTest::touchEvent(window, touch).release(0, top, window);
        QTRY_VERIFY(!scroll->property("moving").toBool());
        saveScreenshot(window, QStringLiteral("phone-plugins-scroll-%1.png").arg(gesture + 1));
    }
    QVERIFY(scroll->property("atYEnd").toBool());
    auto *importPackage = sceneItem(window->contentItem(), QStringLiteral("importPluginPackage"));
    QVERIFY(importPackage && scroll->mapRectToScene(scroll->boundingRect()).contains(sceneCenter(importPackage)));

    // Open a bundled entry from the touch-scrolled bottom of the list.
    QQuickItem *entryDetails = nullptr;
    for (const auto &entry : plugins.catalog()) {
        const auto id = entry.toMap().value(QStringLiteral("id")).toString();
        auto *candidate = sceneItem(window->contentItem(), QStringLiteral("pluginDetails-") + id);
        if (candidate && candidate->isVisible()
            && scroll->mapRectToScene(scroll->boundingRect()).contains(sceneCenter(candidate))) {
            entryDetails = candidate;
            break;
        }
    }
    QVERIFY(entryDetails);
    const auto selectedId = entryDetails->objectName().mid(QStringLiteral("pluginDetails-").size());
    const auto scrollPosition = scroll->property("contentY").toReal();
    QVERIFY(scrollPosition > 0);
    saveScreenshot(window, QStringLiteral("phone-plugins-before-details.png"));
    tap(entryDetails);
    waitForLayers(window);
    auto *details = sceneItem(window->contentItem(), QStringLiteral("pluginDetailsPage"));
    QTRY_VERIFY(details && details->isVisible());
    auto *detailsToggle = sceneItem(details, QStringLiteral("pluginDetailsToggle"));
    QVERIFY(detailsToggle && detailsToggle->isVisible());
    auto *description = sceneItem(details, QStringLiteral("pluginDetailsDescription"));
    QVERIFY(description && !description->property("text").toString().isEmpty());
    const bool wasEnabled = plugins.activeIds().contains(selectedId);
    QCOMPARE(detailsToggle->property("checked").toBool(), wasEnabled);
    auto *accessibleToggle = QAccessible::queryAccessibleInterface(detailsToggle);
    QVERIFY(accessibleToggle);
    QCOMPARE(accessibleToggle->role(), QAccessible::CheckBox);
    QCOMPARE(accessibleToggle->text(QAccessible::Name), details->property("title").toString());
    QCOMPARE(bool(accessibleToggle->state().checked), wasEnabled);
    saveScreenshot(window, QStringLiteral("phone-plugin-details.png"));
    tap(detailsToggle);
    QTRY_COMPARE(plugins.activeIds().contains(selectedId), !wasEnabled);
    QTRY_COMPARE(bool(accessibleToggle->state().checked), !wasEnabled);
    tap(detailsToggle);
    QTRY_COMPARE(plugins.activeIds().contains(selectedId), wasEnabled);
    auto *back = details->findChild<QObject *>(QStringLiteral("closePluginDetails"));
    QVERIFY(back);
    const auto findAction = [back](auto &&find, QQuickItem *parent) -> QQuickItem * {
        if (parent->isVisible() && parent->isEnabled()
            && parent->property("action").value<QObject *>() == back
            && parent->width() > 0 && parent->height() > 0)
            return parent;
        for (auto *child : parent->childItems())
            if (auto *found = find(find, child))
                return found;
        return nullptr;
    };
    QQuickItem *backButton = nullptr;
    QTRY_VERIFY((backButton = findAction(findAction, window->contentItem())));
    tap(backButton);
    waitForLayers(window);
    QTRY_VERIFY(page->isVisible());
    QTRY_VERIFY(qAbs(scroll->property("contentY").toReal() - scrollPosition) < 2);
    QTRY_VERIFY(entryDetails->hasActiveFocus());
    saveScreenshot(window, QStringLiteral("phone-plugins-returned.png"));
    QTest::keyClick(window, Qt::Key_Space);
    waitForLayers(window);
    QTRY_VERIFY((details = sceneItem(window->contentItem(), QStringLiteral("pluginDetailsPage"))) && details->isVisible());
    QTest::keyClick(window, Qt::Key_Back);
    waitForLayers(window);
    QTRY_VERIFY(page->isVisible());
    QTRY_VERIFY(entryDetails->hasActiveFocus());
    QTRY_VERIFY(qAbs(scroll->property("contentY").toReal() - scrollPosition) < 2);
}

void MapViewTest::togglesBundledPluginsOnDesktop()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    BundledPlugins plugins(settings);
    WeatherForecast weather(settings, directory.filePath(QStringLiteral("weather")));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 1280}, {QStringLiteral("height"), 800},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("weather"), QVariant::fromValue(&weather)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    auto *action = window->findChild<QObject *>(QStringLiteral("pluginsAction"));
    auto *weatherAction = window->findChild<QObject *>(QStringLiteral("weatherAction"));
    auto *map = window->findChild<MapView *>();
    QVERIFY(drawer && action && weatherAction && map);
    QTRY_VERIFY(drawer->property("isMenu").toBool());
    const auto find = [](auto &&self, QQuickItem *parent, const auto &predicate) -> QQuickItem * {
        if (parent->isVisible() && predicate(parent))
            return parent;
        for (auto *child : parent->childItems())
            if (auto *item = self(self, child, predicate))
                return item;
        return nullptr;
    };
    QQuickItem *handle = nullptr;
    QTRY_VERIFY((handle = find(find, window->contentItem(), [drawer](QQuickItem *item) {
        return item->isEnabled() && item->width() > 0 && item->height() > 0
            && item->property("drawer").value<QObject *>() == drawer
            && item->property("menu").value<QObject *>();
    })));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(handle));
    auto *menu = handle->property("menu").value<QObject *>();
    QVERIFY(menu);
    QTRY_VERIFY(menu->property("opened").toBool());
    QQuickItem *entry = nullptr;
    QTRY_VERIFY((entry = find(find, window->contentItem(), [action](QQuickItem *item) {
        return item->property("action").value<QObject *>() == action;
    })));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(entry));
    waitForLayers(window);
    auto *page = sceneItem(window->contentItem(), QStringLiteral("pluginsPage"));
    QTRY_VERIFY(page && page->isVisible());
    QVERIFY(!page->property("compactLayout").toBool());
    auto *weatherSwitch = sceneItem(window->contentItem(), QStringLiteral("plugin-osmand.weather"));
    QVERIFY(weatherSwitch && weatherSwitch->isVisible());
    QVERIFY(weatherSwitch->property("checked").toBool());
    auto *overflow = sceneItem(window->contentItem(), QStringLiteral("pluginActions-osmand.weather"));
    QVERIFY(!overflow || !overflow->isVisible());
    revealControl(weatherSwitch);
    auto *desktopEntry = sceneItem(window->contentItem(), QStringLiteral("pluginDetails-osmand.weather"));
    QVERIFY(desktopEntry && !desktopEntry->isVisible());
    auto *desktopIcon = sceneItem(window->contentItem(), QStringLiteral("plugin-icon-osmand.weather"));
    // The compact-only delegate is hidden and cannot consume desktop pointer input.
    QVERIFY(!desktopIcon || !desktopIcon->isVisible());
    const auto rowPoint = sceneCenter(weatherSwitch) - QPoint(100, 0);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, rowPoint);
    QVERIFY(page->isVisible());
    QVERIFY(weatherSwitch->property("checked").toBool());
    QVERIFY(!sceneItem(window->contentItem(), QStringLiteral("pluginDetailsPage")));
    saveScreenshot(window, QStringLiteral("desktop-plugins-switch-on.png"));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(weatherSwitch));
    QTRY_VERIFY(!weatherSwitch->property("checked").toBool());
    QVERIFY(!plugins.activeIds().contains(QStringLiteral("osmand.weather")));
    QVERIFY(!weatherAction->property("visible").toBool());
    QVERIFY(!map->weather());
    saveScreenshot(window, QStringLiteral("desktop-plugins-switch-off.png"));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(weatherSwitch));
    QTRY_VERIFY(weatherSwitch->property("checked").toBool());
    QVERIFY(plugins.activeIds().contains(QStringLiteral("osmand.weather")));
    QVERIFY(weatherAction->property("visible").toBool());
    QCOMPARE(map->weather(), &weather);
}

void MapViewTest::storesAndroidPluginPackages()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("source.osf"));
    const auto storage = directory.filePath(QStringLiteral("packages"));
    const auto archive = MapDownloadFixtures::archiveBytes({{"bundle.osf/items.json", packageManifest},
                                                           {"bundle.osf/styles/source.txt", "Android resource"}});
    QVERIFY(!archive.isEmpty());
    QFile input(source);
    QVERIFY(input.open(QIODevice::WriteOnly));
    QCOMPARE(input.write(archive), archive.size());
    input.close();
    const auto originalLocale = QLocale();
    const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(originalLocale); });
    QLocale::setDefault(QLocale(QStringLiteral("de_DE")));
    QString key;
    {
        PluginPackages plugins(storage);
        QSignalSpy changes(&plugins, &PluginPackages::packagesChanged);
        QVERIFY2(plugins.importPackage(QUrl::fromLocalFile(source)), qPrintable(plugins.error()));
        QCOMPARE(changes.size(), 1);
        QCOMPARE(plugins.packages().size(), 1);
        const auto package = plugins.packages().first().toMap();
        QCOMPARE(package.value(QStringLiteral("name")).toString(), QStringLiteral("Offline-Punkte"));
        QCOMPARE(package.value(QStringLiteral("description")).toString(), QStringLiteral("A <b>sample</b> package."));
        key = package.value(QStringLiteral("key")).toString();
        QVERIFY(!key.isEmpty());
        QVERIFY(!plugins.importPackage(QUrl::fromLocalFile(source)));
        QVERIFY(!plugins.error().isEmpty());
        QVERIFY(!plugins.exportPackage(key, QUrl::fromLocalFile(QDir(storage).filePath(key))));
        QCOMPARE(changes.size(), 1);
        QVERIFY(QFile::remove(source));
        QVERIFY(!QFile::exists(QDir(storage).filePath(QStringLiteral("styles/source.txt"))));
    }

    QLocale::setDefault(QLocale::c());
    PluginPackages restored(storage);
    QCOMPARE(restored.packages().size(), 1);
    QCOMPARE(restored.packages().first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Offline points"));
    QVERIFY(restored.exportPackage(key, QUrl::fromLocalFile(source)));
    QVERIFY(input.open(QIODevice::ReadOnly));
    QCOMPARE(input.readAll(), archive);
    input.close();
    const auto invalid = directory.filePath(QStringLiteral("invalid.osf"));
    QVERIFY(writeBytes(invalid, QByteArrayLiteral("not a package")));
    QVERIFY(!restored.updatePackage(key, QUrl::fromLocalFile(invalid)));
    QVERIFY(restored.exportPackage(key, QUrl::fromLocalFile(source)));
    QVERIFY(input.open(QIODevice::ReadOnly));
    QCOMPARE(input.readAll(), archive);
    input.close();
    auto updatedManifest = packageManifest;
    updatedManifest.replace("Offline points", "Updated points");
    const auto updated = MapDownloadFixtures::archiveBytes({{"items.json", updatedManifest}});
    QVERIFY(writeBytes(invalid, updated));
    QVERIFY(restored.updatePackage(key, QUrl::fromLocalFile(invalid)));
    QCOMPARE(restored.packages().first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Updated points"));
    QCOMPARE(PluginPackages(storage).packages().first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Updated points"));
    QVERIFY(!restored.removePackage(QStringLiteral("../source.osf")));
    QVERIFY(restored.removePackage(key));
    QVERIFY(restored.error().isEmpty());
    QVERIFY(PluginPackages(storage).packages().isEmpty());
}

void MapViewTest::activatesAndroidPluginStyles()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto storage = directory.filePath(QStringLiteral("packages"));
    const auto styles = directory.filePath(QStringLiteral("styles"));
    const auto archive = MapDownloadFixtures::archiveBytes({
        {"bundle.osf/items.json", renderManifest},
        {"bundle.osf/rendering/valley.render.xml", valleyStyle},
        {"bundle.osf/resources/ridge.render.xml", ridgeStyle},
        {"bundle.osf/rendering/unowned.render.xml", valleyStyle}
    });
    const auto file = directory.filePath(QStringLiteral("valley.osf"));
    const auto duplicate = QUrl::fromLocalFile(directory.filePath(QStringLiteral("valley.render.xml")));
    const auto dependent = QUrl::fromLocalFile(directory.filePath(QStringLiteral("manual.render.xml")));
    const auto independent = QUrl::fromLocalFile(directory.filePath(QStringLiteral("local.render.xml")));
    QVERIFY(writeBytes(file, archive));
    QVERIFY(writeBytes(duplicate.toLocalFile(), valleyStyle));
    QVERIFY(writeBytes(dependent.toLocalFile(), ridgeStyle));
    QVERIFY(writeBytes(independent.toLocalFile(), valleyStyle));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto id = QStringLiteral("example.styles");
    const auto valley = QStringLiteral("valley");
    const auto ridge = QStringLiteral("ridge");
    QString key;
    {
        MapView map;
        map.setMapStyleDirectory(styles);
        PluginPackages packages(storage);
        packages.restoreEnabledStyles(map, settings);
        QVERIFY(packages.importPackage(QUrl::fromLocalFile(file)));
        key = packages.packages().first().toMap().value(QStringLiteral("key")).toString();
        QVERIFY(!map.setMapAppearance(valley, 140, 115));
        QCOMPARE(map.importMapStyle(independent), QStringLiteral("local"));
        QVERIFY2(packages.setStylePluginEnabled(id, true), qPrintable(packages.error()));
        QVERIFY(map.setMapAppearance(ridge, 140, 115));
        const auto installed = styles + QStringLiteral("/local.render.xml");
        QFile installedBeforeFailure(installed);
        QVERIFY(installedBeforeFailure.open(QIODevice::ReadOnly));
        const auto installedBytesBeforeFailure = installedBeforeFailure.readAll();
        installedBeforeFailure.close();
        // Failed operations that collide with installed plugin styles must not
        // overwrite the independently imported user style on disk.
        QVERIFY(map.importMapStyle(duplicate).isEmpty());
        QFile installedAfterFailure(installed);
        QVERIFY(installedAfterFailure.open(QIODevice::ReadOnly));
        QCOMPARE(installedAfterFailure.readAll(), installedBytesBeforeFailure);
        QVERIFY(!map.setMapAppearance(QStringLiteral("unowned"), 140, 115));
        QVERIFY(!map.isExternalMapStyle(valley));
        QVERIFY(!map.removeMapStyle(valley));
        QVERIFY(map.importMapStyle(duplicate).isEmpty());
        QVERIFY(map.importMapStyle(dependent).isEmpty());
        QVERIFY(!packages.removePackage(key));
        QVERIFY(!packages.updatePackage(key, QUrl::fromLocalFile(file)));
        QVERIFY(map.setMapAppearance(ridge, 140, 115));
        QVERIFY(settings.value(QStringLiteral("plugins/customRendering")).toStringList().contains(id));
        QCOMPARE(QDir(styles).entryList(QDir::Files), QStringList{QStringLiteral("local.render.xml")});
    }

    MapView map;
    map.setMapStyleDirectory(styles);
    PluginPackages restored(storage);
    restored.restoreEnabledStyles(map, settings);
    QVERIFY2(restored.error().isEmpty(), qPrintable(restored.error()));
    QVERIFY(map.setMapAppearance(ridge, 140, 115));
    QVERIFY(restored.setStylePluginEnabled(id, false));
    QCOMPARE(map.mapStyle(), QStringLiteral("default"));
    QCOMPARE(map.mapMagnifier(), 140);
    QCOMPARE(map.mapTextScale(), 115);
    QVERIFY(!map.setMapAppearance(ridge, 140, 115));
    const auto brokenUpdate = directory.filePath(QStringLiteral("broken-update.osf"));
    QVERIFY(writeBytes(brokenUpdate, MapDownloadFixtures::archiveBytes({{"items.json", renderManifest},
        {"rendering/valley.render.xml", valleyStyle}})));
    QVERIFY(!restored.updatePackage(key, QUrl::fromLocalFile(brokenUpdate)));
    QVERIFY(writeBytes(brokenUpdate, MapDownloadFixtures::archiveBytes({{"items.json",
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.styles"}]})"}})));
    QVERIFY(!restored.updatePackage(key, QUrl::fromLocalFile(brokenUpdate)));
    QVERIFY(restored.setStylePluginEnabled(id, true));
    QVERIFY(map.setMapAppearance(ridge, 140, 115));
    QVERIFY(restored.setStylePluginEnabled(id, false));
    QVERIFY(restored.updatePackage(key, QUrl::fromLocalFile(file)));
    QVERIFY(restored.setStylePluginEnabled(id, true));
    QVERIFY(map.setMapAppearance(ridge, 140, 115));
    QVERIFY(restored.setStylePluginEnabled(id, false));
    QCOMPARE(map.importMapStyle(duplicate), valley);
    // A replacement may not take over a personal style with the same ID.
    QVERIFY(!restored.updatePackage(key, QUrl::fromLocalFile(file)));
    QVERIFY(!restored.setStylePluginEnabled(id, true));
    QVERIFY(!map.setMapAppearance(ridge, 140, 115));
    QVERIFY(map.isExternalMapStyle(valley));
    QVERIFY(restored.removePackage(key));
    QVERIFY(restored.packages().isEmpty());
}

void MapViewTest::activatesAndroidPluginProfiles()
{
    class FrenchTokens final : public QTranslator {
    public:
        QString translate(const char *context, const char *source, const char *, int) const override {
            if (QByteArray(context) != "PluginPoiTokens")
                return {};
            if (QByteArray(source) == "Open now")
                return QStringLiteral("Ouvert");
            if (QByteArray(source) == "Open 24/7")
                return QStringLiteral("Ouvert 24/7");
            return {};
        }
        bool isEmpty() const override { return false; }
    } translator;
    QVERIFY(QCoreApplication::installTranslator(&translator));
    struct RemoveTranslator {
        QTranslator *translator;
        ~RemoveTranslator() { QCoreApplication::removeTranslator(translator); }
    } removeTranslator{&translator};
    // Android serializes acceptedTypes as a JSON string and combines the
    // opening-hours tokens with ordinary name words in filterByName.
    const auto parsed = MapSearch::readPluginFilters(QStringLiteral("example.filters"),
        QJsonArray{QJsonObject{{QStringLiteral("filterId"), QStringLiteral("shops")},
                               {QStringLiteral("name"), QStringLiteral("Open shops")},
                               {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                               {QStringLiteral("filterByName"), QStringLiteral("coffee OPEN_NOW open_24/7")}}});
    QVERIFY(parsed);
    QCOMPARE(parsed->size(), 1);
    const auto filter = parsed->value(QStringLiteral("plugin:example.filters/shops"));
    QCOMPARE(filter.name, QStringLiteral("coffee"));
    QVERIFY(filter.conditions.openNow);
    QVERIFY(filter.conditions.openAlways);
    const auto localized = MapSearch::readPluginFilters(QStringLiteral("example.filters"),
        QJsonArray{QJsonObject{{QStringLiteral("filterId"), QStringLiteral("localized")},
                               {QStringLiteral("name"), QStringLiteral("Localized")},
                               {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                               {QStringLiteral("filterByName"), QStringLiteral("coffee OUVERT ouvert_24/7 unrelated")}}});
    QVERIFY(localized && localized->size() == 1);
    QCOMPARE(localized->first().name, QStringLiteral("coffee unrelated"));
    QVERIFY(localized->first().conditions.openNow);
    QVERIFY(localized->first().conditions.openAlways);
    {
        const QLocale previousLocale;
        struct RestoreLocale {
            QLocale locale;
            ~RestoreLocale() { QLocale::setDefault(locale); }
        } restoreLocale{previousLocale};
        QLocale::setDefault(QLocale(QStringLiteral("es_ES")));
        const auto spanish = MapSearch::readPluginFilters(QStringLiteral("example.filters"),
            QJsonArray{QJsonObject{{QStringLiteral("filterId"), QStringLiteral("spanish")},
                                   {QStringLiteral("name"), QStringLiteral("Spanish")},
                                   {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                                   {QStringLiteral("filterByName"), QStringLiteral("coffee ABIERTO_AHORA abierto_24/7 abierto_manana")}}});
        QVERIFY(spanish && spanish->size() == 1);
        QCOMPARE(spanish->first().name, QStringLiteral("coffee abierto_manana"));
        QVERIFY(spanish->first().conditions.openNow);
        QVERIFY(spanish->first().conditions.openAlways);
    }
    {
        const QLocale previousLocale;
        const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
        const QJsonArray items{QJsonObject{{QStringLiteral("filterId"), QStringLiteral("italian")},
                                         {QStringLiteral("name"), QStringLiteral("Italian")},
                                         {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                                         {QStringLiteral("filterByName"), QStringLiteral("coffee APERTO_ADESSO aperto_24/7 aperto_domani open_now open_24/7")}}};
        QLocale::setDefault(QLocale(QStringLiteral("it_IT")));
        const auto italian = MapSearch::readPluginFilters(QStringLiteral("example.filters"), items);
        QVERIFY(italian && italian->size() == 1);
        QCOMPARE(italian->first().name, QStringLiteral("coffee aperto_domani"));
        QVERIFY(italian->first().conditions.openNow);
        QVERIFY(italian->first().conditions.openAlways);
        auto onlyNowItems = items;
        auto onlyNow = onlyNowItems.first().toObject();
        onlyNow.insert(QStringLiteral("filterByName"), QStringLiteral("aperto_adesso"));
        onlyNowItems[0] = onlyNow;
        const auto nowFilter = MapSearch::readPluginFilters(QStringLiteral("example.filters"), onlyNowItems);
        QVERIFY(nowFilter && nowFilter->size() == 1);
        QVERIFY(nowFilter->first().conditions.openNow);
        QVERIFY(!nowFilter->first().conditions.openAlways);
        onlyNow.insert(QStringLiteral("filterByName"), QStringLiteral("aperto_24/7"));
        onlyNowItems[0] = onlyNow;
        const auto alwaysFilter = MapSearch::readPluginFilters(QStringLiteral("example.filters"), onlyNowItems);
        QVERIFY(alwaysFilter && alwaysFilter->size() == 1);
        QVERIFY(!alwaysFilter->first().conditions.openNow);
        QVERIFY(alwaysFilter->first().conditions.openAlways);
        QLocale::setDefault(QLocale::c());
        const auto otherLocale = MapSearch::readPluginFilters(QStringLiteral("example.filters"), items);
        QVERIFY(otherLocale && otherLocale->size() == 1);
        QCOMPARE(otherLocale->first().name, QStringLiteral("coffee APERTO_ADESSO aperto_24/7 aperto_domani"));
        QVERIFY(otherLocale->first().conditions.openNow);
        QVERIFY(otherLocale->first().conditions.openAlways);
    }
    {
        const QLocale previousLocale;
        struct RestoreLocale {
            QLocale locale;
            ~RestoreLocale() { QLocale::setDefault(locale); }
        } restoreLocale{previousLocale};
        const auto parse = [](const QString &value) {
            return MapSearch::readPluginFilters(QStringLiteral("example.filters"),
                QJsonArray{QJsonObject{{QStringLiteral("filterId"), QStringLiteral("locale")},
                                       {QStringLiteral("name"), QStringLiteral("Locale")},
                                       {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                                       {QStringLiteral("filterByName"), value}}});
        };
        QLocale::setDefault(QLocale(QStringLiteral("pl_PL")));
        const auto polish = parse(QStringLiteral("coffee OTWARTE_TERAZ otwarte_24/7 otwarte_jutro"));
        QVERIFY(polish && polish->size() == 1);
        QCOMPARE(polish->first().name, QStringLiteral("coffee otwarte_jutro"));
        QVERIFY(polish->first().conditions.openNow);
        QVERIFY(polish->first().conditions.openAlways);
        QLocale::setDefault(QLocale::c());
        const auto other = parse(QStringLiteral("otwarte_teraz otwarte_24/7"));
        QVERIFY(other && other->size() == 1);
        QCOMPARE(other->first().name, QStringLiteral("otwarte_teraz otwarte_24/7"));
        QVERIFY(!other->first().conditions.openNow);
        QVERIFY(!other->first().conditions.openAlways);
    }
    {
        const QLocale previousLocale;
        const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
        const auto parse = [](const QString &value) {
            return MapSearch::readPluginFilters(QStringLiteral("example.filters"),
                QJsonArray{QJsonObject{{QStringLiteral("filterId"), QStringLiteral("czech")},
                                       {QStringLiteral("name"), QStringLiteral("Czech")},
                                       {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                                       {QStringLiteral("filterByName"), value}}});
        };
        QLocale::setDefault(QLocale(QStringLiteral("cs_CZ")));
        const auto both = parse(QStringLiteral("coffee OTEVŘENO_NYNÍ otevřeno_non-stop zítra open_now open_24/7"));
        QVERIFY(both && both->size() == 1);
        QCOMPARE(both->first().name, QStringLiteral("coffee zítra"));
        QVERIFY(both->first().conditions.openNow);
        QVERIFY(both->first().conditions.openAlways);
        const auto now = parse(QStringLiteral("otevřeno_nyní"));
        QVERIFY(now && now->size() == 1);
        QVERIFY(now->first().conditions.openNow);
        QVERIFY(!now->first().conditions.openAlways);
        const auto always = parse(QStringLiteral("otevřeno_non-stop"));
        QVERIFY(always && always->size() == 1);
        QVERIFY(!always->first().conditions.openNow);
        QVERIFY(always->first().conditions.openAlways);
        QLocale::setDefault(QLocale::c());
        const auto other = parse(QStringLiteral("otevřeno_nyní otevřeno_non-stop"));
        QVERIFY(other && other->size() == 1);
        QCOMPARE(other->first().name, QStringLiteral("otevřeno_nyní otevřeno_non-stop"));
        QVERIFY(!other->first().conditions.openNow);
        QVERIFY(!other->first().conditions.openAlways);
    }
    {
        const QLocale previousLocale;
        const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
        QLocale::setDefault(QLocale(QStringLiteral("sv_SE")));
        const auto swedish = MapSearch::readPluginFilters(QStringLiteral("example.filters"),
            QJsonArray{QJsonObject{{QStringLiteral("filterId"), QStringLiteral("swedish")},
                                   {QStringLiteral("name"), QStringLiteral("Swedish")},
                                   {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                                   {QStringLiteral("filterByName"), QStringLiteral("coffee ÖPPNA ÖPPET_24/7 öppnare")}},
                       QJsonObject{{QStringLiteral("filterId"), QStringLiteral("english")},
                                   {QStringLiteral("name"), QStringLiteral("English")},
                                   {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                                   {QStringLiteral("filterByName"), QStringLiteral("OPEN_NOW open_24/7")}},
                       QJsonObject{{QStringLiteral("filterId"), QStringLiteral("now")},
                                   {QStringLiteral("name"), QStringLiteral("Now")},
                                   {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                                   {QStringLiteral("filterByName"), QStringLiteral("öppna")}},
                       QJsonObject{{QStringLiteral("filterId"), QStringLiteral("always")},
                                   {QStringLiteral("name"), QStringLiteral("Always")},
                                   {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                                   {QStringLiteral("filterByName"), QStringLiteral("öppet_24/7")}}});
        QVERIFY(swedish && swedish->size() == 4);
        const auto local = swedish->value(QStringLiteral("plugin:example.filters/swedish"));
        QCOMPARE(local.name, QStringLiteral("coffee öppnare"));
        QVERIFY(local.conditions.openNow);
        QVERIFY(local.conditions.openAlways);
        const auto english = swedish->value(QStringLiteral("plugin:example.filters/english"));
        QVERIFY(english.conditions.openNow);
        QVERIFY(english.conditions.openAlways);
        const auto now = swedish->value(QStringLiteral("plugin:example.filters/now"));
        QVERIFY(now.conditions.openNow);
        QVERIFY(!now.conditions.openAlways);
        const auto always = swedish->value(QStringLiteral("plugin:example.filters/always"));
        QVERIFY(!always.conditions.openNow);
        QVERIFY(always.conditions.openAlways);
    }
    {
        const QLocale previousLocale;
        const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
        const auto parse = [](const QString &words) {
            return MapSearch::readPluginFilters(QStringLiteral("example.filters"),
                QJsonArray{QJsonObject{{QStringLiteral("filterId"), QStringLiteral("finnish")},
                                       {QStringLiteral("name"), QStringLiteral("Finnish")},
                                       {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                                       {QStringLiteral("filterByName"), words}}});
        };
        QLocale::setDefault(QLocale(QStringLiteral("fi_FI")));
        const auto finnish = parse(QStringLiteral("coffee AVOINNA_NYT avoinna_24/7 avoinna_huomenna"));
        QVERIFY(finnish && finnish->size() == 1);
        QCOMPARE(finnish->first().name, QStringLiteral("coffee avoinna_huomenna"));
        QVERIFY(finnish->first().conditions.openNow);
        QVERIFY(finnish->first().conditions.openAlways);
        const auto english = parse(QStringLiteral("open_now OPEN_24/7"));
        QVERIFY(english && english->first().conditions.openNow && english->first().conditions.openAlways);
        QLocale::setDefault(QLocale(QStringLiteral("es_ES")));
        const auto other = parse(QStringLiteral("avoinna_nyt avoinna_24/7"));
        QVERIFY(other && !other->first().conditions.openNow && !other->first().conditions.openAlways);
        QCOMPARE(other->first().name, QStringLiteral("avoinna_nyt avoinna_24/7"));
    }
    {
        const QLocale previousLocale;
        const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
        const auto parse = [](const QString &words) {
            return MapSearch::readPluginFilters(QStringLiteral("example.filters"),
                QJsonArray{QJsonObject{{QStringLiteral("filterId"), QStringLiteral("dutch")},
                                       {QStringLiteral("name"), QStringLiteral("Dutch")},
                                       {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                                       {QStringLiteral("filterByName"), words}}});
        };
        QLocale::setDefault(QLocale(QStringLiteral("nl_NL")));
        const auto now = parse(QStringLiteral("coffee NU_GEOPEND morgen_geopend"));
        QVERIFY(now && now->size() == 1);
        QCOMPARE(now->first().name, QStringLiteral("coffee morgen_geopend"));
        QVERIFY(now->first().conditions.openNow);
        QVERIFY(!now->first().conditions.openAlways);
        const auto always = parse(QStringLiteral("24/7_GEOPEND"));
        QVERIFY(always && always->size() == 1);
        QVERIFY(always->first().name.isEmpty());
        QVERIFY(!always->first().conditions.openNow);
        QVERIFY(always->first().conditions.openAlways);
        QLocale::setDefault(QLocale::c());
        const auto other = parse(QStringLiteral("nu_geopend 24/7_geopend"));
        QVERIFY(other && other->size() == 1);
        QCOMPARE(other->first().name, QStringLiteral("nu_geopend 24/7_geopend"));
        QVERIFY(!other->first().conditions.openNow);
        QVERIFY(!other->first().conditions.openAlways);
    }
    {
        const QLocale previousLocale;
        const auto restoreLocale = qScopeGuard([&] { QLocale::setDefault(previousLocale); });
        const auto parse = [](const QString &words) {
            return MapSearch::readPluginFilters(QStringLiteral("example.filters"),
                QJsonArray{QJsonObject{{QStringLiteral("filterId"), QStringLiteral("portuguese")},
                                       {QStringLiteral("name"), QStringLiteral("Portuguese")},
                                       {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")},
                                       {QStringLiteral("filterByName"), words}}});
        };
        for (const auto *locale : {"pt_PT", "pt_BR", "pt_AO"}) {
            QLocale::setDefault(QLocale(QString::fromLatin1(locale)));
            const auto result = parse(QStringLiteral("coffee ABERTO_AGORA aberto_amanhã"));
            QVERIFY(result && result->size() == 1);
            QCOMPARE(result->first().name, QStringLiteral("coffee aberto_amanhã"));
            QVERIFY(result->first().conditions.openNow);
            QVERIFY(!result->first().conditions.openAlways);
            const auto english = parse(QStringLiteral("open_now open_24/7"));
            QVERIFY(english && english->first().conditions.openNow && english->first().conditions.openAlways);
            const auto unresolved = parse(QStringLiteral("sempre_aberto_(24/7) aberto_24_horas"));
            QVERIFY(unresolved && !unresolved->first().conditions.openNow && !unresolved->first().conditions.openAlways);
            QCOMPARE(unresolved->first().name, QStringLiteral("sempre_aberto_(24/7) aberto_24_horas"));
        }
        QLocale::setDefault(QLocale::c());
        const auto other = parse(QStringLiteral("aberto_agora"));
        QVERIFY(other && !other->first().conditions.openNow);
        QCOMPARE(other->first().name, QStringLiteral("aberto_agora"));
    }
    const auto attributes = MapSearch::readPluginFilters(QStringLiteral("example.filters"),
        QJsonArray{QJsonObject{{QStringLiteral("filterId"), QStringLiteral("access")},
                               {QStringLiteral("name"), QStringLiteral("Accessible")},
                               {QStringLiteral("acceptedTypes"), QStringLiteral("{\"sustenance\":[\"biergarten\"]}")},
                               {QStringLiteral("filterByName"), QStringLiteral("coffee wheelchair:yes open_now")}}});
    QVERIFY(attributes && attributes->size() == 1);
    const auto accessible = attributes->value(QStringLiteral("plugin:example.filters/access"));
    QCOMPARE(accessible.name, QStringLiteral("coffee"));
    QVERIFY(accessible.conditions.openNow);
    QCOMPARE(accessible.conditions.groups.value(QStringLiteral("wheelchair_accessibility")).size(), 1);
    const auto textOnly = MapSearch::readPluginFilters(QStringLiteral("example.filters"),
        QJsonArray{QJsonObject{{QStringLiteral("filterId"), QStringLiteral("text")},
                               {QStringLiteral("name"), QStringLiteral("Text")},
                               {QStringLiteral("acceptedTypes"), QStringLiteral("{\"sustenance\":[\"biergarten\"]}")},
                               {QStringLiteral("filterByName"), QStringLiteral("wheelchair_yes wheelchair:maybe")}}});
    QVERIFY(textOnly && textOnly->size() == 1);
    QCOMPARE(textOnly->first().name, QStringLiteral("wheelchair_yes wheelchair:maybe"));
    QVERIFY(textOnly->first().conditions.groups.isEmpty());
    // OBF subtype name and tagName may differ; Android uses only the former.
    auto subtype = std::make_shared<OsmAnd::ObfPoiSectionSubtype>();
    subtype->name = QStringLiteral("contact_phone");
    subtype->tagName = QStringLiteral("telephone");
    OsmAnd::Amenity::DecodedValue decoded;
    decoded.declaration = subtype;
    decoded.value = QStringLiteral("");
    QCOMPARE(poiRemainingName(QStringLiteral("Cafe CONTACT:PHONE telephone"), {decoded}),
             QStringLiteral("Cafe telephone"));
    QCOMPARE(poiRemainingName(QStringLiteral("Cafe CONTACT:PHONE"), {}), QStringLiteral("Cafe CONTACT:PHONE"));
    decoded.value = QString();
    QCOMPARE(poiRemainingName(QStringLiteral("Cafe CONTACT:PHONE"), {decoded}),
             QStringLiteral("Cafe CONTACT:PHONE"));
    decoded.value = QStringLiteral("");
    decoded.declaration.reset();
    QCOMPARE(poiRemainingName(QStringLiteral("CONTACT:PHONE"), {decoded}), QStringLiteral("CONTACT:PHONE"));
    // Text additional values may contain several semicolon-separated choices.
    const PoiCondition textCondition{QStringLiteral("wheelchair_yes"), QStringLiteral("wheelchair"),
                                     QStringLiteral("yes"), true};
    QVERIFY(textCondition.matchesAdditional(QStringLiteral("wheelchair"), QStringLiteral("no; YES ;limited")));
    QVERIFY(!textCondition.matchesAdditional(QStringLiteral("wheelchair"), QStringLiteral("no; yes please")));
    QVERIFY(!textCondition.matchesAdditional(QStringLiteral("other"), QStringLiteral("yes")));
    auto nonTextCondition = textCondition;
    nonTextCondition.textFallback = false;
    QVERIFY(!nonTextCondition.matchesAdditional(QStringLiteral("wheelchair"), QStringLiteral("yes")));
    QVERIFY(nonTextCondition.matchesAdditional(QStringLiteral("wheelchair_yes"), QStringLiteral("")));
    OsmAnd::Amenity place(nullptr);
    const auto now = QDateTime(QDate(2026, 12, 1), QTime(12, 0), QTimeZone::UTC);
    place.decodedValuesOverride.insert(QStringLiteral("opening_hours"), QStringLiteral("24/7"));
    QVERIFY(filter.conditions.matches(place, now));
    place.decodedValuesOverride.insert(QStringLiteral("wheelchair"), QStringLiteral("yes"));
    QVERIFY(!accessible.conditions.matches(place, now));
    place.decodedValuesOverride.insert(QStringLiteral("wheelchair_yes"), QStringLiteral(""));
    QVERIFY(accessible.conditions.matches(place, now));
    place.decodedValuesOverride.remove(QStringLiteral("wheelchair_yes"));
    place.decodedValuesOverride.insert(QStringLiteral("wheelchair"), QStringLiteral("no"));
    QVERIFY(!accessible.conditions.matches(place, now));
    place.decodedValuesOverride.insert(QStringLiteral("opening_hours"), QStringLiteral("Mo-Fr 10:00-14:00"));
    QVERIFY(!filter.conditions.matches(place, now));
    const auto invalid = MapSearch::readPluginFilters(QStringLiteral("example.filters"),
        QJsonArray{QJsonObject{{QStringLiteral("filterId"), QStringLiteral("same")},
                               {QStringLiteral("name"), QStringLiteral("First")},
                               {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")}},
                   QJsonObject{{QStringLiteral("filterId"), QStringLiteral("same")},
                               {QStringLiteral("name"), QStringLiteral("Duplicate")},
                               {QStringLiteral("acceptedTypes"), QStringLiteral("{\"shop\":null}")}},
                   QJsonObject{{QStringLiteral("filterId"), QStringLiteral("invalid")},
                               {QStringLiteral("name"), QStringLiteral("Invalid")},
                               {QStringLiteral("acceptedTypes"), QStringLiteral("not json")}}});
    QVERIFY(invalid);
    QCOMPARE(invalid->size(), 1);
    QCOMPARE(invalid->value(QStringLiteral("plugin:example.filters/same")).title, QStringLiteral("First"));

    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto storage = directory.filePath(QStringLiteral("packages"));
    const auto file = directory.filePath(QStringLiteral("winter.osf"));
    const auto manifest = QByteArrayLiteral(R"json({"version":3,"items":[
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
    const auto router = QByteArrayLiteral(R"xml(
        <osmand_routing_config defaultProfile="bicycle">
            <routingProfile name="bicycle" baseProfile="bicycle">
                <parameter id="avoid_ice" name="Avoid ice" type="boolean" default="true"/>
                <way attribute="access"><select value="1"/></way>
                <way attribute="speed"><select value="15" type="speed"/></way>
            </routingProfile>
        </osmand_routing_config>)xml");
    QVERIFY(RouteProvider::validatePluginRouters({{QStringLiteral("winter.xml"), router}}));
    QVERIFY(!RouteProvider::validatePluginRouters({
        {QStringLiteral("winter.xml"), QByteArrayLiteral(
            "<osmand_routing_config><parameter id=\"invalid\"/></osmand_routing_config>")}}));
    QVERIFY(writeBytes(file, MapDownloadFixtures::archiveBytes({
        {"winter.osf/items.json", manifest},
        {"winter.osf/routing/winter.xml", router},
        {"winter.osf/profile_winter.json", R"json({"default_metric_system":"MILES_AND_FEET"})json"}
    })));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto owner = QStringLiteral("example.winter");
    const auto routingId = QStringLiteral("plugin:example.winter/winter.xml/bicycle");
    const auto profileId = QStringLiteral("winter_bike");
    const auto filterId = QStringLiteral("plugin:example.winter/winter_shops");
    const auto hasFilter = [&filterId](const MapSearch &search) {
        const auto categories = search.categories();
        return std::any_of(categories.cbegin(), categories.cend(), [&filterId](const QVariant &entry) {
            const auto category = entry.toMap();
            return category.value(QStringLiteral("key")).toString() == filterId
                && category.value(QStringLiteral("title")).toString() == QStringLiteral("Winter shops");
        });
    };
    const auto entries = [](const ApplicationProfiles &profiles, const QString &id) {
        const auto allProfiles = profiles.profiles();
        return std::count_if(allProfiles.cbegin(), allProfiles.cend(), [&id](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("id")).toString() == id;
        });
    };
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
        waitForLayers(window);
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
    waitForLayers(window);
    QTRY_VERIFY(map->mapAvailable());
    const auto tap = [window, touch](QQuickItem *target) {
        const auto position = sceneCenter(target);
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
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
    tap(approximate);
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
    tap(selector);
    auto *popup = selector->property("popup").value<QObject *>();
    QTRY_VERIFY(popup && popup->property("visible").toBool());
    auto *contentItem = popup->property("contentItem").value<QQuickItem *>();
    QVERIFY(contentItem);
    QQuickItem *pluginChoice = nullptr;
    const auto findChoice = [&](auto &&self, QQuickItem *entry) -> void {
        if (entry->property("index").isValid() && entry->property("index").toInt() == pluginIndex
            && entry->isVisible() && entry->width() > 0 && entry->height() > 0)
            pluginChoice = entry;
        for (auto *child : entry->childItems())
            self(self, child);
    };
    QTRY_VERIFY(([&] { findChoice(findChoice, contentItem); return pluginChoice != nullptr; })());
    tap(pluginChoice);
    QTRY_COMPARE(selector->property("currentValue").toString(), profileId);
    QTRY_VERIFY_WITH_TIMEOUT(!measurement->approximating(), 30000);
    QVERIFY2(measurement->approximationPreview(), qPrintable(measurement->approximationError()));
    QCOMPARE(measurement->points(), originalMeasurementPoints);
    saveScreenshot(window, QStringLiteral("phone-measurement-plugin-profile.png"));
    auto *cancel = sceneItem(window->contentItem(), QStringLiteral("cancelApproximation"));
    QVERIFY(cancel && cancel->isVisible());
    tap(cancel);
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QCOMPARE(measurement->points(), originalMeasurementPoints);
    QVERIFY(QMetaObject::invokeMethod(window, "stopMeasurement"));
    waitForLayers(window);
    auto *quickActions = sceneItem(window->contentItem(), QStringLiteral("quickActionsButton"));
    QTRY_VERIFY(quickActions && quickActions->isVisible() && quickActions->isEnabled());
    tap(quickActions);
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
    tap(packageAction());
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    waitForLayers(window);
    auto *currentPage = layers->property("currentItem").value<QObject *>();
    QVERIFY(currentPage);
    QCOMPARE(currentPage->property("search").value<MapSearch *>(), map->search());
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchCategories")));
    tap(sceneItem(window->contentItem(), QStringLiteral("searchCategories")));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchCategory-") + filterId));
    map->search()->setCategory({});
    tap(sceneItem(window->contentItem(), QStringLiteral("searchCategory-") + filterId));
    QTRY_COMPARE(map->search()->category(), filterId);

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

    MapView map;
    map.search()->setSettings(settings);
    ApplicationProfiles profiles(settings);
    PluginPackages restored(storage);
    restored.restoreEnabledStyles(map, settings, nullptr, &profiles);
    QVERIFY2(restored.error().isEmpty(), qPrintable(restored.error()));
    QCOMPARE(entries(profiles, profileId), 1);
    QCOMPARE(profiles.active(), profileId);
    QCOMPARE(profiles.routingProfile(), routingId);
    QCOMPARE(profiles.distanceUnit(), UnitFormatter::KilometersMeters);
    MeasureRoute measurement;
    measurement.setApplicationProfiles(&profiles);
    measurement.setPluginPackages(&restored);
    measurement.setRoutingMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))});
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
    RouteProvider::setPluginRouters(owner, {{QStringLiteral("winter.xml"), router}});
    QVERIFY(!measurement.applyApproximation());
    QCOMPARE(measurement.points(), originalPoints);
    QVERIFY(measurement.previewApproximation(profileId, 100));
    RouteProvider::setPluginRouters(owner, {{QStringLiteral("winter.xml"), router}});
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
    QVERIFY(hasFilter(*map.search()));
    QVERIFY(map.search()->poiQuery(filterId)->conditions.openNow);
    QCOMPARE(map.search()->poiQuery(filterId)->conditions.groups.value(QStringLiteral("wheelchair_accessibility")).size(), 1);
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
    const auto key = restored.packages().first().toMap().value(QStringLiteral("key")).toString();
    QVERIFY(restored.setStylePluginEnabled(owner, false));
    const auto changedFilterId = QStringLiteral("plugin:example.winter/winter_gear");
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

void MapViewTest::managesPackagedSqliteRasterSources()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto database = directory.filePath(QStringLiteral("standalone.sqlitedb"));
    QImage tile(256, 256, QImage::Format_RGB32);
    tile.fill(Qt::cyan);
    QByteArray png;
    QBuffer imageBuffer(&png);
    QVERIFY(imageBuffer.open(QIODevice::WriteOnly));
    QVERIFY(tile.save(&imageBuffer, "PNG"));
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("packaged-raster-test"));
        db.setDatabaseName(database);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE info(title, tilenumbering, minzoom, maxzoom, inverted_y, tilesize)")));
        QVERIFY(query.exec(QStringLiteral("INSERT INTO info VALUES('Offline tiles', 'simple', 1, 18, 1, 256)")));
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE tiles(x, y, z, s, image, time, PRIMARY KEY(x,y,z,s))")));
        query.prepare(QStringLiteral("INSERT INTO tiles VALUES(?, ?, ?, 0, ?, 0)"));
        query.addBindValue(1);
        query.addBindValue(1);
        query.addBindValue(2);
        query.addBindValue(png);
        QVERIFY(query.exec());
    }
    QSqlDatabase::removeDatabase(QStringLiteral("packaged-raster-test"));
    QFile input(database);
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto bytes = input.readAll();
    const auto manifest = QByteArrayLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.sqlite","name":{"":"Tiles"}},)"
        R"({"type":"MAP_SOURCES","pluginId":"example.sqlite","items":[{"name":"Offline tiles","sql":true}]},)"
        R"({"type":"FILE","pluginId":"example.sqlite","subtype":"tiles_map","file":"tiles/Offline tiles.sqlitedb"}]})");
    const auto emptyDatabase = directory.filePath(QStringLiteral("empty.sqlitedb"));
    QVERIFY(QFile::copy(database, emptyDatabase));
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("empty-package-raster"));
        db.setDatabaseName(emptyDatabase);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("DELETE FROM tiles")));
    }
    QSqlDatabase::removeDatabase(QStringLiteral("empty-package-raster"));
    QFile emptyInput(emptyDatabase);
    QVERIFY(emptyInput.open(QIODevice::ReadOnly));
    const auto emptyPackage = directory.filePath(QStringLiteral("empty.osf"));
    QVERIFY(writeBytes(emptyPackage, MapDownloadFixtures::archiveBytes({{"items.json", manifest},
        {"tiles/Offline tiles.sqlitedb", emptyInput.readAll()}})));
    const auto emptyStorage = directory.filePath(QStringLiteral("empty-package"));
    QSettings emptySettings(directory.filePath(QStringLiteral("empty-package.ini")), QSettings::IniFormat);
    QUrl emptyIdentity;
    {
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
            window->showMaximized();
        QVERIFY(window && QTest::qWaitForWindowActive(window));
        auto *map = window->findChild<MapView *>();
        QVERIFY(map);
        PluginPackages plugins(emptyStorage);
        plugins.restoreEnabledStyles(*map, emptySettings);
        MapSession session(*map, emptySettings);
        QVERIFY(plugins.importPackage(QUrl::fromLocalFile(emptyPackage)));
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
        QCOMPARE(map->pluginRasterSources().size(), 1);
        emptyIdentity = map->pluginRasterSources().first().toMap().value(QStringLiteral("url")).toUrl();
        const QPointF location(24.159547, 56.92607);
        map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, location, 12);
        QTRY_COMPARE(map->zoom(), 12);
        QTRY_VERIFY(map->mapAvailable());
        QTRY_VERIFY(QLineF(map->center(), location).length() < 0.00005);
        auto *configure = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
        QVERIFY(configure && QMetaObject::invokeMethod(configure, "trigger"));
        waitForLayers(window);
        const auto item = [window](const char *name) {
            return sceneItem(window->contentItem(), QString::fromLatin1(name));
        };
        auto *touch = QTest::createTouchDevice();
        const auto tap = [window, touch](QQuickItem *control) {
            const auto center = sceneCenter(control);
            QTest::touchEvent(window, touch).press(0, center, window);
            QTest::touchEvent(window, touch).release(0, center, window);
        };
        QTRY_VERIFY(item("localRasterSource") && item("localRasterSource")->isVisible());
        tap(item("localRasterSource"));
        QTRY_VERIFY(item("downloadedRasterSource") && item("downloadedRasterSource")->isVisible());
        QTest::qWait(500);
        tap(item("downloadedRasterSource"));
        QTRY_COMPARE(map->localRasterSource(MapView::BaseRaster), emptyIdentity);
        QTRY_COMPARE(map->mapSource(), MapView::LocalRaster);
        auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
        QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
        waitForLayers(window);
        QTRY_VERIFY(map->mapAvailable());
        QTRY_VERIFY(QLineF(map->center(), location).length() < 0.00005);
        QCOMPARE(map->zoom(), 12);
        const auto corrupt = directory.filePath(QStringLiteral("corrupt-empty-test.sqlitedb"));
        QVERIFY(QFile::copy(database, corrupt));
        {
            auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("corrupt-empty-test"));
            db.setDatabaseName(corrupt);
            QVERIFY(db.open());
            QSqlQuery query(db);
            QVERIFY(query.exec(QStringLiteral("UPDATE tiles SET image=X'00'")));
        }
        QSqlDatabase::removeDatabase(QStringLiteral("corrupt-empty-test"));
        QVERIFY(!map->setLocalRasterSource(MapView::BaseRaster, QUrl::fromLocalFile(corrupt)));
        QCOMPARE(map->localRasterSource(MapView::BaseRaster), emptyIdentity);
        QCOMPARE(map->mapSource(), MapView::LocalRaster);
        QTest::qWait(100);
        QVERIFY(QLineF(map->center(), location).length() < 0.00005);
        QCOMPARE(map->zoom(), 12);
        saveScreenshot(window, QStringLiteral("phone-plugin-empty-sqlite.png"));
        emptySettings.sync();
    }
    {
        MapView map;
        PluginPackages plugins(emptyStorage);
        plugins.restoreEnabledStyles(map, emptySettings);
        MapSession session(map, emptySettings);
        QCOMPARE(map.localRasterSource(MapView::BaseRaster), emptyIdentity);
        QCOMPARE(map.mapSource(), MapView::LocalRaster);
    }
    const auto package = directory.filePath(QStringLiteral("tiles.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest},
        {"tiles/Offline tiles.sqlitedb", bytes}})));
    auto stringSqlManifest = manifest;
    stringSqlManifest.replace("\"sql\":true", "\"sql\":\"TrUe\"");
    const auto stringSqlPackage = directory.filePath(QStringLiteral("string-sql.osf"));
    QVERIFY(writeBytes(stringSqlPackage, MapDownloadFixtures::archiveBytes({{"items.json", stringSqlManifest},
        {"tiles/Offline tiles.sqlitedb", bytes}})));
    // Android stores BigPlanet zoom as 17 - logical zoom, with x and y unchanged.
    QTcpServer tileServer;
    QVERIFY(tileServer.listen(QHostAddress::LocalHost));
    const auto bigDatabase = directory.filePath(QStringLiteral("bigplanet.sqlitedb"));
    QVERIFY(QFile::copy(database, bigDatabase));
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("bigplanet-raster-test"));
        db.setDatabaseName(bigDatabase);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("UPDATE info SET tilenumbering='BigPlanet', minzoom=-1, maxzoom=16")));
        QVERIFY(query.exec(QStringLiteral("ALTER TABLE info ADD COLUMN url")));
        QVERIFY(query.prepare(QStringLiteral("UPDATE info SET url=?")));
        query.addBindValue(QStringLiteral("http://127.0.0.1:%1/{z}/{x}/{y}").arg(tileServer.serverPort()));
        QVERIFY(query.exec());
        QVERIFY(query.exec(QStringLiteral("UPDATE tiles SET z=17-z")));
    }
    QSqlDatabase::removeDatabase(QStringLiteral("bigplanet-raster-test"));
    QFile bigInput(bigDatabase);
    QVERIFY(bigInput.open(QIODevice::ReadOnly));
    const auto bigPackage = directory.filePath(QStringLiteral("bigplanet.osf"));
    QVERIFY(writeBytes(bigPackage, MapDownloadFixtures::archiveBytes({{"items.json", manifest},
        {"tiles/Offline tiles.sqlitedb", bigInput.readAll()}})));
    for (const auto &candidate : {package, bigPackage, stringSqlPackage}) {
        MapView map;
        const auto suffix = QFileInfo(candidate).baseName();
        QSettings isolatedSettings(directory.filePath(suffix + QStringLiteral("-lookup.ini")), QSettings::IniFormat);
        PluginPackages plugins(directory.filePath(suffix + QStringLiteral("-lookup-packages")));
        plugins.restoreEnabledStyles(map, isolatedSettings);
        QVERIFY(plugins.importPackage(QUrl::fromLocalFile(candidate)));
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
        QCOMPARE(map.pluginRasterSources().size(), 1);
        const auto path = map.pluginRasterSources().first().toMap().value(QStringLiteral("path")).toString();
        const auto source = LocalRasterSource::open(path);
        QVERIFY(source);
        OsmAnd::IRasterMapLayerProvider::Request request;
        request.zoom = OsmAnd::ZoomLevel(2);
        request.tileId.x = 1;
        request.tileId.y = 1;
        std::shared_ptr<OsmAnd::IMapDataProvider::Data> data;
        QVERIFY(source->obtainData(request, data));
        QVERIFY(data);
        ++request.tileId.y;
        QVERIFY(source->obtainData(request, data));
        QVERIFY(!data);
        QTest::qWait(100);
        QVERIFY(!tileServer.hasPendingConnections());
    }
    // The historical package used x == y, which cannot detect swapped axes.
    // Keep its schema, image and manifest, but move its stored tile to (1, 2).
    const auto asymmetricDatabase = directory.filePath(QStringLiteral("asymmetric.sqlitedb"));
    QVERIFY(QFile::copy(database, asymmetricDatabase));
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("asymmetric-package-raster"));
        db.setDatabaseName(asymmetricDatabase);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("UPDATE tiles SET y=2")));
    }
    QSqlDatabase::removeDatabase(QStringLiteral("asymmetric-package-raster"));
    QFile asymmetricInput(asymmetricDatabase);
    QVERIFY(asymmetricInput.open(QIODevice::ReadOnly));
    const auto asymmetricPackage = directory.filePath(QStringLiteral("asymmetric.osf"));
    QVERIFY(writeBytes(asymmetricPackage, MapDownloadFixtures::archiveBytes({{"items.json", manifest},
        {"tiles/Offline tiles.sqlitedb", asymmetricInput.readAll()}})));
    {
        MapView map;
        QSettings isolatedSettings(directory.filePath(QStringLiteral("asymmetric.ini")), QSettings::IniFormat);
        PluginPackages plugins(directory.filePath(QStringLiteral("asymmetric-packages")));
        plugins.restoreEnabledStyles(map, isolatedSettings);
        QVERIFY(plugins.importPackage(QUrl::fromLocalFile(asymmetricPackage)));
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
        QCOMPARE(map.pluginRasterSources().size(), 1);
        const auto path = map.pluginRasterSources().first().toMap().value(QStringLiteral("path")).toString();
        const auto source = LocalRasterSource::open(path);
        QVERIFY(source);
        OsmAnd::IRasterMapLayerProvider::Request request;
        request.zoom = OsmAnd::ZoomLevel(2);
        request.tileId.x = 1;
        request.tileId.y = 2;
        std::shared_ptr<OsmAnd::IMapDataProvider::Data> data;
        QVERIFY(source->obtainData(request, data));
        QVERIFY(data);
        request.tileId.x = 2;
        request.tileId.y = 1;
        QVERIFY(source->obtainData(request, data));
        QVERIFY(!data);
    }
    tile.fill(Qt::magenta);
    QByteArray updatedPng;
    QBuffer updatedBuffer(&updatedPng);
    QVERIFY(updatedBuffer.open(QIODevice::WriteOnly));
    QVERIFY(tile.save(&updatedBuffer, "PNG"));
    const auto updatedDatabase = directory.filePath(QStringLiteral("updated.sqlitedb"));
    QVERIFY(QFile::copy(database, updatedDatabase));
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("updated-raster-test"));
        db.setDatabaseName(updatedDatabase);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.prepare(QStringLiteral("UPDATE tiles SET image=?")));
        query.addBindValue(updatedPng);
        QVERIFY(query.exec());
    }
    QSqlDatabase::removeDatabase(QStringLiteral("updated-raster-test"));
    QFile updatedInput(updatedDatabase);
    QVERIFY(updatedInput.open(QIODevice::ReadOnly));
    const auto updatedPackage = directory.filePath(QStringLiteral("updated.osf"));
    QVERIFY(writeBytes(updatedPackage, MapDownloadFixtures::archiveBytes({{"items.json", manifest},
        {"tiles/Offline tiles.sqlitedb", updatedInput.readAll()}})));
    const auto badPackage = directory.filePath(QStringLiteral("bad.osf"));
    QVERIFY(writeBytes(badPackage, MapDownloadFixtures::archiveBytes({{"items.json", manifest},
        {"tiles/Offline tiles.sqlitedb", QByteArrayLiteral("not sqlite")}})));
    const auto badStringSqlPackage = directory.filePath(QStringLiteral("bad-string-sql.osf"));
    QVERIFY(writeBytes(badStringSqlPackage, MapDownloadFixtures::archiveBytes({{"items.json", stringSqlManifest},
        {"tiles/Offline tiles.sqlitedb", QByteArrayLiteral("not sqlite")}})));
    const auto missingPackage = directory.filePath(QStringLiteral("missing.osf"));
    QVERIFY(writeBytes(missingPackage, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    const auto multiManifest = QByteArrayLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.sqlite","name":{"":"Tiles"}},)"
        R"({"type":"MAP_SOURCES","pluginId":"example.sqlite","items":[{"name":"Offline tiles","sql":true},{"name":"Second","sql":true}]},)"
        R"({"type":"FILE","pluginId":"example.sqlite","subtype":"tiles_map","file":"tiles/Offline tiles.sqlitedb"},)"
        R"({"type":"FILE","pluginId":"example.sqlite","subtype":"tiles_map","file":"tiles/Second.sqlitedb"}]})");
    const auto badMultiPackage = directory.filePath(QStringLiteral("bad-multi.osf"));
    QVERIFY(writeBytes(badMultiPackage, MapDownloadFixtures::archiveBytes({{"items.json", multiManifest},
        {"tiles/Offline tiles.sqlitedb", bytes}, {"tiles/Second.sqlitedb", QByteArrayLiteral("invalid database")}})));
    const auto styleManifest = QByteArrayLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.sqlite","name":{"":"Tiles"}},)"
        R"({"type":"MAP_SOURCES","pluginId":"example.sqlite","items":[{"name":"Offline tiles","sql":true}]},)"
        R"({"type":"FILE","pluginId":"example.sqlite","subtype":"tiles_map","file":"tiles/Offline tiles.sqlitedb"},)"
        R"({"type":"FILE","pluginId":"example.sqlite","subtype":"rendering_style","file":"rendering/broken.render.xml"}]})");
    const auto badStylePackage = directory.filePath(QStringLiteral("bad-style.osf"));
    QVERIFY(writeBytes(badStylePackage, MapDownloadFixtures::archiveBytes({{"items.json", styleManifest},
        {"tiles/Offline tiles.sqlitedb", bytes}, {"rendering/broken.render.xml", QByteArrayLiteral("not xml")}})));
    const auto noTileManifest = QByteArrayLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.sqlite","name":{"":"Tiles"}},)"
        R"({"type":"FILE","pluginId":"example.sqlite","subtype":"rendering_style","file":"rendering/valley.render.xml"}]})");
    const auto noTilePackage = directory.filePath(QStringLiteral("no-tiles.osf"));
    QVERIFY(writeBytes(noTilePackage, MapDownloadFixtures::archiveBytes({{"items.json", noTileManifest},
        {"rendering/valley.render.xml", valleyStyle}})));
    const auto storage = directory.filePath(QStringLiteral("packages"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    QString key;
    QUrl identity;
    {
        MapView map;
        QSettings badSettings(directory.filePath(QStringLiteral("bad-settings.ini")), QSettings::IniFormat);
        PluginPackages plugins(directory.filePath(QStringLiteral("bad-packages")));
        plugins.restoreEnabledStyles(map, badSettings);
        QVERIFY(plugins.importPackage(QUrl::fromLocalFile(badPackage)));
        QVERIFY(!plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true));
        QVERIFY(map.pluginRasterSources().isEmpty());
    }
    for (const auto &invalidPackage : {badMultiPackage, badStylePackage}) {
        MapView map;
        const auto caseDir = directory.filePath(QFileInfo(invalidPackage).baseName());
        QSettings isolatedSettings(caseDir + QStringLiteral(".ini"), QSettings::IniFormat);
        PluginPackages plugins(caseDir);
        plugins.restoreEnabledStyles(map, isolatedSettings);
        QVERIFY(plugins.importPackage(QUrl::fromLocalFile(invalidPackage)));
        const auto sentinel = QDir(caseDir).filePath(QStringLiteral("user-owned.sqlitedb"));
        QVERIFY(writeBytes(sentinel, bytes));
        QVERIFY(!plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true));
        QVERIFY(map.pluginRasterSources().isEmpty());
        QFile retained(sentinel);
        QVERIFY(retained.open(QIODevice::ReadOnly));
        QCOMPARE(retained.readAll(), bytes);
        QVERIFY(QDir(caseDir).entryList({QStringLiteral(".raster-*.sqlitedb")},
            QDir::Files | QDir::Hidden).isEmpty());
    }
    {
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        if (window && qEnvironmentVariableIsSet("OSMLIN_TEST_MAXIMIZE"))
            window->showMaximized();
        QVERIFY(window && QTest::qWaitForWindowActive(window));
        auto *map = window->findChild<MapView *>();
        QVERIFY(map);
        QSettings renderSettings(directory.filePath(QStringLiteral("render-settings.ini")), QSettings::IniFormat);
        PluginPackages plugins(directory.filePath(QStringLiteral("render-packages")));
        plugins.restoreEnabledStyles(*map, renderSettings);
        QVERIFY(plugins.importPackage(QUrl::fromLocalFile(package)));
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
        QCOMPARE(map->pluginRasterSources().size(), 1);
        const auto url = map->pluginRasterSources().first().toMap().value(QStringLiteral("url")).toUrl();
        auto *configure = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
        QVERIFY(configure && QMetaObject::invokeMethod(configure, "trigger"));
        waitForLayers(window);
        const auto item = [window](const char *name) {
            return sceneItem(window->contentItem(), QString::fromLatin1(name));
        };
        auto *touch = QTest::createTouchDevice();
        const auto tap = [window, touch](QQuickItem *control) {
            const auto center = sceneCenter(control);
            QTest::touchEvent(window, touch).press(0, center, window);
            QTest::touchEvent(window, touch).release(0, center, window);
        };
        QTRY_VERIFY(item("localRasterSource") && item("localRasterSource")->isVisible());
        tap(item("localRasterSource"));
        QTRY_VERIFY(item("downloadedRasterSource") && item("downloadedRasterSource")->isVisible());
        // Let the modal dialog finish its opening transition before deriving the touch point.
        QTest::qWait(500);
        tap(item("downloadedRasterSource"));
        QTRY_COMPARE(map->localRasterSource(MapView::BaseRaster), url);
        QTRY_COMPARE(map->mapSource(), MapView::LocalRaster);
        auto *close = window->findChild<QObject *>(QStringLiteral("closeConfigureMap"));
        QVERIFY(close && QMetaObject::invokeMethod(close, "trigger"));
        waitForLayers(window);
        QTRY_VERIFY(map->mapAvailable() && showsTrack(mapImage(window), qRgb(0, 255, 255)));
        saveScreenshot(window, QStringLiteral("phone-plugin-sqlite-raster.png"));
        QVERIFY(map->setLocalRasterSource(MapView::OverlayRaster, url));
        const auto key = plugins.packages().first().toMap().value(QStringLiteral("key")).toString();
        const auto activePath = map->pluginRasterSources().first().toMap().value(QStringLiteral("path")).toString();
        QVERIFY(QFile::exists(activePath));
        QVERIFY(!plugins.updatePackage(key, QUrl::fromLocalFile(badPackage)));
        QCOMPARE(map->localRasterSource(MapView::BaseRaster), url);
        QVERIFY(QFile::exists(activePath));
        QTRY_VERIFY(showsTrack(mapImage(window), qRgb(0, 255, 255)));
        QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), false));
        QVERIFY(!QFile::exists(activePath));
        QVERIFY(!plugins.updatePackage(key, QUrl::fromLocalFile(badPackage)));
        QVERIFY(!plugins.updatePackage(key, QUrl::fromLocalFile(badStringSqlPackage)));
        QVERIFY(!plugins.updatePackage(key, QUrl::fromLocalFile(missingPackage)));
        QVERIFY(!plugins.updatePackage(key, QUrl::fromLocalFile(badMultiPackage)));
        QVERIFY(!plugins.updatePackage(key, QUrl::fromLocalFile(badStylePackage)));
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
        QVERIFY(map->setLocalRasterSource(MapView::BaseRaster, url));
        map->setMapSource(MapView::LocalRaster);
        QTRY_VERIFY(showsTrack(mapImage(window), qRgb(0, 255, 255)));
        QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), false));
        QVERIFY2(plugins.updatePackage(key, QUrl::fromLocalFile(updatedPackage)), qPrintable(plugins.error()));
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
        QCOMPARE(map->pluginRasterSources().first().toMap().value(QStringLiteral("url")).toUrl(), url);
        QCOMPARE(map->localRasterSource(MapView::BaseRaster), url);
        QCOMPARE(map->localRasterSource(MapView::OverlayRaster), url);
        QCOMPARE(map->mapSource(), MapView::LocalRaster);
        QTRY_VERIFY(map->mapAvailable() && showsTrack(mapImage(window), qRgb(255, 0, 255)));
        saveScreenshot(window, QStringLiteral("phone-plugin-sqlite-updated.png"));
    }
    {
        MapView map;
        PluginPackages plugins(storage);
        plugins.restoreEnabledStyles(map, settings);
        MapSession session(map, settings, nullptr);
        QVERIFY(plugins.importPackage(QUrl::fromLocalFile(package)));
        key = plugins.packages().first().toMap().value(QStringLiteral("key")).toString();
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
        QCOMPARE(map.pluginRasterSources().size(), 1);
        identity = map.pluginRasterSources().first().toMap().value(QStringLiteral("url")).toUrl();
        QVERIFY(map.setLocalRasterSource(MapView::BaseRaster, identity));
        QVERIFY(map.setLocalRasterSource(MapView::OverlayRaster, identity));
        QVERIFY(map.setLocalRasterSource(MapView::UnderlayRaster, QUrl::fromLocalFile(database)));
        QVERIFY(!plugins.updatePackage(key, QUrl::fromLocalFile(package)));
        QVERIFY(!plugins.removePackage(key));
        settings.sync();
    }
    {
        MapView map;
        PluginPackages plugins(storage);
        plugins.restoreEnabledStyles(map, settings);
        MapSession session(map, settings, nullptr);
        QCOMPARE(map.localRasterSource(MapView::BaseRaster), identity);
        QCOMPARE(map.localRasterSource(MapView::OverlayRaster), identity);
        QCOMPARE(map.localRasterSource(MapView::UnderlayRaster), QUrl::fromLocalFile(database));
        QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), false));
        QVERIFY(map.localRasterSource(MapView::BaseRaster).isEmpty());
        QVERIFY(map.localRasterSource(MapView::OverlayRaster).isEmpty());
        QCOMPARE(map.suspendedPluginRasterSource(MapView::BaseRaster), identity);
        QCOMPARE(map.suspendedPluginRasterSource(MapView::OverlayRaster), identity);
        QVERIFY(map.pluginRasterSources().isEmpty());
        QCOMPARE(map.localRasterSource(MapView::UnderlayRaster), QUrl::fromLocalFile(database));
        QVERIFY(QFile::exists(database));
        QVERIFY(!plugins.updatePackage(key, QUrl::fromLocalFile(badPackage)));
        QVERIFY(!plugins.updatePackage(key, QUrl::fromLocalFile(missingPackage)));
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
        QCOMPARE(map.pluginRasterSources().first().toMap().value(QStringLiteral("url")).toUrl(), identity);
        QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), false));
        QVERIFY2(plugins.updatePackage(key, QUrl::fromLocalFile(package)), qPrintable(plugins.error()));
        QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
        QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), false));
        QVERIFY(plugins.removePackage(key));
        QVERIFY(QFile::exists(database));
    }
    {
        MapView map;
        PluginPackages plugins(storage);
        plugins.restoreEnabledStyles(map, settings);
        MapSession session(map, settings, nullptr);
        QCOMPARE(map.suspendedPluginRasterSource(MapView::BaseRaster), identity);
        QVERIFY(map.setLocalRasterSource(MapView::BaseRaster, QUrl::fromLocalFile(database)));
        QVERIFY(map.suspendedPluginRasterSource(MapView::BaseRaster).isEmpty());
        QVERIFY(QFile::exists(database));
    }
    {
        const auto caseDir = directory.filePath(QStringLiteral("restart-case"));
        QSettings prefs(directory.filePath(QStringLiteral("restart.ini")), QSettings::IniFormat);
        QString restartKey;
        {
            MapView map;
            map.setMapStyleDirectory(directory.filePath(QStringLiteral("restart-styles")));
            PluginPackages plugins(caseDir);
            plugins.restoreEnabledStyles(map, prefs);
            MapSession session(map, prefs);
            QVERIFY(plugins.importPackage(QUrl::fromLocalFile(package)));
            restartKey = plugins.packages().first().toMap().value(QStringLiteral("key")).toString();
            QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
            QVERIFY(map.setLocalRasterSource(MapView::BaseRaster, identity));
            QVERIFY(map.setLocalRasterSource(MapView::OverlayRaster, identity));
            map.setMapSource(MapView::LocalRaster);
            QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), false));
            QCOMPARE(map.suspendedPluginRasterSource(MapView::BaseRaster), identity);
            map.setMapSource(static_cast<MapView::MapSource>(-1));
            QCOMPARE(map.suspendedPluginRasterSource(MapView::BaseRaster), identity);
            map.setMapSource(MapView::OnlineRaster);
            QCOMPARE(map.suspendedPluginRasterSource(MapView::BaseRaster), identity);
            QVERIFY(map.suspendedPluginBaseActive());
            QVERIFY(plugins.updatePackage(restartKey, QUrl::fromLocalFile(updatedPackage)));
            prefs.sync();
        }
        {
            MapView map;
            map.setMapStyleDirectory(directory.filePath(QStringLiteral("restart-styles")));
            PluginPackages plugins(caseDir);
            plugins.restoreEnabledStyles(map, prefs);
            MapSession session(map, prefs);
            QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
            QCOMPARE(map.localRasterSource(MapView::BaseRaster), identity);
            QCOMPARE(map.localRasterSource(MapView::OverlayRaster), identity);
            QCOMPARE(map.mapSource(), MapView::LocalRaster);
            QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), false));
            QVERIFY(map.setLocalRasterSource(MapView::BaseRaster, QUrl::fromLocalFile(database)));
            QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
            QCOMPARE(map.localRasterSource(MapView::BaseRaster), QUrl::fromLocalFile(database));
            QCOMPARE(map.localRasterSource(MapView::OverlayRaster), identity);
            QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), false));
            QVERIFY2(plugins.updatePackage(restartKey, QUrl::fromLocalFile(noTilePackage)), qPrintable(plugins.error()));
            QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.sqlite"), true), qPrintable(plugins.error()));
            QVERIFY(map.pluginRasterSources().isEmpty());
            QVERIFY(map.localRasterSource(MapView::OverlayRaster).isEmpty());
            QVERIFY(map.suspendedPluginRasterSource(MapView::OverlayRaster).isEmpty());
            QCOMPARE(map.localRasterSource(MapView::BaseRaster), QUrl::fromLocalFile(database));
            QVERIFY(QFile::exists(database));
        }
    }
}

void MapViewTest::activatesAndroidPluginRasterSources()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QImage tile(256, 256, QImage::Format_RGB32);
    tile.fill(Qt::cyan);
    QByteArray png;
    QBuffer imageBuffer(&png);
    QVERIFY(imageBuffer.open(QIODevice::WriteOnly) && tile.save(&imageBuffer, "PNG"));
    QList<QByteArray> requests;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        while (server.hasPendingConnections()) {
            auto *socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket, header = QByteArray()]() mutable {
                header += socket->readAll();
                if (!header.contains("\r\n\r\n"))
                    return;
                requests.append(header);
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nConnection: close\r\nContent-Length: "
                              + QByteArray::number(png.size()) + "\r\n\r\n" + png);
                socket->disconnectFromHost();
            });
        }
    });
    const auto storage = directory.filePath(QStringLiteral("packages"));
    const auto styles = directory.filePath(QStringLiteral("styles"));
    const auto sourcesFile = directory.filePath(QStringLiteral("sources.xml"));
    const auto cache = directory.filePath(QStringLiteral("cache"));
    const auto package = directory.filePath(QStringLiteral("raster.osf"));
    QVERIFY(writeBytes(sourcesFile, QByteArrayLiteral(
        R"(<tile_sources><tile_source name="Valley" url_template="https://example.org/{z}/{x}/{y}.png"/></tile_sources>)")));
    const auto manifest = QByteArrayLiteral(
        R"({"version":3,"items":[)"
        R"({"type":"PLUGIN","pluginId":"example.layers","name":{"":"Valley layers"}},)"
        R"({"type":"FILE","pluginId":"example.layers","subtype":"rendering_style","file":"rendering/valley.render.xml"},)"
        R"({"type":"MAP_SOURCES","pluginId":"example.layers","file":"map_sources.json"},)"
        R"({"type":"MAP_SOURCES","pluginId":"example.layers","file":"missing-sources.json"},)"
        R"({"type":"MAP_SOURCES","pluginId":"example.layers","items":[)"
        R"({"name":"Contours","url":"https://example.net/{0}/{1}/{2}.png","minZoom":2,"maxZoom":16}]}]})");
    const auto raster = QByteArray(
        R"({"items":[{"name":"Unsupported database","sql":true},)"
        R"({"name":"Online database","sql":true,"url":"http://127.0.0.1:PORT/{0}/{1}/{2}.png","minZoom":2,"maxZoom":17,"inversiveZoom":true},)"
        R"({"name":"Valley","url":"https://example.net/{0}/{1}/{2}.png","minZoom":3,"maxZoom":17,"tileSize":256,"timesupported":"TRUE","ellipsoid":"TrUe","inverted_y":"TRUE","expire":"3600001"},)"
        R"({"name":"Invalid","url":"file:///bad"}]})").replace("PORT", QByteArray::number(server.serverPort()));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest},
        {"map_sources.json", raster}, {"rendering/valley.render.xml", valleyStyle}})));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto plugin = QStringLiteral("example.layers");
    const auto valley = QStringLiteral("Valley");
    const auto pluginValley = QStringLiteral("plugin:example.layers/Valley");
    const auto pluginContours = QStringLiteral("plugin:example.layers/Contours");
    const auto pluginDatabase = QStringLiteral("plugin:example.layers/Online%20database");
    {
        OnlineRasterSources expirySources(sourcesFile, cache);
        const auto definitions = QByteArrayLiteral(
            R"({"items":[{"name":"Bad expiry","url":"https://example.net/{0}/{1}/{2}.png","timesupported":true,"expire":"invalid"},)"
            R"({"name":"Minutes","url":"https://example.net/{0}/{1}/{2}.png","timesupported":true,"expire":"2.9"},)"
            R"({"name":"Exponent","url":"https://example.net/{0}/{1}/{2}.png","timesupported":true,"expire":"3.600001e6"},)"
            R"({"name":"Huge","url":"https://example.net/{0}/{1}/{2}.png","timesupported":true,"expire":"1e30"},)"
            R"({"name":"Fraction","url":"https://example.net/{0}/{1}/{2}.png","timesupported":true,"expire":2.9},)"
            R"({"name":"Negative","url":"https://example.net/{0}/{1}/{2}.png","timesupported":true,"expire":-2},)"
            R"({"name":"Zero","url":"https://example.net/{0}/{1}/{2}.png","timesupported":true,"expire":0},)"
            R"({"name":"Disabled","url":"https://example.net/{0}/{1}/{2}.png","timesupported":false,"expire":2}]})");
        const auto expiryPackage = directory.filePath(QStringLiteral("expiry.osf"));
        const auto expiryManifest = QByteArrayLiteral(
            R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.layers","name":{"":"Expiry"}},)"
            R"({"type":"MAP_SOURCES","pluginId":"example.layers","file":"expiry.json"}]})");
        QVERIFY(writeBytes(expiryPackage, MapDownloadFixtures::archiveBytes(
            {{"items.json", expiryManifest}, {"expiry.json", definitions}})));
        QSettings expirySettings(directory.filePath(QStringLiteral("expiry-settings.ini")), QSettings::IniFormat);
        MapView expiryMap;
        PluginPackages expiryPackages(directory.filePath(QStringLiteral("expiry-packages")));
        expiryPackages.restoreEnabledStyles(expiryMap, expirySettings, &expirySources);
        QVERIFY2(expiryPackages.importPackage(QUrl::fromLocalFile(expiryPackage)), qPrintable(expiryPackages.error()));
        QVERIFY2(expiryPackages.setStylePluginEnabled(plugin, true), qPrintable(expiryPackages.error()));
        QVERIFY(expirySources.provider(QStringLiteral("plugin:example.layers/Bad%20expiry")));
        QCOMPARE(expirySources.provider(QStringLiteral("plugin:example.layers/Bad%20expiry"))->_tileSource->expirationTimeMillis, -1L);
        QVERIFY(expirySources.provider(QStringLiteral("plugin:example.layers/Minutes")));
        QCOMPARE(expirySources.provider(QStringLiteral("plugin:example.layers/Minutes"))->_tileSource->expirationTimeMillis, 120000L);
        QVERIFY(expirySources.provider(QStringLiteral("plugin:example.layers/Exponent")));
        QCOMPARE(expirySources.provider(QStringLiteral("plugin:example.layers/Exponent"))->_tileSource->expirationTimeMillis, 3600001L);
        QVERIFY(expirySources.provider(QStringLiteral("plugin:example.layers/Huge")));
        QCOMPARE(expirySources.provider(QStringLiteral("plugin:example.layers/Huge"))->_tileSource->expirationTimeMillis, std::numeric_limits<long>::max());
        QVERIFY(expirySources.provider(QStringLiteral("plugin:example.layers/Fraction")));
        QCOMPARE(expirySources.provider(QStringLiteral("plugin:example.layers/Fraction"))->_tileSource->expirationTimeMillis, 120000L);
        // Identical URL and expiry must not collapse distinct source IDs into one cache.
        const auto minutes = expirySources.provider(QStringLiteral("plugin:example.layers/Minutes"));
        const auto fraction = expirySources.provider(QStringLiteral("plugin:example.layers/Fraction"));
        QVERIFY(minutes && fraction);
        QCOMPARE(minutes->_tileSource->urlToLoad, fraction->_tileSource->urlToLoad);
        QCOMPARE(QFileInfo(minutes->localCachePath).absolutePath(), QDir(cache).absolutePath());
        QCOMPARE(QFileInfo(fraction->localCachePath).absolutePath(), QDir(cache).absolutePath());
        QVERIFY(QDir(minutes->localCachePath).absolutePath() != QDir(fraction->localCachePath).absolutePath());
        QVERIFY(expirySources.provider(QStringLiteral("plugin:example.layers/Negative")));
        QCOMPARE(expirySources.provider(QStringLiteral("plugin:example.layers/Negative"))->_tileSource->expirationTimeMillis, -2L);
        QVERIFY(expirySources.provider(QStringLiteral("plugin:example.layers/Zero")));
        QCOMPARE(expirySources.provider(QStringLiteral("plugin:example.layers/Zero"))->_tileSource->expirationTimeMillis, 0L);
        QVERIFY(expirySources.provider(QStringLiteral("plugin:example.layers/Disabled")));
        QCOMPARE(expirySources.provider(QStringLiteral("plugin:example.layers/Disabled"))->_tileSource->expirationTimeMillis, -1L);
    }
    {
        MapView map;
        map.setMapStyleDirectory(styles);
        OnlineRasterSources sources(sourcesFile, cache);
        PluginPackages packages(storage);
        packages.restoreEnabledStyles(map, settings, &sources);
        QVERIFY(sources.provider(valley));
        QVERIFY2(packages.importPackage(QUrl::fromLocalFile(package)), qPrintable(packages.error()));
        QVERIFY(!packages.importPackage(QUrl::fromLocalFile(package)));
        QCOMPARE(sources.rowCount(), 1);
        QVERIFY(!sources.provider(pluginValley));
        QVERIFY2(packages.setStylePluginEnabled(plugin, true), qPrintable(packages.error()));
        QCOMPARE(sources.rowCount(), 4);
        QVERIFY(sources.provider(pluginValley));
        QCOMPARE(sources.provider(pluginValley)->_tileSource->expirationTimeMillis, 3600001L);
        QVERIFY(sources.provider(pluginValley)->_tileSource->ellipticYTile);
        QVERIFY(sources.provider(pluginValley)->_tileSource->invertedYTile);
        QVERIFY(sources.provider(pluginContours));
        QVERIFY(sources.provider(pluginDatabase));
        QVERIFY(sources.provider(pluginValley) != sources.provider(valley));
        QVERIFY(map.setMapAppearance(QStringLiteral("valley"), 100, 100));
    }

    OnlineRasterSources sources(sourcesFile, cache, QUrl::fromLocalFile(sourcesFile));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("onlineRasterSources"), QVariant::fromValue(&sources)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->setMapStyleDirectory(styles);
    PluginPackages restored(storage);
    restored.restoreEnabledStyles(*map, settings, &sources);
    QVERIFY2(restored.error().isEmpty(), qPrintable(restored.error()));
    QCOMPARE(sources.rowCount(), 4);
    QCOMPARE(sources.provider(pluginValley)->_tileSource->expirationTimeMillis, 3600001L);
    QVERIFY(sources.provider(pluginValley)->_tileSource->ellipticYTile);
    QVERIFY(sources.provider(pluginValley)->_tileSource->invertedYTile);
    auto *configure = window->findChild<QObject *>(QStringLiteral("configureMapAction"));
    QVERIFY(configure && QMetaObject::invokeMethod(configure, "trigger"));
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const QString &name) {
        return sceneItem(window->contentItem(), name);
    };
    const auto tap = [window, touch](QQuickItem *control, int id) {
        const auto center = sceneCenter(control);
        QTest::touchEvent(window, touch).press(id, center, window);
        QTest::touchEvent(window, touch).release(id, center, window);
    };
    const auto baseRow = QStringLiteral("onlineRasterSource");
    const auto pluginRow = QStringLiteral("onlineRasterSource-") + pluginDatabase;
    QTRY_VERIFY(item(baseRow) && item(baseRow)->isVisible());
    tap(item(baseRow), 0);
    QTRY_VERIFY(item(pluginRow) && item(pluginRow)->isVisible());
    saveScreenshot(window, QStringLiteral("phone-plugin-raster-sources.png"));
    tap(item(pluginRow), 1);
    QTRY_COMPARE(map->mapSource(), MapView::OnlineRaster);
    QCOMPARE(map->onlineRasterSource(MapView::BaseRaster), pluginDatabase);
    QCOMPARE(map->onlineBaseTitle(), QStringLiteral("Online database"));
    QTRY_VERIFY(!requests.isEmpty());
    QVERIFY(sources.provider(pluginDatabase));
    const auto cachePath = sources.provider(pluginDatabase)->localCachePath;
    QVERIFY(QDir(cachePath).absolutePath() != QDir(cache).absolutePath());
    QCOMPARE(QFileInfo(cachePath).absolutePath(), QDir(cache).absolutePath());
    const auto snapshotTiles = [&cachePath] {
        QMap<QString, QByteArray> result;
        QDirIterator it(cachePath, QStringList{QStringLiteral("*.tile")},
                        QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const auto path = it.next();
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly))
                return QMap<QString, QByteArray>{};
            const auto bytes = file.readAll();
            if (file.error() != QFileDevice::NoError || bytes.isEmpty())
                return QMap<QString, QByteArray>{};
            result.insert(QDir(cachePath).relativeFilePath(path), bytes);
        }
        return result;
    };
    QTRY_VERIFY(!snapshotTiles().isEmpty());
    auto beforeDisable = snapshotTiles();
    QTest::qWait(200);
    QTRY_VERIFY(([&] {
        const auto current = snapshotTiles();
        const bool stable = !current.isEmpty() && current == beforeDisable;
        beforeDisable = current;
        return stable;
    })());
    QVERIFY(!beforeDisable.isEmpty());
    const auto sentinel = QDir(cache).filePath(QStringLiteral("personal-sentinel/keep"));
    QVERIFY(QDir().mkpath(QFileInfo(sentinel).absolutePath()));
    QVERIFY(writeBytes(sentinel, QByteArrayLiteral("personal cache")));
    QVERIFY(map->setOnlineRasterSource(MapView::OverlayRaster, &sources, pluginContours));
    QVERIFY(map->setOnlineRasterSource(MapView::OverlayRaster, &sources, pluginDatabase));
    QCOMPARE(map->onlineRasterSource(MapView::OverlayRaster), pluginDatabase);
    QVERIFY(map->setOnlineRasterSource(MapView::UnderlayRaster, &sources, valley));
    QVERIFY(restored.setStylePluginEnabled(plugin, false));
    QCOMPARE(map->mapSource(), MapView::OfflineVector);
    QVERIFY(map->onlineRasterSource(MapView::BaseRaster).isEmpty());
    QVERIFY(map->onlineRasterSource(MapView::OverlayRaster).isEmpty());
    QCOMPARE(map->onlineRasterSource(MapView::UnderlayRaster), valley);
    QCOMPARE(sources.rowCount(), 1);
    QVERIFY(!sources.provider(pluginValley));
    QVERIFY(!sources.provider(pluginDatabase));
    const auto afterDisable = snapshotTiles();
    for (auto it = beforeDisable.cbegin(); it != beforeDisable.cend(); ++it) {
        QVERIFY2(afterDisable.contains(it.key()), qPrintable(it.key()));
        QCOMPARE(afterDisable.value(it.key()), it.value());
    }
    QVERIFY(sources.provider(valley));
    QFile personal(sentinel);
    QVERIFY(personal.open(QIODevice::ReadOnly));
    QCOMPARE(personal.readAll(), QByteArrayLiteral("personal cache"));
    personal.close();
    const auto key = restored.packages().first().toMap().value(QStringLiteral("key")).toString();
    const auto invalidUpdate = directory.filePath(QStringLiteral("invalid-update.osf"));
    QVERIFY(writeBytes(invalidUpdate, QByteArrayLiteral("invalid package")));
    QVERIFY(!restored.updatePackage(key, QUrl::fromLocalFile(invalidUpdate)));
    const auto invalidList = directory.filePath(QStringLiteral("invalid-list.osf"));
    QVERIFY(writeBytes(invalidList, MapDownloadFixtures::archiveBytes({{"items.json", manifest},
        {"map_sources.json", QByteArrayLiteral("{invalid")},
        {"rendering/valley.render.xml", valleyStyle}})));
    QVERIFY(!restored.updatePackage(key, QUrl::fromLocalFile(invalidList)));
    const auto oversizedList = directory.filePath(QStringLiteral("oversized-list.osf"));
    QVERIFY(writeBytes(oversizedList, MapDownloadFixtures::archiveBytes({{"items.json", manifest},
        {"map_sources.json", QByteArray(8 * 1024 * 1024 + 1, ' ')},
        {"rendering/valley.render.xml", valleyStyle}})));
    QVERIFY(!restored.updatePackage(key, QUrl::fromLocalFile(oversizedList)));
    QVERIFY(restored.setStylePluginEnabled(plugin, true));
    QVERIFY(sources.provider(pluginDatabase));
    QCOMPARE(sources.provider(pluginDatabase)->localCachePath, cachePath);
    const auto afterReenable = snapshotTiles();
    for (auto it = beforeDisable.cbegin(); it != beforeDisable.cend(); ++it) {
        QVERIFY2(afterReenable.contains(it.key()), qPrintable(it.key()));
        QCOMPARE(afterReenable.value(it.key()), it.value());
    }
    // Rejected updates must leave the original source usable by the map.
    QVERIFY(sources.install(pluginDatabase));
    QVERIFY(map->setOnlineRasterSource(MapView::BaseRaster, &sources, pluginDatabase));
    map->setMapSource(MapView::OnlineRaster);
    QCOMPARE(map->mapSource(), MapView::OnlineRaster);
    QCOMPARE(map->onlineRasterSource(MapView::BaseRaster), pluginDatabase);
    QCOMPARE(map->onlineBaseTitle(), QStringLiteral("Online database"));
    QCOMPARE(map->onlineRasterSource(MapView::UnderlayRaster), valley);
    QVERIFY(personal.open(QIODevice::ReadOnly));
    QCOMPARE(personal.readAll(), QByteArrayLiteral("personal cache"));
    personal.close();
    QVERIFY(restored.setStylePluginEnabled(plugin, false));
    QVERIFY(restored.updatePackage(key, QUrl::fromLocalFile(package)));
    QVERIFY(restored.setStylePluginEnabled(plugin, true));
    QVERIFY(sources.provider(pluginDatabase));
    QVERIFY(restored.setStylePluginEnabled(plugin, false));
    QVERIFY(restored.removePackage(key));
    QVERIFY(!sources.provider(pluginDatabase));
    QVERIFY(sources.provider(valley));
}

void MapViewTest::downloadsPluginFeedFont()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile input(QStringLiteral("/usr/share/fonts/urw-base35/URWBookman-Light.otf"));
    QVERIFY2(input.open(QIODevice::ReadOnly), "The OpenType fixture is required.");
    const auto good = input.readAll();
    QByteArray payload = MapDownloadFixtures::archiveBytes("font.otf", good, false);
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            if (!socket->canReadLine())
                return;
            const auto request = socket->readLine();
            socket->readAll();
            const auto feed = QByteArrayLiteral(R"({"fonts":[{"file":"font.otf.zip","url":"http://127.0.0.1:)")
                + QByteArray::number(server.serverPort()) + QByteArrayLiteral(R"(/font.zip"}]})");
            const auto body = request.startsWith("GET /index.json ") ? feed : payload;
            socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
    const auto manifest = QStringLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.font","name":{"":"Fonts"},"regionsJson":[)"
        R"({"path":"region","name":{"":"Region"},"type":"fonts","items-url":{"url":"http://127.0.0.1:%1/index.json",)"
        R"("format":"json","items-path":"fonts","mapping":{"filename":"@file","downloadurl":"@url"}}}]}]})")
        .arg(server.serverPort()).toUtf8();
    const auto package = directory.filePath(QStringLiteral("feed.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeBytes(catalog, MapDownloadFixtures::archiveBytes("index.xml", "<osmand_regions/>", true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")), QUrl::fromLocalFile(catalog));
    downloads.setSettings(settings);
    MapView map;
    PluginPackages plugins(directory.filePath(QStringLiteral("packages")));
    plugins.restoreEnabledStyles(map, settings, nullptr, nullptr, &downloads);
    QVERIFY(plugins.importPackage(QUrl::fromLocalFile(package)));
    QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.font"), true), qPrintable(plugins.error()));
    downloads.setCatalogType(int(MapCatalog::Type::Font));
    const auto name = QStringLiteral("plugin-%1-font.otf").arg(QString::fromLatin1(
        QCryptographicHash::hash(QByteArrayLiteral("plugin:example.font/region/font.otf.zip"),
                                 QCryptographicHash::Sha256).toHex().left(24)));
    QTRY_VERIFY(!downloads.itemDetails(name).isEmpty());
    downloads.download(name);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QFile installed(directory.filePath(QStringLiteral("maps/") + name));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    installed.close();
    payload = MapDownloadFixtures::archiveBytes("font.otf", "invalid", false);
    downloads.download(name);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.font"), false));
    QVERIFY(QFile::exists(installed.fileName()));
}

void MapViewTest::downloadsPluginFeedVoice()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile clip(QStringLiteral(OSMLIN_VOICE_TEST_OGG));
    QVERIFY(clip.open(QIODevice::ReadOnly));
    const auto audio = clip.readAll();
    QVERIFY(!audio.isEmpty());
    const auto voicePackage = [](const QByteArray &audio) {
        return MapDownloadFixtures::archiveBytes({{"en_tts.js", "function setMode(m){} function setMetricConst(m){} "
                                                               "function turn(){return 'turn.ogg';}"},
                                                  {"turn.ogg", audio}});
    };
    const auto good = voicePackage(audio);
    QByteArray payload = good;
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            if (!socket->canReadLine())
                return;
            const auto request = socket->readLine();
            socket->readAll();
            const auto feed = QByteArrayLiteral(R"({"voice":[{"file":"en_0.voice.zip","url":"http://127.0.0.1:)")
                + QByteArray::number(server.serverPort()) + QByteArrayLiteral(R"(/voice.zip"}]})");
            const auto body = request.startsWith("GET /index.json ") ? feed : payload;
            socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
    const auto manifest = QStringLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.voice","name":{"":"Voices"},"regionsJson":[)"
        R"({"path":"region","name":{"":"Region"},"type":"voice","items-url":{"url":"http://127.0.0.1:%1/index.json",)"
        R"("format":"json","items-path":"voice","mapping":{"filename":"@file","downloadurl":"@url"}}}]}]})")
        .arg(server.serverPort()).toUtf8();
    const auto package = directory.filePath(QStringLiteral("feed.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeBytes(catalog, MapDownloadFixtures::archiveBytes("index.xml", "<osmand_regions/>", true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const auto independent = MapDownloadFixtures::archiveBytes({
        {"de_tts.js", "function turn(){return 'turn.ogg';}"}, {"turn.ogg", "independent"}});
    QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("maps"))));
    const auto independentPath = directory.filePath(QStringLiteral("maps/de_0.voice.zip"));
    QVERIFY(writeBytes(independentPath, independent));
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")), QUrl::fromLocalFile(catalog));
    downloads.setSettings(settings);
    MapView map;
    PluginPackages plugins(directory.filePath(QStringLiteral("packages")));
    plugins.restoreEnabledStyles(map, settings, nullptr, nullptr, &downloads);
    QVERIFY(plugins.importPackage(QUrl::fromLocalFile(package)));
    QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.voice"), true), qPrintable(plugins.error()));
    downloads.setCatalogType(int(MapCatalog::Type::Voice));
    const auto name = QStringLiteral("en_0.voice.zip");
    QTRY_VERIFY(!downloads.itemDetails(name).isEmpty());
    RecordedVoice player(directory.filePath(QStringLiteral("maps")));
    QVERIFY(!player.providers().contains(name));
    QVERIFY(player.providers().contains(QStringLiteral("de_0.voice.zip")));
    downloads.download(name);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QFile installed(directory.filePath(QStringLiteral("maps/") + name));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    installed.close();
    QVERIFY(player.providers().contains(name));
    QVERIFY(player.providers().contains(QStringLiteral("de_0.voice.zip")));
    QVERIFY(player.turn(name, QStringLiteral("left"), 30, false, QStringLiteral("km-m")));
    player.stop();
    payload = MapDownloadFixtures::archiveBytes("other.txt", "invalid", false);
    downloads.download(name);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    QFile independentFile(independentPath);
    QVERIFY(independentFile.open(QIODevice::ReadOnly));
    QCOMPARE(independentFile.readAll(), independent);
    QVERIFY(player.providers().contains(QStringLiteral("de_0.voice.zip")));
    QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.voice"), false));
    QVERIFY(QFile::exists(installed.fileName()));
}

void MapViewTest::keepsFirstPluginVoiceForSameName()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeBytes(catalog, MapDownloadFixtures::archiveBytes("index.xml", "<osmand_regions/>", true)));
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")), QUrl::fromLocalFile(catalog));
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QList<QByteArray> requests;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            if (!socket->canReadLine())
                return;
            requests.append(socket->readLine().trimmed());
            socket->readAll();
            socket->write("HTTP/1.1 404 Not Found\r\nConnection: close\r\nContent-Length: 0\r\n\r\n");
            socket->disconnectFromHost();
        });
    });
    const auto voice = [&server](const QString &owner) {
        MapDownloads::PluginCatalog result;
        MapCatalog::Entry entry;
        entry.archiveName = entry.fileName = QStringLiteral("en_0.voice.zip");
        entry.title = QStringLiteral("Test voice");
        entry.type = MapCatalog::Type::Voice;
        entry.sourceName = owner;
        entry.regionId = QStringLiteral("plugin:") + owner + QStringLiteral("/region");
        entry.sourceUrl = QUrl(QStringLiteral("http://127.0.0.1:%1/%2").arg(server.serverPort()).arg(owner));
        result.regions.append({entry.regionId, {}, owner, {}, {}, {}});
        result.entries.append(entry);
        return result;
    };
    downloads.setCatalogType(int(MapCatalog::Type::Voice));
    downloads.setPluginCatalog(QStringLiteral("b.plugin"), voice(QStringLiteral("b.plugin")));
    downloads.setPluginCatalog(QStringLiteral("a.plugin"), voice(QStringLiteral("a.plugin")));
    QTRY_COMPARE(downloads.itemDetails(QStringLiteral("en_0.voice.zip")).value(QStringLiteral("sourceName")).toString(),
                 QStringLiteral("a.plugin"));
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("offlineMapsAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    downloads.setCatalogType(int(MapCatalog::Type::Voice));
    downloads.setFilter(QStringLiteral("Test voice"));
    const auto button = [window] { return sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsButton")); };
    QTRY_VERIFY(button() && button()->isVisible());
    auto *touch = QTest::createTouchDevice();
    const auto position = sceneCenter(button());
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("offlineMapDetailsDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(dialog->property("archiveName").toString(), QStringLiteral("en_0.voice.zip"));
    QTRY_COMPARE(dialog->property("details").toMap().value(QStringLiteral("regionId")).toString(),
                 QStringLiteral("plugin:a.plugin/region"));
    auto *oldSource = sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsSource"));
    QVERIFY(oldSource && oldSource->isVisible());
    QCOMPARE(oldSource->property("text").toString(), QStringLiteral("Source: a.plugin"));
    downloads.setPluginCatalog(QStringLiteral("a.plugin"), {});
    QCOMPARE(downloads.itemDetails(QStringLiteral("en_0.voice.zip")).value(QStringLiteral("sourceName")).toString(),
             QStringLiteral("b.plugin"));
    QCOMPARE(downloads.itemDetails(QStringLiteral("en_0.voice.zip")).value(QStringLiteral("regionId")).toString(),
             QStringLiteral("plugin:b.plugin/region"));
    QTRY_VERIFY(!dialog->property("opened").toBool()
                || (dialog->property("archiveName").toString() == QStringLiteral("en_0.voice.zip")
                    && dialog->property("details").toMap().value(QStringLiteral("regionId")).toString()
                        == QStringLiteral("plugin:b.plugin/region")
                    && dialog->property("details").toMap().value(QStringLiteral("sourceName")).toString()
                        == QStringLiteral("b.plugin")));
    if (!dialog->property("opened").toBool()) {
        QTRY_VERIFY(button() && button()->isVisible());
        const auto reopen = sceneCenter(button());
        QTest::touchEvent(window, touch).press(0, reopen, window);
        QTest::touchEvent(window, touch).release(0, reopen, window);
        QTRY_VERIFY(dialog->property("opened").toBool());
    }
    QTRY_COMPARE(dialog->property("details").toMap().value(QStringLiteral("regionId")).toString(),
                 QStringLiteral("plugin:b.plugin/region"));
    auto *source = sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsSource"));
    auto *download = sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsDownload"));
    QVERIFY(source && source->isVisible());
    QCOMPARE(source->property("text").toString(), QStringLiteral("Source: b.plugin"));
    QVERIFY(download && download->isVisible() && download->isEnabled());
    const auto downloadPosition = sceneCenter(download);
    QVERIFY(QRect(QPoint(), window->size()).contains(downloadPosition));
    QTest::touchEvent(window, touch).press(0, downloadPosition, window);
    QTest::touchEvent(window, touch).release(0, downloadPosition, window);
    QTRY_VERIFY(requests.contains(QByteArrayLiteral("GET /b.plugin HTTP/1.1")));
    QVERIFY(!requests.contains(QByteArrayLiteral("GET /a.plugin HTTP/1.1")));
}

void MapViewTest::protectsInstalledVoiceFromOtherOwners()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeBytes(catalog, MapDownloadFixtures::archiveBytes(
        "index.xml", R"(<osmand_regions><region type="voice" name="en_0.voice.zip" timestamp="1" containerSize="1" contentSize="1"/></osmand_regions>)", true)));
    QVERIFY(QDir().mkpath(directory.filePath(QStringLiteral("maps"))));
    QVERIFY(writeBytes(directory.filePath(QStringLiteral("maps/de_0.voice.zip")), "existing"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")), QUrl::fromLocalFile(catalog));
    downloads.setSettings(settings);
    downloads.refresh();
    QTRY_VERIFY(downloads.activity().isEmpty());
    const auto voice = [](const QString &owner, const QString &file) {
        MapDownloads::PluginCatalog result;
        MapCatalog::Entry entry;
        entry.archiveName = entry.fileName = file;
        entry.type = MapCatalog::Type::Voice;
        entry.sourceName = owner;
        entry.regionId = QStringLiteral("plugin:") + owner + QStringLiteral("/region");
        entry.sourceUrl = QUrl(QStringLiteral("http://127.0.0.1/voice.zip"));
        result.regions.append({entry.regionId, {}, owner, {}, {}, {}});
        result.entries.append(entry);
        return result;
    };
    downloads.setCatalogType(int(MapCatalog::Type::Voice));
    downloads.setPluginCatalog(QStringLiteral("a.plugin"), voice(QStringLiteral("a.plugin"), QStringLiteral("en_0.voice.zip")));
    downloads.setPluginCatalog(QStringLiteral("a.plugin"), voice(QStringLiteral("a.plugin"), QStringLiteral("de_0.voice.zip")));
    QTRY_VERIFY(!downloads.itemDetails(QStringLiteral("en_0.voice.zip")).isEmpty());
    QVERIFY(downloads.itemDetails(QStringLiteral("de_0.voice.zip")).value(QStringLiteral("sourceName")).toString().isEmpty());
    QVERIFY(downloads.itemDetails(QStringLiteral("en_0.voice.zip")).value(QStringLiteral("sourceName")).toString().isEmpty());
}

void MapViewTest::downloadsPluginFeedWeather()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile input(QStringLiteral(OSMLIN_WEATHER_FIXTURE));
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto good = input.readAll();
    const auto member = QByteArrayLiteral("Weather_Test_country.tifsqlite");
    QByteArray payload = MapDownloadFixtures::archiveBytes(member, good, false);
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            if (!socket->canReadLine())
                return;
            const auto request = socket->readLine();
            socket->readAll();
            const auto feed = QByteArrayLiteral(R"({"forecasts":[{"file":"Weather_Test_country.tifsqlite.zip","url":"http://127.0.0.1:)")
                + QByteArray::number(server.serverPort()) + QByteArrayLiteral(R"(/weather.zip"}]})");
            const auto body = request.startsWith("GET /index.json ") ? feed : payload;
            socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
    const auto manifest = QStringLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.weather","name":{"":"Weather"},"regionsJson":[)"
        R"({"path":"region","name":{"":"Region"},"type":"weather","items-url":{"url":"http://127.0.0.1:%1/index.json",)"
        R"("format":"json","items-path":"forecasts","mapping":{"filename":"@file","downloadurl":"@url"}}}]}]})")
        .arg(server.serverPort()).toUtf8();
    const auto package = directory.filePath(QStringLiteral("feed.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeBytes(catalog, MapDownloadFixtures::archiveBytes("index.xml", "<osmand_regions/>", true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")), QUrl::fromLocalFile(catalog));
    downloads.setSettings(settings);
    WeatherForecast weather(settings);
    downloads.setWeatherReplacementHooks([&weather](const QUrl &file) { return weather.beginCatalogReplacement(file); },
                                         [&weather](bool installedOk) { weather.finishCatalogReplacement(installedOk); });
    MapView map;
    PluginPackages plugins(directory.filePath(QStringLiteral("packages")));
    plugins.restoreEnabledStyles(map, settings, nullptr, nullptr, &downloads);
    QVERIFY(plugins.importPackage(QUrl::fromLocalFile(package)));
    QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.weather"), true), qPrintable(plugins.error()));
    downloads.setCatalogType(int(MapCatalog::Type::Weather));
    const auto name = QStringLiteral("plugin-%1-Weather_Test_country.tifsqlite").arg(QString::fromLatin1(
        QCryptographicHash::hash(QByteArrayLiteral("plugin:example.weather/region/Weather_Test_country.tifsqlite.zip"),
                                 QCryptographicHash::Sha256).toHex().left(24)));
    QTRY_VERIFY(!downloads.itemDetails(name).isEmpty());
    downloads.download(name);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QFile installed(directory.filePath(QStringLiteral("maps/") + name));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    installed.close();
    QVERIFY(weather.openForecast(QUrl::fromLocalFile(installed.fileName()), false));
    QTRY_VERIFY(!weather.busy());
    QVERIFY2(weather.error().isEmpty(), qPrintable(weather.error()));
    QCOMPARE(weather.times().size(), 2);
    payload = MapDownloadFixtures::archiveBytes(member, "invalid", false);
    downloads.download(name);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    QTRY_VERIFY(!weather.busy());
    QCOMPARE(weather.times().size(), 2);
    QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.weather"), false));
    QVERIFY(QFile::exists(installed.fileName()));
}

void MapViewTest::downloadsPluginFeedStarMap()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(QStringLiteral("source.stardb"));
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("plugin-star-fixture"));
        db.setDatabaseName(source);
        QVERIFY(db.open());
        QSqlQuery query(db);
        QVERIFY(query.exec(QStringLiteral("CREATE TABLE Objects (name TEXT, ra REAL, dec REAL, mag REAL, type TEXT)")));
        QVERIFY(query.exec(QStringLiteral("INSERT INTO Objects VALUES ('Sirius', 6.75, -16.7, -1.4, 'star')")));
    }
    QSqlDatabase::removeDatabase(QStringLiteral("plugin-star-fixture"));
    QFile input(source);
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto good = input.readAll();
    QByteArray payload = MapDownloadFixtures::archiveBytes("stars.stardb", good, true);
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            if (!socket->canReadLine())
                return;
            const auto request = socket->readLine();
            socket->readAll();
            const auto feed = QByteArrayLiteral(R"({"catalogs":[{"file":"stars.stardb.gz","url":"http://127.0.0.1:)")
                + QByteArray::number(server.serverPort()) + QByteArrayLiteral(R"(/stars.gz"}]})");
            const auto body = request.startsWith("GET /index.json ") ? feed : payload;
            socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
    const auto manifest = QStringLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.stars","name":{"":"Stars"},"regionsJson":[)"
        R"({"path":"sky","name":{"":"Sky"},"type":"starmap","items-url":{"url":"http://127.0.0.1:%1/index.json",)"
        R"("format":"json","items-path":"catalogs","mapping":{"filename":"@file","downloadurl":"@url"}}}]}]})")
        .arg(server.serverPort()).toUtf8();
    const auto package = directory.filePath(QStringLiteral("feed.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeBytes(catalog, MapDownloadFixtures::archiveBytes("index.xml", "<osmand_regions/>", true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")), QUrl::fromLocalFile(catalog));
    downloads.setSettings(settings);
    MapView map;
    PluginPackages plugins(directory.filePath(QStringLiteral("packages")));
    plugins.restoreEnabledStyles(map, settings, nullptr, nullptr, &downloads);
    QVERIFY(plugins.importPackage(QUrl::fromLocalFile(package)));
    QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.stars"), true), qPrintable(plugins.error()));
    downloads.setCatalogType(int(MapCatalog::Type::StarMap));
    const auto name = QStringLiteral("plugin-%1-stars.stardb").arg(QString::fromLatin1(
        QCryptographicHash::hash(QByteArrayLiteral("plugin:example.stars/sky/stars.stardb.gz"),
                                 QCryptographicHash::Sha256).toHex().left(24)));
    QTRY_VERIFY(!downloads.itemDetails(name).isEmpty());
    downloads.download(name);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QFile installed(directory.filePath(QStringLiteral("maps/") + name));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    installed.close();
    payload = MapDownloadFixtures::archiveBytes("stars.stardb", "invalid", true);
    downloads.download(name);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.stars"), false));
    QVERIFY(QFile::exists(installed.fileName()));
}

void MapViewTest::downloadsPluginFeedGeoTiff()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    GDALAllRegister();
    const auto path = directory.filePath(QStringLiteral("source.tif"));
    {
        auto *driver = GetGDALDriverManager()->GetDriverByName("GTiff");
        QVERIFY(driver);
        std::unique_ptr<GDALDataset, decltype(&GDALClose)> dataset(
            driver->Create(QFile::encodeName(path).constData(), 4, 4, 1, GDT_Float32, nullptr), GDALClose);
        QVERIFY(dataset);
        OGRSpatialReference mercator;
        QCOMPARE(mercator.importFromEPSG(3857), OGRERR_NONE);
        char *projection = nullptr;
        QCOMPARE(mercator.exportToWkt(&projection), OGRERR_NONE);
        QCOMPARE(dataset->SetProjection(projection), CE_None);
        CPLFree(projection);
        double transform[] = {0, 10, 0, 0, 0, -10};
        QCOMPARE(dataset->SetGeoTransform(transform), CE_None);
    }
    QFile input(path);
    QVERIFY(input.open(QIODevice::ReadOnly));
    const auto good = input.readAll();
    QVERIFY(!good.isEmpty());
    QByteArray payload = good;
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            if (!socket->canReadLine())
                return;
            const auto request = socket->readLine();
            socket->readAll();
            const auto feed = QByteArrayLiteral(R"({"tiles":[{"file":"terrain.tif","url":"http://127.0.0.1:)")
                + QByteArray::number(server.serverPort()) + QByteArrayLiteral(R"(/terrain.tif"}]})");
            const auto body = request.startsWith("GET /index.json ") ? feed : payload;
            socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
    const auto manifest = QStringLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.elevation","name":{"":"Elevation"},"regionsJson":[)"
        R"({"path":"region","name":{"":"Region"},"type":"geotiff","items-url":{"url":"http://127.0.0.1:%1/index.json",)"
        R"("format":"json","items-path":"tiles","mapping":{"filename":"@file","downloadurl":"@url"}}}]}]})")
        .arg(server.serverPort()).toUtf8();
    const auto package = directory.filePath(QStringLiteral("feed.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeBytes(catalog, MapDownloadFixtures::archiveBytes("index.xml", "<osmand_regions/>", true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")), QUrl::fromLocalFile(catalog));
    downloads.setSettings(settings);
    MapView map;
    PluginPackages plugins(directory.filePath(QStringLiteral("packages")));
    plugins.restoreEnabledStyles(map, settings, nullptr, nullptr, &downloads);
    QVERIFY(plugins.importPackage(QUrl::fromLocalFile(package)));
    QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.elevation"), true), qPrintable(plugins.error()));
    downloads.setCatalogType(int(MapCatalog::Type::GeoTiff));
    const auto name = QStringLiteral("plugin-%1-terrain.tif").arg(QString::fromLatin1(
        QCryptographicHash::hash(QByteArrayLiteral("plugin:example.elevation/region/terrain.tif"),
                                 QCryptographicHash::Sha256).toHex().left(24)));
    QTRY_VERIFY(!downloads.itemDetails(name).isEmpty());
    downloads.download(name);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QFile installed(directory.filePath(QStringLiteral("maps/") + name));
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    installed.close();
    payload = "invalid GeoTIFF";
    downloads.download(name);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(installed.open(QIODevice::ReadOnly));
    QCOMPARE(installed.readAll(), good);
    QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.elevation"), false));
    QVERIFY(QFile::exists(installed.fileName()));
}

void MapViewTest::downloadsPluginFeedGpx()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    const QByteArray good("<gpx version=\"1.1\" creator=\"test\"><wpt lat=\"48\" lon=\"11\"/></gpx>");
    QByteArray payload = good;
    bool badFeed = false;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            if (!socket->canReadLine())
                return;
            const auto request = socket->readLine();
            socket->readAll();
            const auto feed = QByteArrayLiteral(R"({"tracks":[{"file":"walk.gpx","title":"Walk","url":"http://127.0.0.1:)")
                + QByteArray::number(server.serverPort()) + QByteArrayLiteral(R"(/walk.gpx","hidden":"false"},{"file":"hidden.gpx","title":"Hidden","url":"http://127.0.0.1:)")
                + QByteArray::number(server.serverPort()) + QByteArrayLiteral(R"(/hidden.gpx","hidden":"TRUE"}]})");
            const auto body = request.startsWith("GET /index.json ")
                ? (badFeed ? QByteArrayLiteral("invalid") : feed) : payload;
            socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
    const auto manifest = QStringLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.gpx","name":{"":"Tracks"},"regionsJson":[)"
        R"({"path":"walks","name":{"":"Walks"},"type":"gpx","items-url":{"url":"http://127.0.0.1:%1/index.json",)"
        R"("format":"json","items-path":"tracks","mapping":{"filename":"@file","name":{"":"@title"},"downloadurl":"@url","isHidden":"@hidden"}}}]}]})")
        .arg(server.serverPort()).toUtf8();
    const auto package = directory.filePath(QStringLiteral("feed.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeBytes(catalog, MapDownloadFixtures::archiveBytes("index.xml", "<osmand_regions/>", true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")), QUrl::fromLocalFile(catalog));
    downloads.setSettings(settings);
    MapView map;
    PluginPackages plugins(directory.filePath(QStringLiteral("packages")));
    plugins.restoreEnabledStyles(map, settings, nullptr, nullptr, &downloads);
    QVERIFY(plugins.importPackage(QUrl::fromLocalFile(package)));
    QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.gpx"), true), qPrintable(plugins.error()));
    downloads.setCatalogType(int(MapCatalog::Type::Gpx));
    const auto name = QStringLiteral("plugin-%1-walk.gpx").arg(QString::fromLatin1(
        QCryptographicHash::hash(QByteArrayLiteral("plugin:example.gpx/walks/walk.gpx"),
                                 QCryptographicHash::Sha256).toHex().left(24)));
    QTRY_VERIFY(!downloads.itemDetails(name).isEmpty());
    const auto hidden = QStringLiteral("plugin-%1-hidden.gpx").arg(QString::fromLatin1(
        QCryptographicHash::hash(QByteArrayLiteral("plugin:example.gpx/walks/hidden.gpx"),
                                 QCryptographicHash::Sha256).toHex().left(24)));
    QVERIFY(downloads.itemDetails(hidden).isEmpty());
    downloads.download(name);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    const auto installed = directory.filePath(QStringLiteral("tracks/") + name);
    QFile file(installed);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), good);
    file.close();
    payload = "<gpx>broken";
    downloads.download(name);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), good);
    file.close();
    const QByteArray edited("<gpx version=\"1.1\" creator=\"personal\"><wpt lat=\"49\" lon=\"12\"/></gpx>");
    QVERIFY(writeBytes(installed, edited));
    payload = good;
    downloads.download(name);
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), edited);
    file.close();
    QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.gpx"), false));
    QVERIFY(QFile::exists(installed));
    badFeed = true;
    QVERIFY(plugins.setStylePluginEnabled(QStringLiteral("example.gpx"), true));
    QTRY_VERIFY(!plugins.feedError().isEmpty());
    QVERIFY(QFile::exists(installed));
}

void MapViewTest::installsPluginFeedGpxInSubfolder()
{
    const QByteArray good("<gpx version=\"1.1\" creator=\"test\"><wpt lat=\"48\" lon=\"11\"><name>Summit</name><type>Walk</type></wpt></gpx>");
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            if (!socket->canReadLine())
                return;
            const auto request = socket->readLine();
            socket->readAll();
            const auto feed = QByteArrayLiteral(R"({"tracks":[{"file":"walk.gpx","url":"http://127.0.0.1:)")
                + QByteArray::number(server.serverPort()) + QByteArrayLiteral(R"(/walk.gpx"}]})");
            const auto body = request.startsWith("GET /index.json ") ? feed : good;
            socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
    const auto itemName = [](const QString &path) {
        return QStringLiteral("plugin-%1-walk.gpx").arg(QString::fromLatin1(
            QCryptographicHash::hash(("plugin:example.gpx/" + path + "/walk.gpx").toUtf8(),
                                     QCryptographicHash::Sha256).toHex().left(24)));
    };
    const QStringList invalid{QStringLiteral("../escape"), QStringLiteral("/abs"), QStringLiteral("a/../b"),
                              QStringLiteral("a//b"), QStringLiteral("a\\b")};
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QString regions;
    const auto region = [&](const QString &path, const QString &subfolder) {
        QString json = QStringLiteral(R"({"path":"%1","subfolder":"%2","name":{"":"Walks"},"type":"gpx","items-url":{"url":"http://127.0.0.1:%3/index.json",)"
            R"("format":"json","items-path":"tracks","mapping":{"filename":"@file","downloadurl":"@url"}}})")
            .arg(path, QString(subfolder).replace(u'\\', QStringLiteral("\\\\"))).arg(server.serverPort());
        regions += (regions.isEmpty() ? QString() : QStringLiteral(",")) + json;
    };
    region(QStringLiteral("good"), QStringLiteral("season/walks"));
    region(QStringLiteral("linked"), QStringLiteral("linked/walks"));
    for (int i = 0; i < invalid.size(); ++i)
        region(QStringLiteral("bad%1").arg(i), invalid.at(i));
    const auto manifest = QStringLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.gpx","name":{"":"Tracks"},"regionsJson":[%1]}]})")
        .arg(regions).toUtf8();
    const auto package = directory.filePath(QStringLiteral("feed.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeBytes(catalog, MapDownloadFixtures::archiveBytes("index.xml", "<osmand_regions/>", true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")), QUrl::fromLocalFile(catalog));
    downloads.setSettings(settings);
    MapView map;
    PluginPackages plugins(directory.filePath(QStringLiteral("packages")));
    plugins.restoreEnabledStyles(map, settings, nullptr, nullptr, &downloads);
    QVERIFY(plugins.importPackage(QUrl::fromLocalFile(package)));
    QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.gpx"), true), qPrintable(plugins.error()));
    downloads.setCatalogType(int(MapCatalog::Type::Gpx));
    QTRY_VERIFY(!downloads.itemDetails(itemName(QStringLiteral("good"))).isEmpty());
    QTRY_VERIFY(!downloads.itemDetails(itemName(QStringLiteral("linked"))).isEmpty());
    for (int i = 0; i < invalid.size(); ++i)
        QVERIFY2(downloads.itemDetails(itemName(QStringLiteral("bad%1").arg(i))).isEmpty(), qPrintable(invalid.at(i)));

    downloads.download(itemName(QStringLiteral("good")));
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY2(downloads.error().isEmpty(), qPrintable(downloads.error()));
    QFile file(directory.filePath(QStringLiteral("tracks/season/walks/") + itemName(QStringLiteral("good"))));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), good);
    QVERIFY(!QFileInfo::exists(directory.filePath(QStringLiteral("tracks/") + itemName(QStringLiteral("good")))));
    const auto relativeName = QStringLiteral("season/walks/") + itemName(QStringLiteral("good"));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    QVERIFY(tracks.rowForFile(relativeName) >= 0);
    QVERIFY(tracks.folders().contains(QStringLiteral("season")));
    QVERIFY(tracks.folders().contains(QStringLiteral("season/walks")));
    MapMarkers markers(directory.filePath(QStringLiteral("markers.json")), nullptr, &tracks);
    QVERIFY2(markers.setWaypointCategories(relativeName, {QStringLiteral("Walk")}), qPrintable(markers.error()));
    QCOMPARE(markers.activeMarkers().size(), 1);
    QCOMPARE(markers.activeMarkers().first().name, QStringLiteral("Summit"));

    const QTemporaryDir outside;
    QVERIFY(outside.isValid());
    QVERIFY(QFile::link(outside.path(), directory.filePath(QStringLiteral("tracks/linked"))));
    downloads.download(itemName(QStringLiteral("linked")));
    QTRY_VERIFY(downloads.activity().isEmpty());
    QVERIFY(!downloads.error().isEmpty());
    QVERIFY(QDir(outside.path()).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden));
}

void MapViewTest::rejectsSwappedGpxSubfolderDuringInstall()
{
    QTemporaryDir root;
    const QTemporaryDir outside;
    QVERIFY(root.isValid() && outside.isValid());
    const auto folder = root.filePath(QStringLiteral("tracks/season"));
    QVERIFY(QDir().mkpath(folder));
    QVERIFY(writeBytes(folder + QStringLiteral("/keep.txt"), "keep"));
    const auto archive = root.filePath(QStringLiteral("walk.gpx"));
    QVERIFY(writeBytes(archive, "<gpx version=\"1.1\" creator=\"t\"><wpt lat=\"48\" lon=\"11\"/></gpx>"));
    MapCatalog::Entry entry;
    entry.type = MapCatalog::Type::Gpx;
    entry.archiveName = entry.fileName = QStringLiteral("walk.gpx");
    entry.subfolder = QStringLiteral("season");
    const auto aside = root.filePath(QStringLiteral("tracks/season-original"));
    auto control = std::make_shared<MapCatalog::InstallControl>();
    control->protectTrack = true;
    control->validateStaged = [&](const QString &) {
        if (!QDir().rename(folder, aside))
            return QStringLiteral("rename failed");
        return QFile::link(outside.path(), folder) ? QString() : QStringLiteral("link failed");
    };
    const auto error = MapCatalog::installArchive(archive, entry, root.filePath(QStringLiteral("tracks")), control);
    QVERIFY2(error.contains(QStringLiteral("plain directory")), qPrintable(error));
    QVERIFY(QDir(outside.path()).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden));
    QVERIFY(!QFileInfo::exists(aside + QStringLiteral("/walk.gpx")));
    QVERIFY(!QDir(aside).entryList(QDir::Files | QDir::Hidden).isEmpty());

    // Pre-staging: the subfolder is already a link, so nothing may be created outside.
    QVERIFY(QFile::remove(folder));
    QVERIFY(QFile::link(outside.path(), folder));
    entry.fileName = QStringLiteral("second.gpx");
    auto second = std::make_shared<MapCatalog::InstallControl>();
    second->protectTrack = true;
    const auto linked = MapCatalog::installArchive(archive, entry, root.filePath(QStringLiteral("tracks")), second);
    QVERIFY2(linked.contains(QStringLiteral("plain directory")), qPrintable(linked));
    QVERIFY(QDir(outside.path()).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden));
    QVERIFY(QDir(root.filePath(QStringLiteral("tracks"))).entryList(QDir::Files | QDir::Hidden).isEmpty());
}

void MapViewTest::marksPluginDeletedMapsDeprecated()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto manifest = QByteArrayLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.deleted","name":{"":"Maps"},"regionsJson":[)"
        R"({"path":"region","name":{"":"Region"},"type":"map","items":[)"
        R"({"filename":"Old_2.obf.zip","downloadurl":"http://127.0.0.1/old.zip","timestamp":1},)"
        R"({"filename":"Gone_2.obf.zip","type":"deleted_map","downloadurl":"http://127.0.0.1/gone.zip"}]}]}]})");
    const auto package = directory.filePath(QStringLiteral("feed.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeBytes(catalog, MapDownloadFixtures::archiveBytes("index.xml", "<osmand_regions/>", true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")), QUrl::fromLocalFile(catalog));
    downloads.setSettings(settings);
    MapView map;
    PluginPackages plugins(directory.filePath(QStringLiteral("packages")));
    plugins.restoreEnabledStyles(map, settings, nullptr, nullptr, &downloads);
    QVERIFY(plugins.importPackage(QUrl::fromLocalFile(package)));
    QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.deleted"), true), qPrintable(plugins.error()));
    const auto gone = QStringLiteral("plugin-%1-Gone_2.obf").arg(QString::fromLatin1(
        QCryptographicHash::hash(QByteArrayLiteral("plugin:example.deleted/region/Gone_2.obf.zip"),
                                 QCryptographicHash::Sha256).toHex().left(24)));
    QTRY_VERIFY(!downloads.itemDetails(gone).isEmpty());
    QVERIFY(downloads.itemDetails(gone).value(QStringLiteral("deprecated")).toBool());
    downloads.setCatalogType(int(MapCatalog::Type::Standard));
    downloads.enterRegion(QStringLiteral("plugin:example.deleted/region"));
    QCOMPARE(downloads.rowCount(), 1);
    downloads.download(gone);
    QVERIFY(downloads.activity().isEmpty());
}

void MapViewTest::rejectsDeepPluginFeedMapping()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    int requests = 0;
    QByteArray body = R"({"tracks":[{"file":"walk.gpx","url":"http://example.test/walk.gpx"}]})";
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            if (!socket->canReadLine())
                return;
            socket->readAll();
            ++requests;
            socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
    });
    const auto manifest = QStringLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.deep","name":{"":"Deep"},"regionsJson":[)"
        R"({"path":"walks","name":{"":"Walks"},"type":"gpx","items":[{"filename":"static.gpx","downloadurl":"http://example.test/static.gpx"}],)"
        R"("items-url":{"url":"http://127.0.0.1:%1/index.json","format":"json","items-path":"tracks",)"
        R"("mapping":{"filename":"@file","downloadurl":"@url","extra":{"a":{"b":{"c":{"d":{"e":{"f":{"g":{"h":"@file"}}}}}}}}}}}]}]})")
        .arg(server.serverPort()).toUtf8();
    const auto package = directory.filePath(QStringLiteral("feed.osf"));
    QVERIFY(writeBytes(package, MapDownloadFixtures::archiveBytes({{"items.json", manifest}})));
    const auto catalog = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeBytes(catalog, MapDownloadFixtures::archiveBytes("index.xml", "<osmand_regions/>", true)));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(directory.filePath(QStringLiteral("maps")), QUrl::fromLocalFile(catalog));
    downloads.setSettings(settings);
    MapView map;
    PluginPackages plugins(directory.filePath(QStringLiteral("packages")));
    plugins.restoreEnabledStyles(map, settings, nullptr, nullptr, &downloads);
    QVERIFY(plugins.importPackage(QUrl::fromLocalFile(package)));
    QVERIFY2(plugins.setStylePluginEnabled(QStringLiteral("example.deep"), true), qPrintable(plugins.error()));
    downloads.setCatalogType(int(MapCatalog::Type::Gpx));
    const auto item = [](const char *name) {
        const auto digest = QCryptographicHash::hash(QByteArray("plugin:example.deep/walks/") + name,
                                                     QCryptographicHash::Sha256).toHex().left(24);
        return QStringLiteral("plugin-%1-%2").arg(QString::fromLatin1(digest), QString::fromLatin1(name));
    };
    QTRY_VERIFY(!plugins.feedError().isEmpty());
    QVERIFY(!downloads.itemDetails(item("static.gpx")).isEmpty());
    QVERIFY(downloads.itemDetails(item("walk.gpx")).isEmpty());

    body = R"({"tracks":[]})";
    const auto before = requests;
    QSignalSpy retryFinished(&plugins, &PluginPackages::feedErrorChanged);
    plugins.retryDownloadFeeds();
    QTRY_VERIFY(requests > before);
    QTRY_VERIFY(!retryFinished.isEmpty());
    QVERIFY(!plugins.feedError().isEmpty());
    QVERIFY(!downloads.itemDetails(item("static.gpx")).isEmpty());
    QVERIFY(downloads.itemDetails(item("walk.gpx")).isEmpty());
}

void MapViewTest::parsesPluginFeedNumbers()
{
    constexpr auto minimum = std::numeric_limits<qint64>::min();
    constexpr auto maximum = std::numeric_limits<qint64>::max();
    const auto document = QJsonDocument::fromJson(
        R"([123.75,-123.75,1.25e2,9007199254740993,9223372036854775807,-9223372036854775808,1e30,-1e30,)"
        R"("123","bad",null,true,"  -123.75 ","1.25e2","1e30","-1e30","1e9999","12x","9007199254740993",)"
        R"("NaN","-Infinity","+Infinity","0x1.8p2","17.9f","1e-9999","nan","0x1",)"
        R"("9223372036854775807","-9223372036854775808",-9007199254740993,"-0X1.8P+2D"])");
    QVERIFY(document.isArray());
    const auto values = document.array();
    const QList<qint64> expected{
        123, -123, 125, Q_INT64_C(9007199254740993), maximum, minimum, maximum, minimum,
        123, 0, 0, 0, -123, 125, maximum, minimum, maximum, 0, Q_INT64_C(9007199254740992),
        0, minimum, maximum, 6, 17, 0, 0, 0, maximum, minimum, Q_INT64_C(-9007199254740993), -6};
    QCOMPARE(values.size(), expected.size());
    for (qsizetype i = 0; i < values.size(); ++i)
        QCOMPARE(pluginFeedLong(values.at(i)), expected.at(i));
}

void MapViewTest::downloadsAndroidPluginMapWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile source(testMap().toLocalFile());
    QVERIFY(source.open(QIODevice::ReadOnly));
    const auto obf = source.readAll();
    const auto archive = MapDownloadFixtures::archiveBytes("Harbor_2.obf", obf, false);
    QVERIFY(!archive.isEmpty());

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QList<QByteArray> requests;
    bool malformedFeed = true;
    bool wrongSuffixFeed = false;
    bool offlineFeed = false;
    bool holdFeed = false;
    bool holdSecond = false;
    bool holdMap = false;
    QPointer<QTcpSocket> heldFeed;
    QPointer<QTcpSocket> heldSecond;
    QPointer<QTcpSocket> heldMap;
    connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            if (!socket->canReadLine())
                return;
            const auto request = socket->readLine().trimmed();
            requests.append(request);
            socket->readAll();
            if (request.startsWith("GET /second.json ") && holdSecond) {
                heldSecond = socket;
                return;
            }
            if (request.startsWith("GET /index.json ") && offlineFeed) {
                socket->disconnectFromHost();
                return;
            }
            if (request.startsWith("GET /index.json ") && holdFeed) {
                heldFeed = socket;
                return;
            }
            if (request.startsWith("GET /harbor.zip ") && holdMap) {
                heldMap = socket;
                return;
            }
            const auto feed = QByteArrayLiteral(R"({"maps":[{"file":"Outer_harbor_2.obf.zip","title":"Outer harbor survey","description":"Pier A &amp; B","bytes":123.75,"expanded":"234.5","updated":1700000000.75,"action":"dOwNlOaD","actionLabel":"Get outer","url":")")
                + QByteArray("http://127.0.0.1:") + QByteArray::number(server.serverPort())
                + "/outer.zip\"}]}";
            const auto wrongSuffix = QByteArrayLiteral(R"({"maps":[{"file":"invalid.gpx","url":"http://127.0.0.1/invalid.gpx"}]})");
            const auto body = request.startsWith("GET /second.json ") ? QByteArrayLiteral(R"({"maps":[]})")
                : request.startsWith("GET /index.json ")
                ? (malformedFeed ? QByteArrayLiteral("invalid JSON") : wrongSuffixFeed ? wrongSuffix : feed) : archive;
            socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                          + QByteArray::number(body.size()) + "\r\n\r\n");
            socket->write(body);
            socket->disconnectFromHost();
        });
    });
    const auto catalogPath = directory.filePath(QStringLiteral("index.gz"));
    QVERIFY(writeBytes(catalogPath, MapDownloadFixtures::archiveBytes(
        "index.xml", "<osmand_regions/>", true)));
    const auto pluginFile = directory.filePath(QStringLiteral("harbor.osf"));
    const auto manifest = QStringLiteral(
        R"({"version":3,"items":[{"type":"PLUGIN","pluginId":"example.harbor","name":{"":"Harbor maps"},"regionsJson":[)"
        R"({"path":"harbor","name":{"":"Harbor"},"type":"map","description":{"text":{"":"<p><b>Harbor</b> &amp; catalog<img src=\"http://127.0.0.1:%1/forbidden-region\"></p><p>Survey catalog</p>"}},)"
        R"("items-url":{"url":"http://127.0.0.1:%1/index.json","format":"json","items-path":"maps",)"
        R"("mapping":{"filename":"@file","name":{"":"@title"},"downloadurl":"@url","containerSize":"@bytes","contentSize":"@expanded","timestamp":"@updated","description":{"text":{"":"@description"},"button":[{"action":"@action","":"@actionLabel"}]}}},"items":[)"
        R"({"filename":"Harbor_2.obf.zip","name":{"":"Harbor survey"},"firstsubname":{"":"Coast"},"secondsubname":{"":"Survey"},"description":{"text":{"":"<b>Local</b> &amp; chart &lt;2025&gt;%4<img src=\"http://127.0.0.1:%1/forbidden-image\">"},)"
        R"("button":[null,{"url":"https://example.test/harbor?q=chart","action":"download","":"Harbor website"},)"
        R"json({"url":"javascript:alert(1)","action":"download","":"Unsafe"},{"url":"/relative","":"Relative"},)json"
        R"({"url":"https://user:pass@example.test/","":"Credentials"},{"url":"https://","":"Missing host"},)"
        R"({"action":"unsupported","":"Ignore"},{"action":"DoWnLoAd","":"Get chart"},{"url":"http://example.test/","":"HTTP link"}]},)"
        R"("downloadurl":"http://127.0.0.1:%1/harbor.zip","containerSize":%2,"contentSize":%3}]},)"
        R"({"path":"harbor/second","name":{"":"Second"},"type":"map","items-url":{"url":"http://127.0.0.1:%1/second.json",)"
        R"("format":"json","items-path":"maps","mapping":{"filename":"@file","downloadurl":"@url"}}}]}]})")
        .arg(server.serverPort()).arg(archive.size()).arg(obf.size())
        .arg(QStringLiteral("<br>Long chart description with coastal navigation details.").repeated(70)
             + QStringLiteral("<br>End of chart description."));
    const auto expectedDescription = QStringLiteral("Local & chart <2025>")
        + QStringLiteral("\nLong chart description with coastal navigation details.").repeated(70)
        + QStringLiteral("\nEnd of chart description.");
    QVERIFY(writeBytes(pluginFile, MapDownloadFixtures::archiveBytes({{"items.json", manifest.toUtf8()}})));

    const auto storage = directory.filePath(QStringLiteral("packages"));
    const auto mapDirectory = directory.filePath(QStringLiteral("maps"));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapDownloads downloads(mapDirectory, QUrl::fromLocalFile(catalogPath));
    downloads.setSettings(settings);
    PluginPackages packages(storage);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("downloads"), QVariant::fromValue(&downloads)},
                                 {QStringLiteral("pluginPackages"), QVariant::fromValue(&packages)},
                                 {QStringLiteral("startupMaps"), QVariantList{testMap()}},
                                 {QStringLiteral("width"), 390}, {QStringLiteral("height"), 720}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    const auto plugin = QStringLiteral("example.harbor");
    const auto harbor = QStringLiteral("Harbor");
    {
        packages.restoreEnabledStyles(*map, settings, nullptr, nullptr, &downloads);
        QVERIFY2(packages.importPackage(QUrl::fromLocalFile(pluginFile)), qPrintable(packages.error()));
        QCOMPARE(downloads.rowCount(), 0);
        QVERIFY2(packages.setStylePluginEnabled(plugin, true), qPrintable(packages.error()));
        QTRY_VERIFY(requests.contains(QByteArrayLiteral("GET /index.json HTTP/1.1")));
        QCOMPARE(downloads.rowCount(), 1);
        const auto staticFile = QStringLiteral("plugin-%1-Harbor_2.obf")
            .arg(QString::fromLatin1(QCryptographicHash::hash(
                QByteArrayLiteral("plugin:example.harbor/harbor/Harbor_2.obf.zip"),
                QCryptographicHash::Sha256).toHex().left(24)));
        QCOMPARE(downloads.itemDetails(staticFile).value(QStringLiteral("description")).toString(),
                 expectedDescription);
        QCOMPARE(downloads.itemDetails(staticFile).value(QStringLiteral("downloadActionLabel")).toString(),
                 QStringLiteral("Get chart"));
        const auto links = downloads.itemDetails(staticFile).value(QStringLiteral("descriptionLinks")).toList();
        QCOMPARE(links.size(), 2);
        QCOMPARE(links.at(0).toMap().value(QStringLiteral("label")).toString(), QStringLiteral("Harbor website"));
        QCOMPARE(links.at(0).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://example.test/harbor?q=chart"));
        QCOMPARE(links.at(1).toMap().value(QStringLiteral("label")).toString(), QStringLiteral("HTTP link"));
        QCOMPARE(links.at(1).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("http://example.test/"));
        QCOMPARE(downloads.itemDetails(staticFile).value(QStringLiteral("sourceName")).toString(),
                 QStringLiteral("Harbor maps"));
        holdMap = true;
        downloads.download(staticFile);
        QTRY_VERIFY(heldMap);
        QVERIFY(packages.setStylePluginEnabled(plugin, false));
        if (heldMap) {
            heldMap->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                           + QByteArray::number(archive.size()) + "\r\n\r\n" + archive);
            heldMap->disconnectFromHost();
        }
        QTRY_VERIFY(!downloads.canCancel());
        QVERIFY(downloads.installedMaps().isEmpty());
        holdMap = false;
        offlineFeed = true;
        holdSecond = true;
        const auto beforeOffline = requests.size();
        QVERIFY(packages.setStylePluginEnabled(plugin, true));
        QTRY_VERIFY(requests.size() > beforeOffline);
        QTRY_VERIFY(heldSecond);
        QTRY_VERIFY(!packages.feedError().isEmpty());
        QCOMPARE(downloads.rowCount(), 1);
        offlineFeed = false;
        malformedFeed = false;
        wrongSuffixFeed = true;
        QSignalSpy failedRetry(&packages, &PluginPackages::feedErrorChanged);
        packages.retryDownloadFeeds();
        QTRY_VERIFY(!failedRetry.isEmpty());
        QTRY_VERIFY(!packages.feedError().isEmpty());
        QVERIFY(!downloads.itemDetails(staticFile).isEmpty());
        wrongSuffixFeed = false;
        const auto beforeRetry = requests.size();
        auto *action = window->findChild<QObject *>(QStringLiteral("pluginsAction"));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
        waitForLayers(window);
        const auto retry = [window] { return sceneItem(window->contentItem(), QStringLiteral("retryPluginFeeds")); };
        QTRY_VERIFY(retry() && retry()->isVisible());
        auto *feedError = sceneItem(window->contentItem(), QStringLiteral("pluginFeedError"));
        QVERIFY(feedError && feedError->isVisible());
        auto *accessibleFeedError = QAccessible::queryAccessibleInterface(feedError);
        QVERIFY(accessibleFeedError);
        QCOMPARE(accessibleFeedError->role(), QAccessible::AlertMessage);
        QCOMPARE(accessibleFeedError->text(QAccessible::Name), packages.feedError());
        saveScreenshot(window, QStringLiteral("phone-plugin-feed-retry.png"));
        auto *touch = QTest::createTouchDevice();
        const auto point = sceneCenter(retry());
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        QTRY_VERIFY(requests.size() > beforeRetry);
        QTRY_VERIFY(packages.feedError().isEmpty());
        QTRY_VERIFY(!feedError->isVisible());
        auto *page = sceneItem(window->contentItem(), QStringLiteral("pluginsPage"));
        QVERIFY(page && QMetaObject::invokeMethod(page, "closeRequested"));
        waitForLayers(window);
        const auto dynamicFile = QStringLiteral("plugin-%1-Outer_harbor_2.obf")
            .arg(QString::fromLatin1(QCryptographicHash::hash(
                QByteArrayLiteral("plugin:example.harbor/harbor/Outer_harbor_2.obf.zip"),
                QCryptographicHash::Sha256).toHex().left(24)));
        QTRY_VERIFY(!downloads.itemDetails(dynamicFile).isEmpty());
        QVERIFY(!downloads.itemDetails(staticFile).isEmpty());
        QVERIFY(heldSecond);
        heldSecond->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 11\r\n\r\n{\"maps\":[]}");
        heldSecond->disconnectFromHost();
        heldSecond.clear();
        holdSecond = false;
        QVERIFY(packages.setStylePluginEnabled(plugin, false));
        QVERIFY(packages.feedError().isEmpty());
        offlineFeed = false;
        malformedFeed = true;
        holdFeed = true;
        QVERIFY(packages.setStylePluginEnabled(plugin, true));
        QTRY_VERIFY(heldFeed);
        QVERIFY(packages.setStylePluginEnabled(plugin, false));
        const auto late = QByteArrayLiteral(R"({"maps":[{"file":"Late_2.obf.zip","title":"Late","url":"http://127.0.0.1/late.zip"}]})");
        if (heldFeed) {
            heldFeed->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                            + QByteArray::number(late.size()) + "\r\n\r\n" + late);
            heldFeed->disconnectFromHost();
        }
        QCoreApplication::processEvents();
        QCOMPARE(downloads.rowCount(), 0);
        holdFeed = false;
        // Restore the setting without starting another feed on this instance.
        settings.setValue(QStringLiteral("plugins/customRendering"), QStringList{plugin});
    }

    malformedFeed = false;
    holdSecond = true;
    const auto secondRequest = QByteArrayLiteral("GET /second.json HTTP/1.1");
    const auto secondRequestsBeforeRestore = requests.count(secondRequest);
    PluginPackages restored(storage);
    restored.restoreEnabledStyles(*map, settings, nullptr, nullptr, &downloads);
    QVERIFY2(restored.error().isEmpty(), qPrintable(restored.error()));
    const auto restoredStatic = QStringLiteral("plugin-%1-Harbor_2.obf")
        .arg(QString::fromLatin1(QCryptographicHash::hash(
            QByteArrayLiteral("plugin:example.harbor/harbor/Harbor_2.obf.zip"),
            QCryptographicHash::Sha256).toHex().left(24)));
    QCOMPARE(downloads.itemDetails(restoredStatic).value(QStringLiteral("downloadActionLabel")).toString(),
             QStringLiteral("Get chart"));
    const auto restoredLinks = downloads.itemDetails(restoredStatic).value(QStringLiteral("descriptionLinks")).toList();
    QCOMPARE(restoredLinks.size(), 2);
    QCOMPARE(restoredLinks.at(0).toMap().value(QStringLiteral("label")).toString(), QStringLiteral("Harbor website"));
    QCOMPARE(restoredLinks.at(0).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("https://example.test/harbor?q=chart"));
    QCOMPARE(restoredLinks.at(1).toMap().value(QStringLiteral("label")).toString(), QStringLiteral("HTTP link"));
    QCOMPARE(restoredLinks.at(1).toMap().value(QStringLiteral("url")).toString(), QStringLiteral("http://example.test/"));
    auto *open = window->findChild<QObject *>(QStringLiteral("offlineMapsAction"));
    QVERIFY(open && QMetaObject::invokeMethod(open, "trigger"));
    waitForLayers(window);
    const auto row = [window] { return sceneItem(window->contentItem(), QStringLiteral("offlineMapRow")); };
    auto *touch = QTest::createTouchDevice();
    const auto tapRow = [&](int id) {
        QVERIFY(row() && row()->isEnabled() && row()->isVisible());
        const auto position = sceneCenter(row());
        QTest::touchEvent(window, touch).press(id, position, window);
        QTest::touchEvent(window, touch).release(id, position, window);
    };
    QTRY_VERIFY(row() && row()->property("mapTitle").toString() == harbor);
    tapRow(0);
    QTRY_COMPARE(downloads.regionTitle(), harbor);
    QCOMPARE(downloads.regionDescription(), QStringLiteral("Harbor & catalog\nSurvey catalog"));
    auto *regionDescription = sceneItem(window->contentItem(), QStringLiteral("offlineRegionDescription"));
    QTRY_VERIFY(regionDescription && regionDescription->isVisible());
    QCOMPARE(regionDescription->property("text").toString(), QStringLiteral("Harbor & catalog\nSurvey catalog"));
    QTRY_COMPARE(downloads.rowCount(), 2);
    const auto outerFile = QStringLiteral("plugin-%1-Outer_harbor_2.obf")
        .arg(QString::fromLatin1(QCryptographicHash::hash(
            QByteArrayLiteral("plugin:example.harbor/harbor/Outer_harbor_2.obf.zip"),
            QCryptographicHash::Sha256).toHex().left(24)));
    QTRY_COMPARE(downloads.itemDetails(outerFile).value(QStringLiteral("downloadSize")).toString(),
                 QLocale().formattedDataSize(123));
    const auto outerDetails = downloads.itemDetails(outerFile);
    QCOMPARE(outerDetails.value(QStringLiteral("installedSize")).toString(), QLocale().formattedDataSize(234));
    QCOMPARE(outerDetails.value(QStringLiteral("timestamp")).toDateTime().toSecsSinceEpoch(), qint64(1700000000));
    QCOMPARE(outerDetails.value(QStringLiteral("downloadActionLabel")).toString(), QStringLiteral("Get outer"));
    QCOMPARE(outerDetails.value(QStringLiteral("description")).toString(), QStringLiteral("Pier A & B"));
    QTRY_VERIFY(row() && row()->property("mapTitle").toString() == QStringLiteral("Harbor survey"));
    QCOMPARE(row()->property("subName").toString(), QStringLiteral("Coast • Survey"));
    saveScreenshot(window, QStringLiteral("phone-plugin-downloads.png"));
    auto *detailsButton = sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsButton"));
    QVERIFY(detailsButton && detailsButton->isVisible());
    const auto detailsPosition = sceneCenter(detailsButton);
    QTest::touchEvent(window, touch).press(2, detailsPosition, window);
    QTest::touchEvent(window, touch).release(2, detailsPosition, window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsDescription")));
    auto *description = sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsDescription"));
    QTRY_VERIFY(description->isVisible());
    QCOMPARE(description->property("text").toString(), expectedDescription);
    QTest::qWait(250);
    for (const auto &request : std::as_const(requests))
        QVERIFY2(!request.contains("/forbidden-"), request.constData());
    auto *sourceLabel = sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsSource"));
    QVERIFY(sourceLabel && sourceLabel->isVisible());
    QCOMPARE(sourceLabel->property("text").toString(), QStringLiteral("Source: Harbor maps"));
    auto *detailsDialog = window->findChild<QObject *>(QStringLiteral("offlineMapDetailsDialog"));
    QVERIFY(detailsDialog);
    QCOMPARE(detailsDialog->property("archiveName").toString(), restoredStatic);
    const auto otherFile = QStringLiteral("plugin-%1-Other_2.obf")
        .arg(QString::fromLatin1(QCryptographicHash::hash(
            QByteArrayLiteral("plugin:example.harbor/harbor/second/Other_2.obf.zip"),
            QCryptographicHash::Sha256).toHex().left(24)));
    QTRY_VERIFY(heldSecond);
    QCOMPARE(requests.count(secondRequest), secondRequestsBeforeRestore + 1);
    QVERIFY(downloads.itemDetails(otherFile).isEmpty());
    const auto secondFeed = QByteArrayLiteral(R"({"maps":[{"file":"Other_2.obf.zip","url":"http://127.0.0.1/other.zip"}]})");
    heldSecond->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: "
                      + QByteArray::number(secondFeed.size()) + "\r\n\r\n" + secondFeed);
    heldSecond->disconnectFromHost();
    heldSecond.clear();
    holdSecond = false;
    QTRY_VERIFY(!downloads.itemDetails(otherFile).isEmpty());
    // Let queued catalog notifications run before checking the settled state.
    QTest::qWait(250);
    QCOMPARE(requests.count(secondRequest), secondRequestsBeforeRestore + 1);
    QVERIFY(!downloads.itemDetails(otherFile).isEmpty());
    QVERIFY(description->isVisible());
    QCOMPARE(detailsDialog->property("archiveName").toString(), restoredStatic);
    QCOMPARE(description->property("text").toString(), expectedDescription);
    auto *scrollView = sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsScroll"));
    QVERIFY(scrollView);
    auto *scroll = scrollView->property("contentItem").value<QQuickItem *>();
    QVERIFY(scroll);
    QTRY_VERIFY(scroll->property("contentHeight").toReal() > scroll->height());
    QTRY_VERIFY(scroll->property("atYBeginning").toBool());
    saveScreenshot(window, QStringLiteral("phone-plugin-description-top.png"));
    for (int attempt = 0; attempt < 20 && !scroll->property("atYEnd").toBool(); ++attempt) {
        const auto start = scroll->mapToScene({scroll->width() * 0.6, scroll->height() * 0.85}).toPoint();
        const auto end = scroll->mapToScene({scroll->width() * 0.6, scroll->height() * 0.15}).toPoint();
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 5; ++step) {
            QTest::qWait(16);
            QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 5, window);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
        QTest::qWait(300);
    }
    QTRY_VERIFY(scroll->property("atYEnd").toBool());
    QTRY_VERIFY(!scroll->property("moving").toBool());
    saveScreenshot(window, QStringLiteral("phone-plugin-description-bottom.png"));
    auto *link = sceneItem(window->contentItem(), QStringLiteral("offlineMapDescriptionLink"));
    QVERIFY(link && link->isVisible());
    QCOMPARE(link->property("text").toString(), QStringLiteral("Harbor website"));
    const auto linkPosition = sceneCenter(link);
    QVERIFY(scroll->contains(scroll->mapFromScene(linkPosition)));
    QSignalSpy linkClicked(link, SIGNAL(clicked()));
    QTest::touchEvent(window, touch).press(0, linkPosition, window);
    QTest::touchEvent(window, touch).release(0, linkPosition, window);
    QTRY_COMPARE(linkClicked.count(), 1);
    auto *confirmation = window->findChild<QObject *>(QStringLiteral("offlineMapDescriptionLinkConfirmation"));
    QVERIFY(confirmation);
    QTRY_VERIFY(confirmation->property("visible").toBool());
    QCOMPARE(confirmation->property("destination").toString(), QStringLiteral("https://example.test/harbor?q=chart"));
    auto *destinationLabel = qvariant_cast<QQuickItem *>(confirmation->property("contentItem"));
    QVERIFY(destinationLabel && destinationLabel->isVisible());
    QCOMPARE(destinationLabel->property("text").toString(), QStringLiteral("https://example.test/harbor?q=chart"));
    saveScreenshot(window, QStringLiteral("phone-plugin-description-link.png"));
    auto *cancelLink = sceneItem(window->contentItem(), QStringLiteral("offlineMapDescriptionLinkCancel"));
    QVERIFY(cancelLink && cancelLink->isVisible());
    const auto cancelPosition = sceneCenter(cancelLink);
    QTest::touchEvent(window, touch).press(0, cancelPosition, window);
    QTest::touchEvent(window, touch).release(0, cancelPosition, window);
    QTRY_VERIFY(!confirmation->property("visible").toBool());
    QVERIFY(description->isVisible());
    auto *closeDetails = sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsClose"));
    QVERIFY(closeDetails && closeDetails->isVisible());
    const auto closePosition = sceneCenter(closeDetails);
    QVERIFY(QRect(QPoint(), window->size()).contains(closePosition));
    QTest::touchEvent(window, touch).press(0, closePosition, window);
    QTest::touchEvent(window, touch).release(0, closePosition, window);
    QTRY_VERIFY(!description->isVisible());
    downloads.setFilter(QStringLiteral("Harbor survey"));
    QTRY_VERIFY(row() && row()->property("archiveName").toString() == restoredStatic);
    auto *reopenedDetailsButton = sceneItem(row(), QStringLiteral("offlineMapDetailsButton"));
    QVERIFY(reopenedDetailsButton && reopenedDetailsButton->isVisible());
    const auto reopenedPosition = sceneCenter(reopenedDetailsButton);
    QTest::touchEvent(window, touch).press(2, reopenedPosition, window);
    QTest::touchEvent(window, touch).release(2, reopenedPosition, window);
    QTRY_VERIFY(description->isVisible());
    QTest::qWait(500);
    for (int attempt = 0; attempt < 20 && !scroll->property("atYEnd").toBool(); ++attempt) {
        const auto start = scroll->mapToScene({scroll->width() * 0.6, scroll->height() * 0.85}).toPoint();
        const auto end = scroll->mapToScene({scroll->width() * 0.6, scroll->height() * 0.15}).toPoint();
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 5; ++step) {
            QTest::qWait(16);
            QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 5, window);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
        QTest::qWait(300);
    }
    QTRY_VERIFY(scroll->property("atYEnd").toBool());
    QTRY_VERIFY(!scroll->property("moving").toBool());
    auto *downloadButton = sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsDownload"));
    QVERIFY(downloadButton && downloadButton->isVisible());
    QVERIFY(scroll->contains(scroll->mapFromScene(sceneCenter(downloadButton))));
    QCOMPARE(downloadButton->property("text").toString(), QStringLiteral("Get chart"));
    QVERIFY(downloads.installedMaps().isEmpty());
    downloads.setMeteredConnectionProvider([] { return true; });
    const auto chartRequest = QByteArrayLiteral("GET /harbor.zip HTTP/1.1");
    const auto chartRequestsBefore = requests.count(chartRequest);
    const auto meteredPosition = sceneCenter(downloadButton);
    QTest::touchEvent(window, touch).press(0, meteredPosition, window);
    QTest::touchEvent(window, touch).release(0, meteredPosition, window);
    auto *meteredDialog = window->findChild<QObject *>(QStringLiteral("meteredDownloadDialog"));
    QVERIFY(meteredDialog);
    QTRY_VERIFY(meteredDialog->property("opened").toBool());
    QVERIFY(!description->isVisible());
    QVERIFY(downloads.activity().isEmpty());
    QCOMPARE(requests.count(chartRequest), chartRequestsBefore);
    auto *cancelMetered = sceneItem(window->contentItem(), QStringLiteral("cancelMeteredMapDownload"));
    QVERIFY(cancelMetered && cancelMetered->isVisible());
    const auto cancelMeteredPosition = sceneCenter(cancelMetered);
    QTest::touchEvent(window, touch).press(0, cancelMeteredPosition, window);
    QTest::touchEvent(window, touch).release(0, cancelMeteredPosition, window);
    QTRY_VERIFY(!meteredDialog->property("opened").toBool());
    // Let pending network events run before deliberately retrying.
    QTest::qWait(500);
    QVERIFY(downloads.activity().isEmpty());
    QCOMPARE(requests.count(chartRequest), chartRequestsBefore);
    downloads.setMeteredConnectionProvider([] { return false; });
    detailsButton = sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsButton"));
    QVERIFY(detailsButton && detailsButton->isVisible() && detailsButton->isEnabled());
    const auto retryDetailsPosition = sceneCenter(detailsButton);
    QVERIFY(QRect(QPoint(), window->size()).contains(retryDetailsPosition));
    QTest::touchEvent(window, touch).press(2, retryDetailsPosition, window);
    QTest::touchEvent(window, touch).release(2, retryDetailsPosition, window);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsDescription")));
    description = sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsDescription"));
    QTRY_VERIFY(description->isVisible());
    scrollView = sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsScroll"));
    QVERIFY(scrollView);
    scroll = scrollView->property("contentItem").value<QQuickItem *>();
    QVERIFY(scroll);
    QTest::qWait(500);
    for (int attempt = 0; attempt < 20 && !scroll->property("atYEnd").toBool(); ++attempt) {
        const auto start = scroll->mapToScene({scroll->width() * 0.6, scroll->height() * 0.85}).toPoint();
        const auto end = scroll->mapToScene({scroll->width() * 0.6, scroll->height() * 0.15}).toPoint();
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 5; ++step) {
            QTest::qWait(16);
            QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 5, window);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
        QTest::qWait(300);
    }
    QTRY_VERIFY(scroll->property("atYEnd").toBool());
    QTRY_VERIFY(!scroll->property("moving").toBool());
    downloadButton = sceneItem(window->contentItem(), QStringLiteral("offlineMapDetailsDownload"));
    QVERIFY(downloadButton && downloadButton->isVisible() && downloadButton->isEnabled());
    QVERIFY(scroll->contains(scroll->mapFromScene(sceneCenter(downloadButton))));
    QVERIFY(QRect(QPoint(), window->size()).contains(sceneCenter(downloadButton)));
    QCOMPARE(downloadButton->property("text").toString(), QStringLiteral("Get chart"));
    QCOMPARE(requests.count(chartRequest), chartRequestsBefore);
    const auto downloadPosition = sceneCenter(downloadButton);
    QSignalSpy downloadClicked(downloadButton, SIGNAL(clicked()));
    QTest::touchEvent(window, touch).press(0, downloadPosition, window);
    QTest::touchEvent(window, touch).release(0, downloadPosition, window);
    QTRY_COMPARE(downloadClicked.count(), 1);
    QTRY_COMPARE(downloads.installedMaps().size(), 1);
    QTRY_COMPARE(requests.count(chartRequest), chartRequestsBefore + 1);
    for (const auto &request : std::as_const(requests))
        QVERIFY2(!request.contains("/forbidden-"), request.constData());
    const auto installed = downloads.installedMaps().constFirst();
    const auto fileName = QFileInfo(installed.toLocalFile()).fileName();
    QVERIFY(fileName.startsWith(QStringLiteral("plugin-")));
    QVERIFY(fileName.endsWith(QStringLiteral("-Harbor_2.obf")));
    QTRY_VERIFY(map->openedMaps().contains(installed));
    downloads.setView(MapDownloads::LocalMaps);
    downloads.setFilter(QStringLiteral("Harbor survey"));
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), downloads.roleNames().key("mapTitle")).toString(),
             QStringLiteral("Harbor survey"));
    downloads.setFilter({});
    QVERIFY(restored.setStylePluginEnabled(plugin, false));
    QVERIFY(downloads.regionTitle().isEmpty());
    QVERIFY(downloads.itemDetails(fileName).isEmpty());
    QCOMPARE(downloads.installedMaps(), QList<QUrl>{installed});
    downloads.setFilter(QStringLiteral("Harbor survey"));
    QCOMPARE(downloads.rowCount(), 1);
    QCOMPARE(downloads.data(downloads.index(0), downloads.roleNames().key("sourceName")).toString(),
             QStringLiteral("Harbor maps"));
    MapDownloads reopened(mapDirectory);
    reopened.setSettings(settings);
    reopened.setView(MapDownloads::LocalMaps);
    reopened.setFilter(QStringLiteral("Harbor survey"));
    QCOMPARE(reopened.rowCount(), 1);
    QCOMPARE(reopened.data(reopened.index(0), reopened.roleNames().key("sourceName")).toString(),
             QStringLiteral("Harbor maps"));
    QCOMPARE(reopened.data(reopened.index(0), reopened.roleNames().key("fileName")).toString(), fileName);
    // Local rows are not catalog entries and cannot be queried via itemDetails.
    QVERIFY(reopened.itemDetails(fileName).isEmpty());
    // Read a copy of the flushed settings file so the check does not use the
    // shared QSettings cache or restore the plugin catalog.
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    const auto copiedSettings = directory.filePath(QStringLiteral("installed-source-copy.ini"));
    QVERIFY(QFile::copy(settings.fileName(), copiedSettings));
    QSettings diskSettings(copiedSettings, QSettings::IniFormat);
    const auto metadataKey = QStringLiteral("downloads/installedSource/")
        + QString::fromLatin1(QUrl::toPercentEncoding(fileName));
    const auto metadata = diskSettings.value(metadataKey).toMap();
    QCOMPARE(metadata.value(QStringLiteral("source")).toString(), QStringLiteral("Harbor maps"));
    QCOMPARE(metadata.value(QStringLiteral("downloadActionLabel")).toString(), QStringLiteral("Get chart"));

    // Removing the disabled package must leave the local map, not its catalog links.
    QCOMPARE(restored.packages().size(), 1);
    const auto removalKey = restored.packages().first().toMap().value(QStringLiteral("key")).toString();
    QVERIFY(!removalKey.isEmpty());
    QVERIFY2(restored.removePackage(removalKey), qPrintable(restored.error()));
    QVERIFY(restored.packages().isEmpty());
    QVERIFY(QFile::exists(installed.toLocalFile()));
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    const auto afterRemoval = directory.filePath(QStringLiteral("after-removal.ini"));
    QVERIFY(QFile::copy(settings.fileName(), afterRemoval));
    QSettings removedSettings(afterRemoval, QSettings::IniFormat);
    const auto localMetadata = removedSettings.value(metadataKey).toMap();
    QCOMPARE(localMetadata.value(QStringLiteral("source")).toString(), QStringLiteral("Harbor maps"));
    QVERIFY(!localMetadata.contains(QStringLiteral("descriptionLinks")));
    MapDownloads restarted(mapDirectory, QUrl::fromLocalFile(catalogPath));
    restarted.setSettings(removedSettings);
    PluginPackages restartedPackages(storage);
    restartedPackages.restoreEnabledStyles(*map, removedSettings, nullptr, nullptr, &restarted);
    QVERIFY2(restartedPackages.error().isEmpty(), qPrintable(restartedPackages.error()));
    QVERIFY(restartedPackages.packages().isEmpty());
    QVERIFY(restarted.itemDetails(restoredStatic).isEmpty());
    restarted.setView(MapDownloads::LocalMaps);
    restarted.setFilter(QStringLiteral("Harbor survey"));
    QCOMPARE(restarted.rowCount(), 1);
    QCOMPARE(restarted.data(restarted.index(0), restarted.roleNames().key("fileName")).toString(), fileName);
    QVERIFY(QFile::exists(installed.toLocalFile()));
}

void MapViewTest::rejectsUnusablePluginStyles_data()
{
    QTest::addColumn<QByteArray>("archive");
    using MapDownloadFixtures::archiveBytes;
    QTest::newRow("missing") << archiveBytes({{"items.json", renderManifest},
                                               {"rendering/valley.render.xml", valleyStyle}});
    QTest::newRow("invalid") << archiveBytes({{"items.json", renderManifest},
                                               {"rendering/valley.render.xml", valleyStyle},
                                               {"resources/ridge.render.xml", "<broken/>"}});
    QTest::newRow("oversized") << archiveBytes({{"items.json", renderManifest},
                                                 {"rendering/valley.render.xml", valleyStyle},
                                                 {"resources/ridge.render.xml", QByteArray(MapStyles::maxStyleBytes + 1, ' ')}});
    auto collision = renderManifest;
    collision.replace("resources/ridge.render.xml", "resources/VALLEY.render.xml");
    QTest::newRow("duplicate-name") << archiveBytes({{"items.json", collision},
                                                     {"rendering/valley.render.xml", valleyStyle},
                                                     {"resources/VALLEY.render.xml", valleyStyle}});
}

void MapViewTest::rejectsUnusablePluginStyles()
{
    QFETCH(QByteArray, archive);
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto file = directory.filePath(QStringLiteral("invalid.osf"));
    QVERIFY(!archive.isEmpty());
    QVERIFY(writeBytes(file, archive));
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    MapView map;
    map.setMapStyleDirectory(directory.filePath(QStringLiteral("styles")));
    PluginPackages packages(directory.filePath(QStringLiteral("packages")));
    packages.restoreEnabledStyles(map, settings);
    QVERIFY(packages.importPackage(QUrl::fromLocalFile(file)));
    QVERIFY(!packages.setStylePluginEnabled(QStringLiteral("example.styles"), true));
    QVERIFY(!packages.error().isEmpty());
    QVERIFY(!map.setMapAppearance(QStringLiteral("valley"), 100, 100));
    QVERIFY(settings.allKeys().isEmpty());
}

void MapViewTest::rejectsMalformedPluginPackages_data()
{
    QTest::addColumn<QByteArray>("archive");
    using MapDownloadFixtures::archiveBytes;
    QTest::newRow("non-zip") << QByteArray("not a ZIP");
    QTest::newRow("no-plugin") << archiveBytes({{"items.json", R"({"version":3,"items":[{"type":"GPX"}]})"}});
    QTest::newRow("duplicate-plugin") << archiveBytes({{"items.json",
        R"({"items":[{"type":"PLUGIN","pluginId":"duplicate"},{"type":"PLUGIN","pluginId":"duplicate"}]})"}});
    QTest::newRow("future-version") << archiveBytes({{"items.json",
        R"({"version":4,"items":[{"type":"PLUGIN","pluginId":"example"}]})"}});
    QTest::newRow("invalid-id") << archiveBytes({{"items.json",
        R"({"items":[{"type":"PLUGIN","pluginId":"../example"}]})"}});
    QTest::newRow("bad-entry-path") << archiveBytes({{"items.json", packageManifest}, {"../outside.txt", "outside"}});
    QTest::newRow("aliased-manifest") << archiveBytes({{"items.json", packageManifest}, {"/items.json", packageManifest}});
}

void MapViewTest::rejectsMalformedPluginPackages()
{
    QFETCH(QByteArray, archive);
    QVERIFY(!archive.isEmpty());
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QFile file(directory.filePath(QStringLiteral("invalid.osf")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(archive), archive.size());
    file.close();
    const auto storage = directory.filePath(QStringLiteral("packages"));
    PluginPackages plugins(storage);
    QVERIFY(!plugins.importPackage(QUrl::fromLocalFile(file.fileName())));
    QVERIFY(!plugins.error().isEmpty());
    QVERIFY(plugins.packages().isEmpty());
    QVERIFY(QDir(storage).entryList(QDir::Files | QDir::Hidden).isEmpty());
    QVERIFY(!QFile::exists(directory.filePath(QStringLiteral("outside.txt"))));
}

void MapViewTest::identifiesPluginPackageActions()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    BundledPlugins plugins(settings);
    PluginPackages packages(directory.filePath(QStringLiteral("packages")));
    const auto first = directory.filePath(QStringLiteral("first.osf"));
    const auto second = directory.filePath(QStringLiteral("second.osf"));
    const auto third = directory.filePath(QStringLiteral("unnamed.osf"));
    QVERIFY(writeBytes(first, MapDownloadFixtures::archiveBytes({{"items.json", renderManifest},
        {"rendering/valley.render.xml", valleyStyle}, {"resources/ridge.render.xml", ridgeStyle}})));
    auto other = renderManifest;
    other.replace("example.styles", "example.other");
    other.replace("Valley styles", "Mountain styles");
    QVERIFY(writeBytes(second, MapDownloadFixtures::archiveBytes({{"items.json", other},
        {"rendering/valley.render.xml", valleyStyle}, {"resources/ridge.render.xml", ridgeStyle}})));
    auto unnamed = renderManifest;
    unnamed.replace("example.styles", "example.unnamed");
    unnamed.replace("Valley styles", "");
    QVERIFY(writeBytes(third, MapDownloadFixtures::archiveBytes({{"items.json", unnamed},
        {"rendering/valley.render.xml", valleyStyle}, {"resources/ridge.render.xml", ridgeStyle}})));
    QVERIFY(packages.importPackage(QUrl::fromLocalFile(first)));
    QVERIFY(packages.importPackage(QUrl::fromLocalFile(second)));
    QVERIFY(packages.importPackage(QUrl::fromLocalFile(third)));
    QCOMPARE(packages.packages().size(), 3);

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
        {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
        {QStringLiteral("pluginPackages"), QVariant::fromValue(&packages)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->setMapStyleDirectory(directory.filePath(QStringLiteral("styles")));
    packages.restoreEnabledStyles(*map, settings);
    auto *action = window->findChild<QObject *>(QStringLiteral("pluginsAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    auto *page = sceneItem(window->contentItem(), QStringLiteral("pluginsPage"));
    QVERIFY(page);
    auto *scroll = page->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll);
    saveScreenshot(window, QStringLiteral("phone-package-accessibility-top.png"));
    auto *touch = QTest::createTouchDevice();
    const qreal initialY = scroll->property("contentY").toReal();
    for (int swipe = 0; swipe < 12; ++swipe) {
        const qreal before = scroll->property("contentY").toReal();
        const auto start = scroll->mapToScene(QPointF(scroll->width() * 0.8, scroll->height() * 0.8)).toPoint();
        const auto end = scroll->mapToScene(QPointF(scroll->width() * 0.8, scroll->height() * 0.2)).toPoint();
        auto sequence = QTest::touchEvent(window, touch);
        sequence.press(0, start, window).commit();
        for (int step = 1; step <= 12; ++step) {
            QTest::qWait(20);
            sequence.move(0, start + (end - start) * step / 12, window).commit();
        }
        sequence.release(0, end, window).commit();
        QTest::qWait(500);
        if (qAbs(scroll->property("contentY").toReal() - before) < 1)
            break;
    }
    QTRY_VERIFY(!scroll->property("moving").toBool());
    QVERIFY(scroll->property("contentY").toReal() > initialY);
    const qreal bottom = scroll->property("originY").toReal() + scroll->property("contentHeight").toReal()
        + scroll->property("bottomMargin").toReal() - scroll->height();
    QVERIFY(scroll->property("contentY").toReal() >= bottom - 2);
    saveScreenshot(window, QStringLiteral("phone-package-accessibility-bottom.png"));

    const auto findNamed = [&](const QString &objectName, const QString &name) {
        const auto find = [&](auto &&self, QQuickItem *root) -> QQuickItem * {
            if (root->objectName() == objectName) {
                auto *accessible = QAccessible::queryAccessibleInterface(root);
                if (accessible && accessible->text(QAccessible::Name) == name)
                    return root;
            }
            for (auto *child : root->childItems())
                if (auto *found = self(self, child))
                    return found;
            return nullptr;
        };
        return find(find, window->contentItem());
    };
    for (const auto &name : {QStringLiteral("Valley styles"), QStringLiteral("Mountain styles"),
                             QStringLiteral("example.unnamed")}) {
        for (const auto &verb : {QStringLiteral("Update"), QStringLiteral("Export"), QStringLiteral("Remove")}) {
            auto *control = findNamed(verb.toLower() + QStringLiteral("PluginPackage"), verb + u' ' + name);
            QVERIFY(control);
            auto *accessible = QAccessible::queryAccessibleInterface(control);
            QCOMPARE(accessible->role(), QAccessible::Button);
            QVERIFY(!accessible->state().disabled);
        }
    }
    QVERIFY(packages.setStylePluginEnabled(QStringLiteral("example.styles"), true));
    QTRY_VERIFY(findNamed(QStringLiteral("updatePluginPackage"), QStringLiteral("Update Valley styles"))
                && !findNamed(QStringLiteral("updatePluginPackage"), QStringLiteral("Update Valley styles"))->isEnabled());
    auto *disabledUpdate = findNamed(QStringLiteral("updatePluginPackage"), QStringLiteral("Update Valley styles"));
    QVERIFY(disabledUpdate && QAccessible::queryAccessibleInterface(disabledUpdate)->state().disabled);
    auto *disabled = findNamed(QStringLiteral("removePluginPackage"), QStringLiteral("Remove Valley styles"));
    QVERIFY(disabled && QAccessible::queryAccessibleInterface(disabled)->state().disabled);
    QVERIFY(findNamed(QStringLiteral("exportPluginPackage"), QStringLiteral("Export Valley styles"))->isEnabled());
    QVERIFY(findNamed(QStringLiteral("updatePluginPackage"), QStringLiteral("Update Mountain styles"))->isEnabled());
    saveScreenshot(window, QStringLiteral("phone-package-accessibility-disabled.png"));

    class PackageTranslator final : public QTranslator {
    public:
        QString translate(const char *context, const char *source, const char *, int) const override {
            if (QByteArray(context) != "PluginsPage")
                return {};
            if (QByteArray(source) == "Update %1")
                return QStringLiteral("%1 aktualisieren");
            if (QByteArray(source) == "Export %1")
                return QStringLiteral("%1 exportieren");
            if (QByteArray(source) == "Remove %1")
                return QStringLiteral("%1 entfernen");
            return {};
        }
        bool isEmpty() const override { return false; }
    } translator;
    QVERIFY(QCoreApplication::installTranslator(&translator));
    const auto removeTranslator = qScopeGuard([&] { QCoreApplication::removeTranslator(&translator); });
    engine.retranslate();
    for (const auto &name : {QStringLiteral("Valley styles"), QStringLiteral("Mountain styles")}) {
        QTRY_VERIFY(findNamed(QStringLiteral("updatePluginPackage"), name + QStringLiteral(" aktualisieren")));
        QTRY_VERIFY(findNamed(QStringLiteral("exportPluginPackage"), name + QStringLiteral(" exportieren")));
        QTRY_VERIFY(findNamed(QStringLiteral("removePluginPackage"), name + QStringLiteral(" entfernen")));
    }

    auto *row = sceneItem(window->contentItem(), QStringLiteral("storedPluginPackage"));
    QVERIFY(row);
    auto model = row->property("modelData").toMap();
    model.insert(QStringLiteral("name"), QStringLiteral("  "));
    QVERIFY(row->setProperty("modelData", model));
    for (const auto &verb : {QStringLiteral("Update"), QStringLiteral("Export"), QStringLiteral("Remove")})
        QTRY_VERIFY(findNamed(verb.toLower() + QStringLiteral("PluginPackage"), verb + QStringLiteral(" package")));
}

void MapViewTest::opensPluginPackageWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    BundledPlugins plugins(settings);
    PluginPackages packages(directory.filePath(QStringLiteral("packages")));
    QFile input(directory.filePath(QStringLiteral("example.osf")));
    const auto archive = MapDownloadFixtures::archiveBytes({{"items.json", renderManifest},
                                                            {"rendering/valley.render.xml", valleyStyle},
                                                            {"resources/ridge.render.xml", ridgeStyle}});
    QVERIFY(input.open(QIODevice::WriteOnly));
    QCOMPARE(input.write(archive), archive.size());
    input.close();

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("pluginPackages"), QVariant::fromValue(&packages)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->setMapStyleDirectory(directory.filePath(QStringLiteral("styles")));
    packages.restoreEnabledStyles(*map, settings);
    auto *action = window->findChild<QObject *>(QStringLiteral("pluginsAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    auto *picker = window->findChild<QObject *>(QStringLiteral("importPluginPackagePicker"));
    QVERIFY(picker);
    constexpr int dontUseNativeDialog = 0x00000008;
    QVERIFY(picker->setProperty("options", dontUseNativeDialog));
    QVERIFY(picker->setProperty("currentFolder", QUrl::fromLocalFile(directory.path())));
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [touch](QQuickItem *control) {
        QVERIFY(control && control->isVisible());
        auto *target = control->window();
        const auto point = sceneCenter(control);
        QTest::touchEvent(target, touch).press(0, point, target);
        QTest::touchEvent(target, touch).release(0, point, target);
    };
    auto *page = item("pluginsPage");
    QVERIFY(page);
    auto *scroll = page->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll && QMetaObject::invokeMethod(scroll, "cancelFlick"));
    QTRY_VERIFY(item("importPluginPackage"));
    window->grabWindow();
    const qreal bottom = scroll->property("originY").toReal()
        + scroll->property("contentHeight").toReal() + scroll->property("bottomMargin").toReal()
        - scroll->height();
    QVERIFY(scroll->setProperty("contentY", bottom));
    const auto buttonIsInViewport = [&] {
        const auto *button = item("importPluginPackage");
        const QRectF viewport = scroll->mapRectToScene(scroll->boundingRect());
        return button && button->isVisible()
            && viewport.contains(button->mapRectToScene(button->boundingRect()));
    };
    QTRY_VERIFY(buttonIsInViewport());
    QTRY_VERIFY(!scroll->property("moving").toBool());
    tap(item("importPluginPackage"));
    QTRY_VERIFY(picker->property("visible").toBool());
    const auto itemWithText = [](auto &find, QQuickItem *root, const QString &text) -> QQuickItem * {
        if (root->isVisible() && root->property("text").toString() == text)
            return root;
        for (auto *child : root->childItems())
            if (auto *result = find(find, child, text))
                return result;
        return nullptr;
    };
    const auto entry = [&] {
        for (auto *topLevel : QGuiApplication::topLevelWindows())
            if (auto *quick = qobject_cast<QQuickWindow *>(topLevel); quick && quick->isVisible())
                if (auto *found = itemWithText(itemWithText, quick->contentItem(), QStringLiteral("example.osf")))
                    return found;
        return static_cast<QQuickItem *>(nullptr);
    };
    QTRY_VERIFY(entry());
    auto *pickerWindow = entry()->window();
    pickerWindow->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(pickerWindow));
    tap(entry());
    QTRY_COMPARE(picker->property("selectedFile").toUrl(), QUrl::fromLocalFile(input.fileName()));
    auto *open = itemWithText(itemWithText, pickerWindow->contentItem(), QStringLiteral("Open"));
    QTRY_VERIFY(open && open->isEnabled());
    tap(open);
    QTRY_VERIFY2(packages.packages().size() == 1, qPrintable(packages.error()));
    QTRY_VERIFY(!picker->property("visible").toBool());
    QTRY_VERIFY(item("storedPluginName"));
    QCOMPARE(item("storedPluginName")->property("text").toString(), QStringLiteral("Valley styles"));
    saveScreenshot(window, QStringLiteral("phone-stored-plugin.png"));
}

void MapViewTest::opensPluginUpdateWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    BundledPlugins plugins(settings);
    PluginPackages packages(directory.filePath(QStringLiteral("packages")));
    const auto path = directory.filePath(QStringLiteral("example.osf"));
    QVERIFY(writeBytes(path, MapDownloadFixtures::archiveBytes({{"items.json", renderManifest},
                                                                 {"rendering/valley.render.xml", valleyStyle},
                                                                 {"resources/ridge.render.xml", ridgeStyle}})));
    const auto invalid = directory.filePath(QStringLiteral("broken.osf"));
    QVERIFY(writeBytes(invalid, MapDownloadFixtures::archiveBytes({{"items.json", renderManifest}})));
    const auto local = directory.filePath(QStringLiteral("local.render.xml"));
    QVERIFY(writeBytes(local, valleyStyle));
    QVERIFY(packages.importPackage(QUrl::fromLocalFile(path)));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("pluginPackages"), QVariant::fromValue(&packages)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->setMapStyleDirectory(directory.filePath(QStringLiteral("styles")));
    QCOMPARE(map->importMapStyle(QUrl::fromLocalFile(local)), QStringLiteral("local"));
    packages.restoreEnabledStyles(*map, settings);
    auto *action = window->findChild<QObject *>(QStringLiteral("pluginsAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("updatePluginPackage") && item("updatePluginPackage")->isVisible()
                && item("updatePluginPackage")->isEnabled());
    auto *page = item("pluginsPage");
    QVERIFY(page);
    auto *scroll = page->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll && QMetaObject::invokeMethod(scroll, "cancelFlick"));
    window->grabWindow();
    const qreal updateBottom = scroll->property("originY").toReal()
        + scroll->property("contentHeight").toReal() + scroll->property("bottomMargin").toReal()
        - scroll->height();
    QVERIFY(scroll->setProperty("contentY", updateBottom));
    QTRY_VERIFY(!scroll->property("moving").toBool());
    QTRY_VERIFY(scroll->mapRectToScene(scroll->boundingRect()).contains(
        item("updatePluginPackage")->mapRectToScene(item("updatePluginPackage")->boundingRect())));
    auto *updatePicker = window->findChild<QObject *>(QStringLiteral("updatePluginPackagePicker"));
    QVERIFY(updatePicker);
    constexpr int dontUseNativeDialog = 0x00000008;
    QVERIFY(updatePicker->setProperty("options", dontUseNativeDialog));
    QVERIFY(updatePicker->setProperty("currentFolder", QUrl::fromLocalFile(directory.path())));
    saveScreenshot(window, QStringLiteral("phone-stored-plugin-update.png"));
    auto *updateButton = item("updatePluginPackage");
    auto *touch = QTest::createTouchDevice();
    const auto tap = [touch](QQuickItem *control) {
        QVERIFY(control && control->isVisible());
        auto *target = control->window();
        const auto point = sceneCenter(control);
        QTest::touchEvent(target, touch).press(0, point, target);
        QTest::touchEvent(target, touch).release(0, point, target);
    };
    const auto findText = [](auto &find, QQuickItem *root, const QString &text) -> QQuickItem * {
        if (root->isVisible() && root->property("text").toString() == text)
            return root;
        for (auto *child : root->childItems())
            if (auto *found = find(find, child, text))
                return found;
        return nullptr;
    };
    const auto visibleText = [&](const QString &text) -> QQuickItem * {
        for (auto *top : QGuiApplication::topLevelWindows())
            if (auto *quick = qobject_cast<QQuickWindow *>(top); quick && quick->isVisible())
                if (auto *found = findText(findText, quick->contentItem(), text))
                    return found;
        return nullptr;
    };
    const auto selectFile = [&](QObject *picker, const QString &name) {
        QTRY_VERIFY(visibleText(name));
        auto *pickerWindow = visibleText(name)->window();
        QVERIFY(QTest::qWaitForWindowExposed(pickerWindow));
        tap(visibleText(name));
        QTRY_COMPARE(picker->property("selectedFile").toUrl(), QUrl::fromLocalFile(directory.filePath(name)));
        QTRY_VERIFY(visibleText(QStringLiteral("Open")));
        tap(visibleText(QStringLiteral("Open")));
        QTRY_VERIFY(!picker->property("visible").toBool());
        QTRY_VERIFY(!QGuiApplication::modalWindow());
    };
    const auto bottom = [&] {
        QVERIFY(scroll->setProperty("contentY", scroll->property("originY").toReal()
            + scroll->property("contentHeight").toReal() + scroll->property("bottomMargin").toReal()
            - scroll->height()));
        QTRY_VERIFY(!scroll->property("moving").toBool());
    };
    tap(updateButton);
    QTRY_VERIFY(updatePicker->property("visible").toBool());
    QTRY_VERIFY(visibleText(QStringLiteral("Cancel")));
    tap(visibleText(QStringLiteral("Cancel")));
    QTRY_VERIFY(!updatePicker->property("visible").toBool());
    QTRY_VERIFY(!QGuiApplication::modalWindow());
    QTest::qWait(500);
    bottom();
    QCOMPARE(packages.packages().size(), 1);
    tap(item("updatePluginPackage"));
    QTRY_VERIFY(updatePicker->property("visible").toBool());
    selectFile(updatePicker, QStringLiteral("broken.osf"));
    QVERIFY(!packages.error().isEmpty());
    QTest::qWait(500);
    bottom();
    tap(item("updatePluginPackage"));
    QTRY_VERIFY(updatePicker->property("visible").toBool());
    selectFile(updatePicker, QStringLiteral("example.osf"));
    QVERIFY2(packages.error().isEmpty(), qPrintable(packages.error()));
    saveScreenshot(window, QStringLiteral("phone-plugin-update-applied.png"));
    QTest::qWait(500);
    bottom();
    QTRY_VERIFY(item("stylePlugin-example.styles"));
    tap(item("stylePlugin-example.styles"));
    QTRY_VERIFY(map->setMapAppearance(QStringLiteral("ridge"), 100, 100));
    QVERIFY(!item("updatePluginPackage")->isEnabled());
    QVERIFY(!item("removePluginPackage")->isEnabled());
    tap(item("stylePlugin-example.styles"));
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("default"));
    tap(item("stylePlugin-example.styles"));
    QTRY_VERIFY(map->setMapAppearance(QStringLiteral("ridge"), 100, 100));
    tap(item("stylePlugin-example.styles"));
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("default"));
    tap(item("removePluginPackage"));
    auto *removeDialog = window->findChild<QObject *>(QStringLiteral("removePluginPackageDialog"));
    QVERIFY(removeDialog);
    QTRY_VERIFY(removeDialog->property("visible").toBool());
    QTRY_VERIFY(visibleText(QStringLiteral("OK")));
    saveScreenshot(window, QStringLiteral("phone-plugin-remove-confirm.png"));
    tap(visibleText(QStringLiteral("OK")));
    QTRY_VERIFY(packages.packages().isEmpty());
    QVERIFY(map->isExternalMapStyle(QStringLiteral("local")));
    bottom();
    auto *importPicker = window->findChild<QObject *>(QStringLiteral("importPluginPackagePicker"));
    QVERIFY(importPicker);
    QVERIFY(importPicker->setProperty("options", dontUseNativeDialog));
    QVERIFY(importPicker->setProperty("currentFolder", QUrl::fromLocalFile(directory.path())));
    tap(item("importPluginPackage"));
    QTRY_VERIFY(importPicker->property("visible").toBool());
    selectFile(importPicker, QStringLiteral("example.osf"));
    QTRY_COMPARE(packages.packages().size(), 1);
    QTest::qWait(500);
    bottom();
    tap(item("stylePlugin-example.styles"));
    QTRY_VERIFY(map->setMapAppearance(QStringLiteral("ridge"), 100, 100));
    QVERIFY(map->isExternalMapStyle(QStringLiteral("local")));
    saveScreenshot(window, QStringLiteral("phone-plugin-reinstalled.png"));
}

void MapViewTest::togglesPluginStylesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    BundledPlugins plugins(settings);
    PluginPackages packages(directory.filePath(QStringLiteral("packages")));
    QFile input(directory.filePath(QStringLiteral("example.osf")));
    const auto archive = MapDownloadFixtures::archiveBytes({{"items.json", renderManifest},
                                                            {"rendering/valley.render.xml", valleyStyle},
                                                            {"resources/ridge.render.xml", ridgeStyle}});
    QVERIFY(input.open(QIODevice::WriteOnly));
    QCOMPARE(input.write(archive), archive.size());
    input.close();
    QVERIFY2(packages.importPackage(QUrl::fromLocalFile(input.fileName())), qPrintable(packages.error()));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("pluginPackages"), QVariant::fromValue(&packages)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->setMapStyleDirectory(directory.filePath(QStringLiteral("styles")));
    packages.restoreEnabledStyles(*map, settings);
    auto *action = window->findChild<QObject *>(QStringLiteral("pluginsAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto enableButton = "stylePlugin-example.styles";
    QTRY_VERIFY(item(enableButton));
    auto *page = item("pluginsPage");
    QVERIFY(page);
    auto *scroll = page->property("flickable").value<QQuickItem *>();
    QVERIFY(scroll && QMetaObject::invokeMethod(scroll, "cancelFlick"));
    window->grabWindow();
    const qreal bottom = scroll->property("originY").toReal()
        + scroll->property("contentHeight").toReal() + scroll->property("bottomMargin").toReal()
        - scroll->height();
    QVERIFY(scroll->setProperty("contentY", bottom));
    QTRY_VERIFY(!scroll->property("moving").toBool());
    const auto buttonIsInViewport = [&] {
        const auto *button = item(enableButton);
        const QRectF viewport = scroll->mapRectToScene(scroll->boundingRect());
        return button && button->isVisible()
            && viewport.contains(button->mapRectToScene(button->boundingRect()));
    };
    QTRY_VERIFY(buttonIsInViewport());
    auto *touch = QTest::createTouchDevice();
    const auto tapStyleSwitch = [&] {
        const auto point = sceneCenter(item(enableButton));
        QVERIFY(QRect(QPoint(), window->size()).contains(point));
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    tapStyleSwitch();
    QTRY_COMPARE(item(enableButton)->property("text").toString(), QStringLiteral("Disable map styles"));
    QVERIFY(map->setMapAppearance(QStringLiteral("ridge"), 100, 100));
    saveScreenshot(window, QStringLiteral("phone-plugin-map-styles.png"));
    window->grabWindow();
    QTRY_VERIFY(buttonIsInViewport());
    tapStyleSwitch();
    QTRY_COMPARE(item(enableButton)->property("text").toString(), QStringLiteral("Enable map styles"));
    QCOMPARE(map->mapStyle(), QStringLiteral("default"));
}
