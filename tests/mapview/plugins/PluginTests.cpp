#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Map/OnlineRasterMapLayerProvider.h>

#include "mapview/plugins/PluginTest.h"
#include "mapview/plugins/PluginPackageTestSupport.h"
#include "fixtures/MapDownloadFixtures.h"
#include "mapview/TestSupport.h"
#include "plugins/BundledPlugins.h"
#include "offline-maps/MapDownloads.h"
#include "map/MapView.h"
#include "map/LocalRasterSource.h"
#include "map/OnlineRasterSources.h"
#include "plugins/PluginPackages.h"
#include "routing/RecordedVoice.h"
#include "tracks/Tracks.h"
#include "places/MapMarkers.h"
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
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QTranslator>
#include <QtTest>

using namespace MapViewTestSupport;
using namespace PluginPackageTestSupport;

namespace {
struct PluginMapWindow {
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    MapView *map = nullptr;

    void open(BundledPlugins &plugins, PluginPackages &packages, QSettings &settings,
              const QString &styleDirectory)
    {
        engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                     {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                     {QStringLiteral("pluginPackages"), QVariant::fromValue(&packages)}});
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window && QTest::qWaitForWindowActive(window));
        map = window->findChild<MapView *>();
        QVERIFY(map);
        map->setMapStyleDirectory(styleDirectory);
        packages.restoreEnabledStyles(*map, settings);
        auto *action = window->findChild<QObject *>(QStringLiteral("pluginsAction"));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
        waitForLayers(window);
    }
};

}

void PluginTest::persistsBundledPlugins()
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



void PluginTest::togglesBundledPluginsWithTouch()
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
    auto *drawerTouch = QTest::createTouchDevice();
    tapDrawerAction(window, drawer, pluginsAction, drawerTouch,
                    QStringLiteral("phone-drawer-plugins-icon.png"));
    if (QTest::currentTestFailed()) return;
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

void PluginTest::togglesBundledPluginsOnDesktop()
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


void PluginTest::keepsFirstPluginVoiceForSameName()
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

void PluginTest::protectsInstalledVoiceFromOtherOwners()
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

void PluginTest::rejectsSwappedGpxSubfolderDuringInstall()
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

void PluginTest::downloadsAndroidPluginMapWithTouch()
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
    const auto scrollToEnd = [&](QQuickItem *scroll) {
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
    };
    scrollToEnd(scroll);
    if (QTest::currentTestFailed()) return;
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
    scrollToEnd(scroll);
    if (QTest::currentTestFailed()) return;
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
    scrollToEnd(scroll);
    if (QTest::currentTestFailed()) return;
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

void PluginTest::identifiesPluginPackageActions()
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

    PluginMapWindow fixture;
    fixture.open(plugins, packages, settings, directory.filePath(QStringLiteral("styles")));
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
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
    fixture.engine.retranslate();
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

void PluginTest::opensPluginPackageWithTouch()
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

    PluginMapWindow fixture;
    fixture.open(plugins, packages, settings, directory.filePath(QStringLiteral("styles")));
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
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

void PluginTest::opensPluginUpdateWithTouch()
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

void PluginTest::togglesPluginStylesWithTouch()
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

    PluginMapWindow fixture;
    fixture.open(plugins, packages, settings, directory.filePath(QStringLiteral("styles")));
    if (QTest::currentTestFailed())
        return;
    auto *window = fixture.window;
    auto *map = fixture.map;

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
