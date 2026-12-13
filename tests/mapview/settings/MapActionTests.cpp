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
    const auto xml = directory.filePath("catalog.xml");
    OnlineRasterSources sources(directory.filePath("installed.xml"), directory.filePath("tiles"), QUrl::fromLocalFile(xml));
    QVERIFY(installSurvey(sources, xml));
    QSettings settings(directory.filePath("quick-layer.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings, &profiles);
    profiles.setQuickActionsEnabled(true);
    QVERIFY(profiles.addQuickAction("mapoverlay.change"));
    QVERIFY(profiles.addQuickAction("mapsource.change"));
    QVERIFY(profiles.addQuickAction("mapstyle.change"));
    profiles.setMapQuickActionChoices("mapoverlay.change", {"online:Survey", "none"});
    profiles.setMapQuickActionChoices("mapsource.change", {QString::number(MapView::OfflineVector), "online:Survey"});
    profiles.setMapQuickActionChoices("mapstyle.change", {"default", "topo"});
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("onlineRasterSources"), QVariant::fromValue(&sources)},
                                 {QStringLiteral("startupMaps"), QVariantList{testMap()}}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    window->showMaximized();
    QTRY_COMPARE(window->visibility(), QWindow::Maximized);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_VERIFY(map->mapAvailable());
    map->setRasterLayersEnabled(true);
    MapSession session(*map, settings, &profiles, &sources);
    session.restore();
    waitForLayers(window);
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    const auto tap = [window, touch](QQuickItem *target) {
        const auto point = sceneCenter(target);
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
    };
    QTRY_VERIFY(item("quickActionsButton") && item("quickActionsButton")->isVisible());
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-mapoverlay.change") && item("quickActionRun-mapoverlay.change")->isVisible());
    tap(item("quickActionRun-mapoverlay.change"));
    QTRY_VERIFY(map->rasterOverlay());
    QCOMPARE(map->onlineRasterSource(MapView::OverlayRaster), QStringLiteral("Survey"));
    QCOMPARE(settings.value(QStringLiteral("map/onlineOverlaySource")).toString(), QStringLiteral("Survey"));
    saveScreenshot(window, QStringLiteral("phone-quick-map-overlay.png"));
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-mapoverlay.change") && item("quickActionRun-mapoverlay.change")->isVisible());
    tap(item("quickActionRun-mapoverlay.change"));
    QTRY_VERIFY(!map->rasterOverlay());
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-mapsource.change") && item("quickActionRun-mapsource.change")->isVisible());
    tap(item("quickActionRun-mapsource.change"));
    QTRY_COMPARE(map->mapSource(), MapView::OnlineRaster);
    QCOMPARE(map->onlineRasterSource(MapView::BaseRaster), QStringLiteral("Survey"));
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-mapstyle.change") && item("quickActionRun-mapstyle.change")->isVisible());
    tap(item("quickActionRun-mapstyle.change"));
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("topo"));
    profiles.setMapQuickActionShowsDialog("mapstyle.change", true);
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-mapstyle.change") && item("quickActionRun-mapstyle.change")->isVisible());
    tap(item("quickActionRun-mapstyle.change"));
    QTRY_VERIFY(item("mapQuickActionChoose-default") && item("mapQuickActionChoose-default")->isVisible());
    auto *chooser = window->findChild<QObject *>(QStringLiteral("mapQuickActionChooser"));
    QVERIFY(chooser);
    QTRY_VERIFY(chooser->property("opened").toBool());
    auto *defaultChoice = item("mapQuickActionChoose-default");
    auto *popupItem = qobject_cast<QQuickItem *>(chooser->property("contentItem").value<QObject *>());
    QVERIFY(popupItem);
    QTRY_VERIFY(QRect(QPoint(0, 0), window->size()).contains(sceneCenter(defaultChoice)));
    QTRY_VERIFY(popupItem->contains(popupItem->mapFromScene(sceneCenter(defaultChoice))));
    const auto tapChoice = [&](QQuickItem *choice) {
        QVERIFY(choice && choice->isVisible() && choice->isEnabled());
        QTRY_COMPARE(choice->width(), popupItem->width());
        QTRY_VERIFY(QRect(QPoint(0, 0), window->size()).contains(sceneCenter(choice)));
        QTRY_VERIFY(popupItem->contains(popupItem->mapFromScene(sceneCenter(choice))));
        QSignalSpy clicked(choice, SIGNAL(clicked()));
        QVERIFY(clicked.isValid());
        tap(choice);
        QCOMPARE(clicked.count(), 1);
    };
    tapChoice(defaultChoice);
    QTRY_VERIFY(!chooser->property("visible").toBool());
    QTRY_VERIFY2_WITH_TIMEOUT(map->mapStyle() == QStringLiteral("default"), qPrintable(map->mapStyleError()), 5000);
    // Cycling skips a disabled plugin style while retaining the configured choice.
    profiles.setMapQuickActionShowsDialog("mapstyle.change", false);
    const QStringList cycleStyles{"nautical", "topo"};
    profiles.setMapQuickActionChoices("mapstyle.change", cycleStyles);
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-mapstyle.change") && item("quickActionRun-mapstyle.change")->isVisible());
    tap(item("quickActionRun-mapstyle.change"));
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("topo"));
    QCOMPARE(profiles.mapQuickActionChoices("mapstyle.change"), cycleStyles);
    QVERIFY(map->setMapAppearance(QStringLiteral("default"), map->mapMagnifier(), map->mapTextScale()));
    profiles.setMapQuickActionShowsDialog("mapstyle.change", true);

    const auto runStyleAction = [&] {
        tap(item("quickActionsButton"));
        QTRY_VERIFY(item("quickActionRun-mapstyle.change") && item("quickActionRun-mapstyle.change")->isVisible());
        tap(item("quickActionRun-mapstyle.change"));
    };
    const QStringList unavailableStyles{"removed-custom-style", "nautical"};
    profiles.setMapQuickActionChoices("mapstyle.change", unavailableStyles);
    runStyleAction();
    QTest::qWait(300);
    QVERIFY(!chooser->property("visible").toBool());
    QCOMPARE(map->mapStyle(), QStringLiteral("default"));
    QCOMPARE(profiles.mapQuickActionChoices("mapstyle.change"), unavailableStyles);

    const QStringList savedStyles{"removed-custom-style", "nautical", "topo"};
    profiles.setMapQuickActionChoices("mapstyle.change", savedStyles);
    runStyleAction();
    QTRY_VERIFY(chooser->property("opened").toBool());
    QVERIFY(!item("mapQuickActionChoose-removed-custom-style"));
    QVERIFY(!item("mapQuickActionChoose-nautical"));
    QTRY_VERIFY(item("mapQuickActionChoose-topo") && item("mapQuickActionChoose-topo")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-quick-style-nautical-disabled.png"));
    tapChoice(item("mapQuickActionChoose-topo"));
    QTRY_VERIFY(!chooser->property("visible").toBool());
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("topo"));

    profiles.setMapQuickActionShowsDialog("mapstyle.change", false);
    QVERIFY(plugins.setEnabled(QStringLiteral("nauticalPlugin.plugin"), true));
    runStyleAction();
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("nautical"));
    profiles.setMapQuickActionShowsDialog("mapstyle.change", true);
    runStyleAction();
    QTRY_VERIFY(chooser->property("opened").toBool());
    QTRY_VERIFY(item("mapQuickActionChoose-nautical") && item("mapQuickActionChoose-nautical")->isVisible());
    QTRY_VERIFY(item("mapQuickActionChoose-topo") && item("mapQuickActionChoose-topo")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-quick-style-nautical-enabled.png"));
    tapChoice(item("mapQuickActionChoose-nautical"));
    QTRY_VERIFY(!chooser->property("visible").toBool());

    // The chosen value can outlive the menu snapshot when a plugin is disabled.
    QVERIFY(plugins.setEnabled(QStringLiteral("nauticalPlugin.plugin"), false));
    QVERIFY(map->setMapAppearance(QStringLiteral("topo"), map->mapMagnifier(), map->mapTextScale()));
    QVERIFY(QMetaObject::invokeMethod(window, "runQuickAction",
        Q_ARG(QVariant, QStringLiteral("mapstyle.change")), Q_ARG(QVariant, false),
        Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QStringLiteral("nautical"))));
    QCOMPARE(map->mapStyle(), QStringLiteral("topo"));
    profiles.setMapQuickActionShowsDialog("mapstyle.change", false);
    runStyleAction();
    QTRY_COMPARE(map->mapStyle(), QStringLiteral("topo"));
    QCOMPARE(profiles.mapQuickActionChoices("mapstyle.change"), savedStyles);
    settings.sync();
    QCOMPARE(settings.status(), QSettings::NoError);
    const auto copiedSettings = directory.filePath("quick-layer-reopened.ini");
    QVERIFY(QFile::copy(directory.filePath("quick-layer.ini"), copiedSettings));
    QSettings reopenedStyles(copiedSettings, QSettings::IniFormat);
    ApplicationProfiles restoredStyles(reopenedStyles);
    QCOMPARE(restoredStyles.mapQuickActionChoices("mapstyle.change"), savedStyles);
    profiles.setMapQuickActionChoices("mapstyle.change", {"default", "topo"});
    profiles.setMapQuickActionShowsDialog("mapstyle.change", true);

    // A removed custom style must not prevent choosing the remaining valid styles.
    const QStringList mixedStyles{"removed-custom-style", "default", "topo"};
    profiles.setMapQuickActionChoices("mapstyle.change", mixedStyles);
    runStyleAction();
    QTRY_VERIFY(chooser->property("opened").toBool());
    QVERIFY(!item("mapQuickActionChoose-removed-custom-style"));
    QTRY_VERIFY(item("mapQuickActionChoose-default") && item("mapQuickActionChoose-default")->isVisible());
    QTRY_VERIFY(item("mapQuickActionChoose-topo") && item("mapQuickActionChoose-topo")->isVisible());
    QTRY_VERIFY(popupItem->contains(popupItem->mapFromScene(sceneCenter(item("mapQuickActionChoose-default")))));
    saveScreenshot(window, QStringLiteral("phone-quick-style-mixed.png"));
    tapChoice(item("mapQuickActionChoose-default"));
    QTRY_VERIFY(!chooser->property("visible").toBool());
    QTRY_VERIFY2_WITH_TIMEOUT(map->mapStyle() == QStringLiteral("default"), qPrintable(map->mapStyleError()), 5000);
    QCOMPARE(profiles.mapQuickActionChoices("mapstyle.change"), mixedStyles);
    profiles.setMapQuickActionChoices("mapstyle.change", {"default", "topo"});

    // A configured local file can disappear after configuration. Keep the
    // current layer intact instead of replacing it with an invalid source.
    profiles.setMapQuickActionChoices("mapoverlay.change", {"local:file:///does-not-exist/tiles.sqlitedb"});
    tap(item("quickActionsButton"));
    QTRY_VERIFY(item("quickActionRun-mapoverlay.change") && item("quickActionRun-mapoverlay.change")->isVisible());
    tap(item("quickActionRun-mapoverlay.change"));
    QVERIFY(!map->rasterOverlay());
    QCOMPARE(map->onlineRasterSource(MapView::OverlayRaster), QStringLiteral("Survey"));
    profiles.setMapQuickActionChoices("mapoverlay.change", {"online:Survey", "none"});
    auto *profilesAction = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(profilesAction && QMetaObject::invokeMethod(profilesAction, "trigger"));
    QTRY_VERIFY(item("profilesPage") && item("profilesPage")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "configureQuickActionsRequested"));
    QTRY_VERIFY(item("quickActionsPage") && item("quickActionsPage")->isVisible());
    waitForLayers(window);
    QVERIFY(!item("quickActionOption-mapstyle.change-nautical"));
    profiles.setMapQuickActionChoices("mapstyle.change", savedStyles);
    QTRY_VERIFY(item("quickActionOption-mapstyle.change-nautical"));
    QVERIFY(item("quickActionOption-mapstyle.change-nautical")->property("checked").toBool());
    profiles.setMapQuickActionChoices("mapstyle.change", {"default", "topo"});
    QTRY_VERIFY(!item("quickActionOption-mapstyle.change-nautical"));
    QVERIFY(!item("quickActionOption-mapstyle.change-skimap"));
    QVERIFY(plugins.setEnabled(QStringLiteral("skimaps.plugin"), true));
    QTRY_VERIFY(item("quickActionOption-mapstyle.change-skimap"));
    auto *skiChoice = item("quickActionOption-mapstyle.change-skimap");
    auto *flick = skiChoice->parentItem();
    while (flick && !flick->property("contentY").isValid())
        flick = flick->parentItem();
    QVERIFY(flick);
    const auto visibleInClips = [window, flick](QQuickItem *control) {
        const auto center = control->mapToScene({control->width() / 2, control->height() / 2});
        if (!QRectF(QPointF(), QSizeF(window->size())).contains(center))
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
    const QPoint start(window->width() / 2, window->height() * 3 / 4);
    const QPoint end(window->width() / 2, window->height() / 3);
    for (int swipe = 0; swipe < 8 && (swipe == 0 || !visibleInClips(skiChoice)); ++swipe) {
        auto sequence = QTest::touchEvent(window, touch);
        sequence.press(0, start, window).commit();
        for (int step = 1; step <= 12; ++step) {
            QTest::qWait(20);
            sequence.move(0, start + (end - start) * step / 12, window).commit();
        }
        sequence.release(0, end, window).commit();
        QTest::qWait(500);
    }
    QTRY_VERIFY(!flick->property("moving").toBool());
    QVERIFY(flick->property("contentY").toReal() > initialY);
    QTRY_VERIFY(skiChoice->isVisible() && skiChoice->isEnabled());
    QVERIFY(visibleInClips(skiChoice));
    saveScreenshot(window, QStringLiteral("phone-ski-quick-action-option.png"));
    tap(skiChoice);
    QTRY_VERIFY(profiles.mapQuickActionChoices("mapstyle.change").contains("skimap"));
    QVERIFY(plugins.setEnabled(QStringLiteral("skimaps.plugin"), false));
    QTRY_VERIFY(item("quickActionOption-mapstyle.change-skimap"));
    ApplicationProfiles savedWithSki(settings);
    QVERIFY(savedWithSki.mapQuickActionChoices("mapstyle.change").contains("skimap"));
    skiChoice = item("quickActionOption-mapstyle.change-skimap");
    QTest::qWait(500);
    QVERIFY(skiChoice && visibleInClips(skiChoice));
    QVERIFY(skiChoice->property("checked").toBool());
    saveScreenshot(window, QStringLiteral("phone-ski-quick-action-retained.png"));
    tap(skiChoice);
    QTRY_VERIFY(!profiles.mapQuickActionChoices("mapstyle.change").contains("skimap"));
    QTRY_VERIFY(!item("quickActionOption-mapstyle.change-skimap"));
    auto *choice = item("quickActionOption-mapoverlay.change-online:Survey");
    QVERIFY(choice);
    revealControl(choice);
    QTRY_VERIFY(!flick->property("moving").toBool());
    QTRY_VERIFY(choice->isVisible() && choice->isEnabled() && visibleInClips(choice));
    QTest::qWait(500);
    QVERIFY(visibleInClips(choice));
    tap(choice);
    QTRY_VERIFY(!profiles.mapQuickActionChoices("mapoverlay.change").contains("online:Survey"));
    ApplicationProfiles reloaded(settings);
    QCOMPARE(reloaded.mapQuickActionChoices("mapoverlay.change"), (QStringList{"none"}));
    QVERIFY(reloaded.mapQuickActionShowsDialog("mapstyle.change"));
}
