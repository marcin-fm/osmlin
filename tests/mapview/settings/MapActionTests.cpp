#include "MapActionTest.h"
#include "fixtures/MapDownloadFixtures.h"
#include "mapview/TestSupport.h"
#include "map/MapSession.h"
#include "plugins/BundledPlugins.h"
#include "map/MapView.h"
#include "map/OnlineRasterSources.h"
#include "settings/ApplicationProfiles.h"

#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace MapViewTestSupport;

namespace {
bool installSurvey(OnlineRasterSources &sources, const QString &catalog)
{
    if (!MapDownloadFixtures::writeFile(catalog, "<tile_sources>"
        "<tile_source name=\"Survey\" url_template=\"https://tiles.example/{z}/{x}/{y}.png\"/>"
        "</tile_sources>"))
        return false;
    sources.refresh();
    return QTest::qWaitFor([&sources] { return !sources.loading(); }) && sources.install("Survey");
}

class MapActionFixture
{
public:
    QTemporaryDir &directory;
    OnlineRasterSources sources{directory.filePath("installed.xml"), directory.filePath("tiles"),
                                QUrl::fromLocalFile(directory.filePath("catalog.xml"))};
    QSettings settings{directory.filePath("quick-layer.ini"), QSettings::IniFormat};
    ApplicationProfiles profiles{settings};
    BundledPlugins plugins{settings, &profiles};
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    MapView *map = nullptr;
    std::unique_ptr<MapSession> session;
    QPointingDevice *touch = nullptr;

    explicit MapActionFixture(QTemporaryDir &dir) : directory(dir) {}

    void setup(bool requiresMap = true)
    {
        QVERIFY(installSurvey(sources, directory.filePath("catalog.xml")));
        profiles.setQuickActionsEnabled(true);
        QVERIFY(profiles.addQuickAction("mapoverlay.change"));
        QVERIFY(profiles.addQuickAction("mapsource.change"));
        QVERIFY(profiles.addQuickAction("mapstyle.change"));
        profiles.setMapQuickActionChoices("mapoverlay.change", {"online:Survey", "none"});
        profiles.setMapQuickActionChoices("mapsource.change", {QString::number(MapView::OfflineVector), "online:Survey"});
        profiles.setMapQuickActionChoices("mapstyle.change", {"default", "topo"});
        QVariantMap properties{{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                               {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                               {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                               {QStringLiteral("onlineRasterSources"), QVariant::fromValue(&sources)}};
        if (requiresMap)
            properties.insert(QStringLiteral("startupMaps"), QVariantList{testMap()});
        engine.setInitialProperties(properties);
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
        QCOMPARE(engine.rootObjects().size(), 1);
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QVERIFY(window && QTest::qWaitForWindowActive(window));
        window->showMaximized();
        QTRY_COMPARE(window->visibility(), QWindow::Maximized);
        map = window->findChild<MapView *>();
        QVERIFY(map);
        if (requiresMap) {
            QTRY_VERIFY(map->mapAvailable());
            map->setRasterLayersEnabled(true);
            session = std::make_unique<MapSession>(*map, settings, &profiles, &sources);
            session->restore();
        }
        waitForLayers(window);
        if (QTest::currentTestFailed())
            return;
        touch = QTest::createTouchDevice();
    }

    QQuickItem *item(const char *name) const
    {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    }

    void tap(QQuickItem *target) const
    {
        const auto point = sceneCenter(target);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    }
};
}

void MapActionTest::disabledRasterLayerQuickActions()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto catalog = directory.filePath("catalog.xml");
    OnlineRasterSources sources(directory.filePath("installed.xml"), directory.filePath("tiles"),
                                QUrl::fromLocalFile(catalog));
    QVERIFY(installSurvey(sources, catalog));
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("onlineRasterSources"), QVariant::fromValue(&sources)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = engine.rootObjects().first();
    auto *map = window->findChild<MapView *>();
    auto *chooser = window->findChild<QObject *>(QStringLiteral("mapQuickActionChooser"));
    QVERIFY(map && chooser);
    QVERIFY(map->setOnlineRasterSource(MapView::OverlayRaster, &sources, "Survey"));
    QVERIFY(map->setOnlineRasterSource(MapView::UnderlayRaster, &sources, "Survey"));
    map->setRasterOverlay(true);
    map->setRasterUnderlay(true);
    map->setRasterLayersEnabled(true);
    for (const auto &action : {QStringLiteral("mapoverlay.change"), QStringLiteral("mapunderlay.change")}) {
        profiles.setMapQuickActionChoices(action, {"online:Survey", "none"});
        profiles.setMapQuickActionShowsDialog(action, true);
        QVERIFY(QMetaObject::invokeMethod(window, "runQuickAction",
            Q_ARG(QVariant, action), Q_ARG(QVariant, false), Q_ARG(QVariant, QVariant()),
            Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QVariant())));
        QTRY_VERIFY(chooser->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(chooser, "close"));
        QTRY_VERIFY(!chooser->property("visible").toBool());
        QVERIFY(map->rasterOverlay());
        QVERIFY(map->rasterUnderlay());
    }
    map->setRasterLayersEnabled(false);
    QVERIFY(!map->rasterLayersEnabled());
    QVERIFY(map->rasterOverlay());
    QVERIFY(map->rasterUnderlay());
    for (const auto &action : {QStringLiteral("mapoverlay.change"), QStringLiteral("mapunderlay.change")}) {
        for (const QVariant &choice : {QVariant(), QVariant(QStringLiteral("none"))}) {
            QVERIFY(QMetaObject::invokeMethod(window, "runQuickAction",
                Q_ARG(QVariant, action), Q_ARG(QVariant, false), Q_ARG(QVariant, QVariant()),
                Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, choice)));
            QVERIFY(!chooser->property("visible").toBool());
            QVERIFY(map->rasterOverlay());
            QVERIFY(map->rasterUnderlay());
            QCOMPARE(map->onlineRasterSource(MapView::OverlayRaster), QStringLiteral("Survey"));
            QCOMPARE(map->onlineRasterSource(MapView::UnderlayRaster), QStringLiteral("Survey"));
        }
    }
}

void MapActionTest::mapLayerQuickActionsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapActionFixture ui(directory);
    ui.setup();
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(ui.item("quickActionsButton") && ui.item("quickActionsButton")->isVisible());
    ui.tap(ui.item("quickActionsButton"));
    QTRY_VERIFY(ui.item("quickActionRun-mapoverlay.change") && ui.item("quickActionRun-mapoverlay.change")->isVisible());
    ui.tap(ui.item("quickActionRun-mapoverlay.change"));
    QTRY_VERIFY(ui.map->rasterOverlay());
    QCOMPARE(ui.map->onlineRasterSource(MapView::OverlayRaster), QStringLiteral("Survey"));
    QCOMPARE(ui.settings.value(QStringLiteral("map/onlineOverlaySource")).toString(), QStringLiteral("Survey"));
    saveScreenshot(ui.window, QStringLiteral("phone-quick-map-overlay.png"));
    ui.tap(ui.item("quickActionsButton"));
    QTRY_VERIFY(ui.item("quickActionRun-mapoverlay.change") && ui.item("quickActionRun-mapoverlay.change")->isVisible());
    ui.tap(ui.item("quickActionRun-mapoverlay.change"));
    QTRY_VERIFY(!ui.map->rasterOverlay());
    ui.tap(ui.item("quickActionsButton"));
    QTRY_VERIFY(ui.item("quickActionRun-mapsource.change") && ui.item("quickActionRun-mapsource.change")->isVisible());
    ui.tap(ui.item("quickActionRun-mapsource.change"));
    QTRY_COMPARE(ui.map->mapSource(), MapView::OnlineRaster);
    QCOMPARE(ui.map->onlineRasterSource(MapView::BaseRaster), QStringLiteral("Survey"));
    // A configured local file can disappear after configuration. Keep the
    // current layer intact instead of replacing it with an invalid source.
    ui.profiles.setMapQuickActionChoices("mapoverlay.change", {"local:file:///does-not-exist/tiles.sqlitedb"});
    ui.tap(ui.item("quickActionsButton"));
    QTRY_VERIFY(ui.item("quickActionRun-mapoverlay.change") && ui.item("quickActionRun-mapoverlay.change")->isVisible());
    ui.tap(ui.item("quickActionRun-mapoverlay.change"));
    QVERIFY(!ui.map->rasterOverlay());
    QCOMPARE(ui.map->onlineRasterSource(MapView::OverlayRaster), QStringLiteral("Survey"));
}

void MapActionTest::mapStyleQuickActionsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapActionFixture ui(directory);
    ui.setup();
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(ui.item("quickActionsButton") && ui.item("quickActionsButton")->isVisible());
    ui.tap(ui.item("quickActionsButton"));
    QTRY_VERIFY(ui.item("quickActionRun-mapstyle.change") && ui.item("quickActionRun-mapstyle.change")->isVisible());
    ui.tap(ui.item("quickActionRun-mapstyle.change"));
    QTRY_COMPARE(ui.map->mapStyle(), QStringLiteral("topo"));
    ui.profiles.setMapQuickActionShowsDialog("mapstyle.change", true);
    ui.tap(ui.item("quickActionsButton"));
    QTRY_VERIFY(ui.item("quickActionRun-mapstyle.change") && ui.item("quickActionRun-mapstyle.change")->isVisible());
    ui.tap(ui.item("quickActionRun-mapstyle.change"));
    QTRY_VERIFY(ui.item("mapQuickActionChoose-default") && ui.item("mapQuickActionChoose-default")->isVisible());
    auto *chooser = ui.window->findChild<QObject *>(QStringLiteral("mapQuickActionChooser"));
    QVERIFY(chooser);
    QTRY_VERIFY(chooser->property("opened").toBool());
    auto *defaultChoice = ui.item("mapQuickActionChoose-default");
    auto *popupItem = qobject_cast<QQuickItem *>(chooser->property("contentItem").value<QObject *>());
    QVERIFY(popupItem);
    QTRY_VERIFY(QRect(QPoint(0, 0), ui.window->size()).contains(sceneCenter(defaultChoice)));
    QTRY_VERIFY(popupItem->contains(popupItem->mapFromScene(sceneCenter(defaultChoice))));
    const auto tapChoice = [&](QQuickItem *choice) {
        QVERIFY(choice && choice->isVisible() && choice->isEnabled());
        QTRY_COMPARE(choice->width(), popupItem->width());
        QTRY_VERIFY(QRect(QPoint(0, 0), ui.window->size()).contains(sceneCenter(choice)));
        QTRY_VERIFY(popupItem->contains(popupItem->mapFromScene(sceneCenter(choice))));
        QSignalSpy clicked(choice, SIGNAL(clicked()));
        QVERIFY(clicked.isValid());
        ui.tap(choice);
        QCOMPARE(clicked.count(), 1);
    };
    tapChoice(defaultChoice);
    QTRY_VERIFY(!chooser->property("visible").toBool());
    QTRY_VERIFY2_WITH_TIMEOUT(ui.map->mapStyle() == QStringLiteral("default"), qPrintable(ui.map->mapStyleError()), 5000);
    // Cycling skips a disabled plugin style while retaining the configured choice.
    ui.profiles.setMapQuickActionShowsDialog("mapstyle.change", false);
    const QStringList cycleStyles{"nautical", "topo"};
    ui.profiles.setMapQuickActionChoices("mapstyle.change", cycleStyles);
    ui.tap(ui.item("quickActionsButton"));
    QTRY_VERIFY(ui.item("quickActionRun-mapstyle.change") && ui.item("quickActionRun-mapstyle.change")->isVisible());
    ui.tap(ui.item("quickActionRun-mapstyle.change"));
    QTRY_COMPARE(ui.map->mapStyle(), QStringLiteral("topo"));
    QCOMPARE(ui.profiles.mapQuickActionChoices("mapstyle.change"), cycleStyles);
    QVERIFY(ui.map->setMapAppearance(QStringLiteral("default"), ui.map->mapMagnifier(), ui.map->mapTextScale()));
    ui.profiles.setMapQuickActionShowsDialog("mapstyle.change", true);

    const auto runStyleAction = [&] {
        ui.tap(ui.item("quickActionsButton"));
        QTRY_VERIFY(ui.item("quickActionRun-mapstyle.change") && ui.item("quickActionRun-mapstyle.change")->isVisible());
        ui.tap(ui.item("quickActionRun-mapstyle.change"));
    };
    const QStringList unavailableStyles{"removed-custom-style", "nautical"};
    ui.profiles.setMapQuickActionChoices("mapstyle.change", unavailableStyles);
    runStyleAction();
    QTest::qWait(300);
    QVERIFY(!chooser->property("visible").toBool());
    QCOMPARE(ui.map->mapStyle(), QStringLiteral("default"));
    QCOMPARE(ui.profiles.mapQuickActionChoices("mapstyle.change"), unavailableStyles);

    const QStringList savedStyles{"removed-custom-style", "nautical", "topo"};
    ui.profiles.setMapQuickActionChoices("mapstyle.change", savedStyles);
    runStyleAction();
    QTRY_VERIFY(chooser->property("opened").toBool());
    QVERIFY(!ui.item("mapQuickActionChoose-removed-custom-style"));
    QVERIFY(!ui.item("mapQuickActionChoose-nautical"));
    QTRY_VERIFY(ui.item("mapQuickActionChoose-topo") && ui.item("mapQuickActionChoose-topo")->isVisible());
    saveScreenshot(ui.window, QStringLiteral("phone-quick-style-nautical-disabled.png"));
    tapChoice(ui.item("mapQuickActionChoose-topo"));
    QTRY_VERIFY(!chooser->property("visible").toBool());
    QTRY_COMPARE(ui.map->mapStyle(), QStringLiteral("topo"));

    ui.profiles.setMapQuickActionShowsDialog("mapstyle.change", false);
    QVERIFY(ui.plugins.setEnabled(QStringLiteral("nauticalPlugin.plugin"), true));
    runStyleAction();
    QTRY_COMPARE(ui.map->mapStyle(), QStringLiteral("nautical"));
    ui.profiles.setMapQuickActionShowsDialog("mapstyle.change", true);
    runStyleAction();
    QTRY_VERIFY(chooser->property("opened").toBool());
    QTRY_VERIFY(ui.item("mapQuickActionChoose-nautical") && ui.item("mapQuickActionChoose-nautical")->isVisible());
    QTRY_VERIFY(ui.item("mapQuickActionChoose-topo") && ui.item("mapQuickActionChoose-topo")->isVisible());
    saveScreenshot(ui.window, QStringLiteral("phone-quick-style-nautical-enabled.png"));
    tapChoice(ui.item("mapQuickActionChoose-nautical"));
    QTRY_VERIFY(!chooser->property("visible").toBool());

    // The chosen value can outlive the menu snapshot when a plugin is disabled.
    QVERIFY(ui.plugins.setEnabled(QStringLiteral("nauticalPlugin.plugin"), false));
    QVERIFY(ui.map->setMapAppearance(QStringLiteral("topo"), ui.map->mapMagnifier(), ui.map->mapTextScale()));
    QVERIFY(QMetaObject::invokeMethod(ui.window, "runQuickAction",
        Q_ARG(QVariant, QStringLiteral("mapstyle.change")), Q_ARG(QVariant, false),
        Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QStringLiteral("nautical"))));
    QCOMPARE(ui.map->mapStyle(), QStringLiteral("topo"));
    ui.profiles.setMapQuickActionShowsDialog("mapstyle.change", false);
    runStyleAction();
    QTRY_COMPARE(ui.map->mapStyle(), QStringLiteral("topo"));
    QCOMPARE(ui.profiles.mapQuickActionChoices("mapstyle.change"), savedStyles);
    ui.settings.sync();
    QCOMPARE(ui.settings.status(), QSettings::NoError);
    const auto copiedSettings = directory.filePath("quick-layer-reopened.ini");
    QVERIFY(QFile::copy(directory.filePath("quick-layer.ini"), copiedSettings));
    QSettings reopenedStyles(copiedSettings, QSettings::IniFormat);
    ApplicationProfiles restoredStyles(reopenedStyles);
    QCOMPARE(restoredStyles.mapQuickActionChoices("mapstyle.change"), savedStyles);
    ui.profiles.setMapQuickActionChoices("mapstyle.change", {"default", "topo"});
    ui.profiles.setMapQuickActionShowsDialog("mapstyle.change", true);

    // A removed custom style must not prevent choosing the remaining valid styles.
    const QStringList mixedStyles{"removed-custom-style", "default", "topo"};
    ui.profiles.setMapQuickActionChoices("mapstyle.change", mixedStyles);
    runStyleAction();
    QTRY_VERIFY(chooser->property("opened").toBool());
    QVERIFY(!ui.item("mapQuickActionChoose-removed-custom-style"));
    QTRY_VERIFY(ui.item("mapQuickActionChoose-default") && ui.item("mapQuickActionChoose-default")->isVisible());
    QTRY_VERIFY(ui.item("mapQuickActionChoose-topo") && ui.item("mapQuickActionChoose-topo")->isVisible());
    QTRY_VERIFY(popupItem->contains(popupItem->mapFromScene(sceneCenter(ui.item("mapQuickActionChoose-default")))));
    saveScreenshot(ui.window, QStringLiteral("phone-quick-style-mixed.png"));
    tapChoice(ui.item("mapQuickActionChoose-default"));
    QTRY_VERIFY(!chooser->property("visible").toBool());
    QTRY_VERIFY2_WITH_TIMEOUT(ui.map->mapStyle() == QStringLiteral("default"), qPrintable(ui.map->mapStyleError()), 5000);
    QCOMPARE(ui.profiles.mapQuickActionChoices("mapstyle.change"), mixedStyles);
}

void MapActionTest::quickActionOptionsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapActionFixture ui(directory);
    ui.setup(false);
    if (QTest::currentTestFailed())
        return;
    const QStringList savedStyles{"removed-custom-style", "nautical", "topo"};
    ui.profiles.setMapQuickActionShowsDialog("mapstyle.change", true);
    QCOMPARE(ui.profiles.mapQuickActionChoices("mapoverlay.change"), (QStringList{"online:Survey", "none"}));
    QCOMPARE(ui.profiles.mapQuickActionChoices("mapstyle.change"), (QStringList{"default", "topo"}));
    QVERIFY(ui.profiles.mapQuickActionShowsDialog("mapstyle.change"));
    QVERIFY(!ui.plugins.activeIds().contains("nauticalPlugin.plugin"));
    QVERIFY(!ui.plugins.activeIds().contains("skimaps.plugin"));
    auto *profilesAction = ui.window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(profilesAction && QMetaObject::invokeMethod(profilesAction, "trigger"));
    QTRY_VERIFY(ui.item("profilesPage") && ui.item("profilesPage")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(ui.item("profilesPage"), "configureQuickActionsRequested"));
    QTRY_VERIFY(ui.item("quickActionsPage") && ui.item("quickActionsPage")->isVisible());
    waitForLayers(ui.window);
    QVERIFY(!ui.item("quickActionOption-mapstyle.change-nautical"));
    ui.profiles.setMapQuickActionChoices("mapstyle.change", savedStyles);
    QTRY_VERIFY(ui.item("quickActionOption-mapstyle.change-nautical"));
    QVERIFY(ui.item("quickActionOption-mapstyle.change-nautical")->property("checked").toBool());
    ui.profiles.setMapQuickActionChoices("mapstyle.change", {"default", "topo"});
    QTRY_VERIFY(!ui.item("quickActionOption-mapstyle.change-nautical"));
    QVERIFY(!ui.item("quickActionOption-mapstyle.change-skimap"));
    QVERIFY(ui.plugins.setEnabled(QStringLiteral("skimaps.plugin"), true));
    QTRY_VERIFY(ui.item("quickActionOption-mapstyle.change-skimap"));
    auto *skiChoice = ui.item("quickActionOption-mapstyle.change-skimap");
    auto *flick = skiChoice->parentItem();
    while (flick && !flick->property("contentY").isValid())
        flick = flick->parentItem();
    QVERIFY(flick);
    const auto visibleInClips = [&ui, flick](QQuickItem *control) {
        const auto center = control->mapToScene({control->width() / 2, control->height() / 2});
        if (!QRectF(QPointF(), QSizeF(ui.window->size())).contains(center))
            return false;
        if (!flick->contains(flick->mapFromScene(center)))
            return false;
        for (auto *parent = control->parentItem(); parent; parent = parent->parentItem()) {
            if (parent->clip() && !parent->contains(parent->mapFromScene(center)))
                return false;
        }
        return true;
    };
    const auto initialY = flick->property("contentY").toReal();
    const QPoint start(ui.window->width() / 2, ui.window->height() * 3 / 4);
    const QPoint end(ui.window->width() / 2, ui.window->height() / 3);
    for (int swipe = 0; swipe < 8 && (swipe == 0 || !visibleInClips(skiChoice)); ++swipe) {
        auto sequence = QTest::touchEvent(ui.window, ui.touch);
        sequence.press(0, start, ui.window).commit();
        for (int step = 1; step <= 12; ++step) {
            QTest::qWait(20);
            sequence.move(0, start + (end - start) * step / 12, ui.window).commit();
        }
        sequence.release(0, end, ui.window).commit();
        QTest::qWait(500);
    }
    QTRY_VERIFY(!flick->property("moving").toBool());
    QVERIFY(flick->property("contentY").toReal() > initialY);
    QTRY_VERIFY(skiChoice->isVisible() && skiChoice->isEnabled());
    QVERIFY(visibleInClips(skiChoice));
    saveScreenshot(ui.window, QStringLiteral("phone-ski-quick-action-option.png"));
    ui.tap(skiChoice);
    QTRY_VERIFY(ui.profiles.mapQuickActionChoices("mapstyle.change").contains("skimap"));
    QVERIFY(ui.plugins.setEnabled(QStringLiteral("skimaps.plugin"), false));
    QTRY_VERIFY(ui.item("quickActionOption-mapstyle.change-skimap"));
    ApplicationProfiles savedWithSki(ui.settings);
    QVERIFY(savedWithSki.mapQuickActionChoices("mapstyle.change").contains("skimap"));
    skiChoice = ui.item("quickActionOption-mapstyle.change-skimap");
    QTest::qWait(500);
    QVERIFY(skiChoice && visibleInClips(skiChoice));
    QVERIFY(skiChoice->property("checked").toBool());
    saveScreenshot(ui.window, QStringLiteral("phone-ski-quick-action-retained.png"));
    ui.tap(skiChoice);
    QTRY_VERIFY(!ui.profiles.mapQuickActionChoices("mapstyle.change").contains("skimap"));
    QTRY_VERIFY(!ui.item("quickActionOption-mapstyle.change-skimap"));
    auto *choice = ui.item("quickActionOption-mapoverlay.change-online:Survey");
    QVERIFY(choice);
    revealControl(choice);
    QTRY_VERIFY(!flick->property("moving").toBool());
    QTRY_VERIFY(choice->isVisible() && choice->isEnabled() && visibleInClips(choice));
    QTest::qWait(500);
    QVERIFY(visibleInClips(choice));
    ui.tap(choice);
    QTRY_VERIFY(!ui.profiles.mapQuickActionChoices("mapoverlay.change").contains("online:Survey"));
    ApplicationProfiles reloaded(ui.settings);
    QCOMPARE(reloaded.mapQuickActionChoices("mapoverlay.change"), (QStringList{"none"}));
    QVERIFY(reloaded.mapQuickActionShowsDialog("mapstyle.change"));
}
