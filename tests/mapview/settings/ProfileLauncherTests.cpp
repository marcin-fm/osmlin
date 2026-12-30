#include "mapview/settings/scenarios/SettingsScenariosTest.h"
#include "profiles/ProfilesTest.h"
#include "ProfilesTestSupport.h"
#include "mapview/desktop/DesktopDrawer.h"
#include "mapview/TestSupport.h"
#include "mapview/MainWindow.h"
#include "mapview/CheckedTouch.h"
#include "map/MapView.h"
#include "settings/ApplicationProfiles.h"
#include "backup/ProfileArchive.h"
#include "places/Favorites.h"

#include <QAccessible>
#include <QColor>
#include <QFile>
#include <QGuiApplication>
#include <QJSValue>
#include <QJsonObject>
#include <QLineF>
#include <QMetaType>
#include <QPointF>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QStringList>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariant>
#include <QtTest>

using namespace MapViewTestSupport;

static void checkCompactSearchPalette(QQuickWindow *window, MapView *map)
{
    auto *compactSearch = sceneItem(window->contentItem(), QStringLiteral("compactAction-searchAction"));
    QTRY_VERIFY(compactSearch && compactSearch->isVisible());
    auto *searchIcon = compactSearch->property("contentItem").value<QQuickItem *>();
    QVERIFY(searchIcon);
    const auto originalPalette = map->palette();
    for (const auto &entry : {qMakePair(MapView::Day, QStringLiteral("drawer-search-light.svg")),
                              qMakePair(MapView::Night, QStringLiteral("drawer-search-dark.svg"))}) {
        map->setPalette(entry.first);
        const auto url = QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/") + entry.second);
        QTRY_COMPARE(searchIcon->property("source").toUrl(), url);
        QVERIFY(QFile::exists(QStringLiteral(":/qt/qml/Osmlin/") + entry.second));
    }
    map->setPalette(originalPalette);
}

static void configureCompactMap(QQuickWindow *window, MapView *map, QPointingDevice *&compactTouch)
{
    auto *compactConfigure = sceneItem(window->contentItem(), QStringLiteral("compactConfigureMap"));
    compactTouch = QTest::createTouchDevice();
    QVERIFY(CheckedTouch::tapControl(window, compactTouch, compactConfigure));
    QQuickItem *compactConfigPage = nullptr;
    QTRY_VERIFY((compactConfigPage = sceneItem(window->contentItem(), QStringLiteral("configureMapPage")))
                && compactConfigPage->isVisible());
    QVERIFY(profileLayersReady(window));
    QQuickItem *configScroll = nullptr;
    QTRY_VERIFY((configScroll = compactConfigPage->property("flickable").value<QQuickItem *>())
                && configScroll->isVisible() && configScroll->width() > 0
                && configScroll->height() > 0
                && configScroll->property("contentHeight").toReal() > configScroll->height()
                && configScroll->property("atYBeginning").toBool()
                && !configScroll->property("moving").toBool());
    saveScreenshot(window, QStringLiteral("phone-configure-map-initial.png"));
    const auto configStartY = configScroll->property("contentY").toReal();
    const auto configStart = configScroll->mapToScene(QPointF(configScroll->width() * 0.6,
                                                               configScroll->height() * 0.8)).toPoint();
    const auto configEnd = configScroll->mapToScene(QPointF(configScroll->width() * 0.6,
                                                             configScroll->height() * 0.3)).toPoint();
    const auto scrollConfiguration = [&](QPoint end) {
        QTest::touchEvent(window, compactTouch).press(0, configStart, window);
        QTest::qWait(50);
        QTest::touchEvent(window, compactTouch).move(0, (configStart + end) / 2, window);
        QTest::qWait(50);
        QTest::touchEvent(window, compactTouch).move(0, end, window);
        QTest::qWait(50);
        QTest::touchEvent(window, compactTouch).release(0, end, window);
        QTRY_VERIFY(!configScroll->property("moving").toBool());
    };
    scrollConfiguration(configEnd);
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(configScroll->property("contentY").toReal() > configStartY + 30);
    saveScreenshot(window, QStringLiteral("phone-configure-map-touch-scrolled.png"));
    auto *poiLabels = sceneItem(window->contentItem(), QStringLiteral("showPoiLabels"));
    QTRY_VERIFY(poiLabels && poiLabels->isVisible());
    auto *poiIndicator = poiLabels->property("indicator").value<QQuickItem *>();
    QVERIFY(poiIndicator);
    const auto indicatorEnd = poiIndicator->mapToItem(configScroll, QPointF(poiIndicator->width(), 0));
    const auto indicatorStart = poiIndicator->mapToItem(configScroll, QPointF());
    if (QGuiApplication::layoutDirection() == Qt::RightToLeft)
        QVERIFY(indicatorStart.x() >= 16);
    else
        QVERIFY(indicatorEnd.x() <= configScroll->width() - 16);
    const bool labelsWereShown = map->showPoiLabels();
    const auto poiPoint = sceneCenter(poiIndicator);
    QTest::touchEvent(window, compactTouch).press(0, poiPoint, window);
    QTest::touchEvent(window, compactTouch).release(0, poiPoint, window);
    QTRY_COMPARE(map->showPoiLabels(), !labelsWereShown);
    map->setShowPoiLabels(labelsWereShown);
    const auto transportOption = QStringLiteral("transportStops");
    const auto transportIndicator = [&]() -> QQuickItem * {
        auto *row = sceneItem(window->contentItem(), transportOption);
        if (!row || !row->isVisible() || !row->isEnabled())
            return nullptr;
        auto *indicator = row->property("indicator").value<QQuickItem *>();
        if (!indicator || !configScroll->contains(indicator->mapToItem(
                              configScroll, indicator->boundingRect().center())))
            return nullptr;
        return indicator;
    };
    for (int attempt = 0; attempt < 4 && !transportIndicator(); ++attempt) {
        scrollConfiguration((configStart + configEnd) / 2);
        QVERIFY(!QTest::currentTestFailed());
    }
    QTRY_VERIFY(transportIndicator());
    const bool stopsWereShown = map->renderOptions().contains(transportOption);
    saveScreenshot(window, QStringLiteral("phone-configure-map-transport-stops-before.png"));
    QVERIFY(CheckedTouch::tapControl(window, compactTouch, transportIndicator()));
    QTRY_COMPARE(map->renderOptions().contains(transportOption), !stopsWereShown);
    saveScreenshot(window, QStringLiteral("phone-configure-map-transport-stops-after.png"));
    QTRY_VERIFY(transportIndicator());
    QVERIFY(CheckedTouch::tapControl(window, compactTouch, transportIndicator()));
    QTRY_COMPARE(map->renderOptions().contains(transportOption), stopsWereShown);
    for (int attempt = 0; attempt < 12 && !configScroll->property("atYEnd").toBool(); ++attempt) {
        scrollConfiguration(configEnd);
        QVERIFY(!QTest::currentTestFailed());
    }
    QVERIFY(configScroll->property("atYEnd").toBool());
    saveScreenshot(window, QStringLiteral("phone-configure-map-bottom.png"));
    QVERIFY(QMetaObject::invokeMethod(compactConfigPage, "closeRequested"));
    QVERIFY(profileLayersReady(window));
}

static void openCompactRoute(QQuickWindow *window, MapView *map, QPointingDevice *compactTouch)
{
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.16, 56.93}, 16);
    QTRY_VERIFY(map->mapAvailable());
    auto *compactRoute = sceneItem(window->contentItem(), QStringLiteral("compactAction-routeAction"));
    QVERIFY(compactRoute && compactRoute->isVisible() && compactRoute->isEnabled());
    QVERIFY(compactRoute->width() >= 48 && compactRoute->height() >= 48);
    auto *routeAccessible = QAccessible::queryAccessibleInterface(compactRoute);
    QVERIFY(routeAccessible);
    QCOMPARE(routeAccessible->text(QAccessible::Name), QStringLiteral("Directions"));
    const auto previousPalette = map->palette();
    for (const auto palette : {MapView::Day, MapView::Night}) {
        map->setPalette(palette);
        QTRY_COMPARE(map->nightColors(), palette == MapView::Night);
        QTRY_VERIFY(compactRoute->isVisible() && compactRoute->isEnabled());
        const auto routePoint = sceneCenter(compactRoute);
        QTest::touchEvent(window, compactTouch).press(0, routePoint, window);
        QTest::touchEvent(window, compactTouch).release(0, routePoint, window);
        QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("routePanel"))->isVisible());
        QVERIFY(!sceneItem(window->contentItem(), QStringLiteral("compactMapActions"))->isVisible());
        map->routePlanner()->clear();
        QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("compactMapActions"))->isVisible());
    }
    map->setPalette(previousPalette);
}

namespace {
class LauncherWindow
{
    const QTemporaryDir directory;
    QSettings settings{directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat};
    ApplicationProfiles profiles{settings};
    Favorites favorites{directory.filePath(QStringLiteral("favorites.gpx"))};
    const QPointF home{24.159547, 56.92607};
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
    MapView *map = nullptr;
    QObject *drawer = nullptr;
    QString customCar;
    QString customTruck;
    const QColor walkingColor{QStringLiteral("#e14030")};
    const QColor carColor{QStringLiteral("#2470d0")};
    const struct {
        QString id;
        QString routing;
        QString derived;
        QString subtitle;
    } importedProfiles[8] = {
        {"import_known", "car", "default", "Type: Car"},
        {"import_derived", "car", "truck", "Type: Truck"},
        {"import_motorcycle", "car", "motorcycle", "Type: Motorcycle"},
        {"import_wrong_derived", "bicycle", "truck", "User profile"},
        {"import_future_derived", "car", "future", "User profile"},
        {"import_case_derived", "CAR", "truck", "User profile"},
        {"import_missing", "car", QString(), "User profile"},
        {"import_unknown", "future_router", "default", "User profile"},
    };
    static QVariantMap profileById(const ApplicationProfiles &model, const QString &id) {
        for (const auto &entry : model.profiles()) {
            const auto row = entry.toMap();
            if (row.value(QStringLiteral("id")).toString() == id)
                return row;
        }
        return QVariantMap();
    }

public:
    void prepare()
    {
        QVERIFY(directory.isValid());
        for (const auto &example : importedProfiles) {
            const QJsonObject prefs = example.derived.isNull()
                ? QJsonObject{} : QJsonObject{{"derived_profile", example.derived}};
            const auto path = directory.filePath(example.id + QStringLiteral(".osf"));
            const ProfileArchive::Profile source{example.id, example.id, QStringLiteral("car"),
                                                 example.routing, prefs, {}, {}};
            QVERIFY2(ProfileArchive::write(path, source), qPrintable(example.id));
            QVERIFY2(profiles.importProfiles(QUrl::fromLocalFile(path)).isEmpty(), qPrintable(example.id));
        }
        profiles.setPluginProfiles(QStringLiteral("example.plugin"),
            {{QStringLiteral("plugin_derived"), QStringLiteral("Plugin derived"), QStringLiteral("car"),
              QStringLiteral("car"), {{"derived_profile", "truck"}}, {{"routingProfile", "car"}}, {}}});
        const auto subtitleIdentity = [&](const ApplicationProfiles &model, const QString &id) {
            return profileById(model, id).value(QStringLiteral("subtitleRoutingProfile")).toString();
        };
        QCOMPARE(subtitleIdentity(profiles, QStringLiteral("import_derived")), QStringLiteral("truck"));
        QCOMPARE(subtitleIdentity(profiles, QStringLiteral("plugin_derived")), QString());
        QCOMPARE(profiles.routingProfileFor(QStringLiteral("import_derived")), QStringLiteral("car"));
        {
            ApplicationProfiles restored(settings);
            QCOMPARE(subtitleIdentity(restored, QStringLiteral("import_derived")), QStringLiteral("truck"));
            QCOMPARE(restored.routingProfileFor(QStringLiteral("import_derived")), QStringLiteral("car"));
            QCOMPARE(subtitleIdentity(restored, QStringLiteral("plugin_derived")), QString());
        }
        customCar = profiles.createProfile(QStringLiteral("car"), QStringLiteral("Custom car"));
        QVERIFY(!customCar.isEmpty());
        customTruck = profiles.createProfile(QStringLiteral("truck"), QStringLiteral("Custom truck"));
        QVERIFY(!customTruck.isEmpty());
        for (const auto &id : {QStringLiteral("boat"), QStringLiteral("moped"), QStringLiteral("train"),
                               QStringLiteral("ski"), QStringLiteral("horse"), QStringLiteral("truck"),
                               QStringLiteral("motorcycle"), QStringLiteral("aircraft")})
            QVERIFY2(profiles.setAvailable(id, true), qPrintable(id));
        QVERIFY(walkingColor != carColor);
        QVERIFY(profiles.updateProfileAppearance(QStringLiteral("pedestrian"),
                                                 QStringLiteral("ic_action_pedestrian_dark"), walkingColor));
        QVERIFY(profiles.updateProfileAppearance(QStringLiteral("car"),
                                                 QStringLiteral("ic_action_car_dark"), carColor));
        for (const auto &id : {QStringLiteral("aircraft"), QStringLiteral("truck"),
                               QStringLiteral("motorcycle"), QStringLiteral("boat")}) {
            profiles.setActive(id);
            QCOMPARE(profiles.routingProfile(), id);
        }
        profiles.setActive(QStringLiteral("pedestrian"));
        // Older versions have one feature-group order and no layout-specific order.
        QVERIFY(profiles.setWidgetVisible(QStringLiteral("trip_recording_time"), true));
        settings.setValue(QStringLiteral("widgets/pedestrian/order"),
                          QStringList{QStringLiteral("battery"), QStringLiteral("future_widget"),
                                      QStringLiteral("plain_time")});
        const auto legacyOrder = profiles.widgetsForLayout(QStringLiteral("portrait"));
        QCOMPARE(legacyOrder, profiles.widgetsForLayout(QStringLiteral("landscape")));
        QStringList legacyIds;
        for (const auto &entry : legacyOrder)
            legacyIds.append(entry.toMap().value(QStringLiteral("id")).toString());
        QVERIFY(widgetPrecedes(legacyIds, QStringLiteral("battery"), QStringLiteral("plain_time")));
        settings.remove(QStringLiteral("widgets/pedestrian/order"));
        QVERIFY(favorites.add(QStringLiteral("home"), QStringLiteral("personal"), home));
        QVERIFY(!favorites.specialLocation(QStringLiteral("work")).isValid());
        QCOMPARE(favorites.specialLocation(QStringLiteral("home")).toPointF(), home);

        window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                               {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                               {QStringLiteral("favorites"), QVariant::fromValue(&favorites)}});
        QVERIFY(window);
        map = window->findChild<MapView *>();
        QVERIFY(map);
        QCOMPARE(map->routePlanner()->profile(), QStringLiteral("pedestrian"));
        drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
        QVERIFY(drawer);
    }

    void drawerProfiles()
    {
        const auto activeProfile = [&] {
            return profileById(profiles, profiles.active());
        };
        const auto profileLabel = [&] { return activeProfile().value(QStringLiteral("label")).toString(); };
        const auto profileIcon = [&] { return activeProfile().value(QStringLiteral("icon")).toString(); };
        const auto profileColor = [&] { return activeProfile().value(QStringLiteral("color")).value<QColor>(); };
        QTRY_COMPARE(drawer->property("title").toString(), profileLabel());
        QTRY_COMPARE(drawer->property("titleIcon").toString(), profileIcon());
        profiles.setActive(QStringLiteral("car"));
        QTRY_COMPARE(drawer->property("title").toString(), profileLabel());
        QTRY_COMPARE(drawer->property("titleIcon").toString(), profileIcon());
        profiles.setActive(QStringLiteral("pedestrian"));
        QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
        QTRY_VERIFY(drawer->property("opened").toBool());
        auto *drawerContent = drawer->property("contentItem").value<QQuickItem *>();
        QVERIFY(drawerContent);
        auto *configureProfile = sceneItem(drawerContent, QStringLiteral("drawerConfigureProfile"));
        QVERIFY(configureProfile);
        QTRY_VERIFY(configureProfile->isVisible());
        auto *drawerName = sceneItem(drawerContent, QStringLiteral("drawerProfileName"));
        auto *drawerIcon = sceneItem(drawerContent, QStringLiteral("drawerProfileIcon"));
        auto *drawerIconBacking = sceneItem(drawerContent, QStringLiteral("drawerProfileIconBacking"));
        auto *drawerSubtitle = sceneItem(drawerContent, QStringLiteral("drawerHeaderProfileSubtitle"));
        auto *headerTint = sceneItem(drawerContent, QStringLiteral("drawerHeaderTint"));
        QVERIFY(drawerName && drawerIcon && drawerIconBacking && drawerSubtitle);
        const auto checkWalkingHeader = [&] {
            QTRY_VERIFY(drawerIconBacking->isVisible());
            QCOMPARE(drawerIcon->width(), 24.0);
            QVERIFY(drawerIconBacking->width() > drawerIcon->width());
            QCOMPARE(drawerIconBacking->property("radius").toReal(), drawerIconBacking->width() / 2);
            QCOMPARE(sceneCenter(drawerIconBacking), sceneCenter(drawerIcon));
            QCOMPARE(drawerIconBacking->mapToScene(drawerIconBacking->boundingRect().center()),
                     drawerIcon->mapToScene(drawerIcon->boundingRect().center()));
            QTRY_COMPARE(drawerName->property("text").toString(), profileLabel());
            QTRY_COMPARE(drawerSubtitle->property("text").toString(), QStringLiteral("Type: On foot"));
            QVERIFY(drawerSubtitle->isVisible());
            QVERIFY(sceneCenter(drawerName).y() < sceneCenter(drawerSubtitle).y());
            QCOMPARE(drawerIcon->property("source").toString(), profileIcon());
            QVERIFY(drawerIcon->property("isMask").toBool());
            QCOMPARE(profileColor(), walkingColor);
            QCOMPARE(drawerIcon->property("color").value<QColor>(), profileColor());
            QVERIFY(headerTint && headerTint->isVisible());
            QCOMPARE(headerTint->opacity(), 0.15);
            QCOMPARE(headerTint->property("color").value<QColor>(), walkingColor);
            QVERIFY(sceneCenter(drawerName).y() < sceneCenter(configureProfile).y());
            saveScreenshot(window, QStringLiteral("phone-drawer-profile-shortcut.png"));
        };
        checkWalkingHeader();
        if (QTest::currentTestFailed())
            return;
        auto *drawerTouch = QTest::createTouchDevice();
        auto *switchProfile = sceneItem(drawerContent, QStringLiteral("drawerProfileSwitch"));
        QVERIFY(switchProfile && switchProfile->isVisible());
        auto *switchAccessible = QAccessible::queryAccessibleInterface(switchProfile);
        QVERIFY(switchAccessible);
        QCOMPARE(switchAccessible->text(QAccessible::Name), profileLabel());
        auto *chevron = sceneItem(drawerContent, QStringLiteral("drawerProfileChevron"));
        QVERIFY(chevron && chevron->isVisible());
        QVERIFY(chevron->property("isMask").toBool());
        QCOMPARE(chevron->property("source").toUrl(), QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/drawer-chevron.svg")));
        QVERIFY(QFile::exists(QStringLiteral(":/qt/qml/Osmlin/drawer-chevron.svg")));
        QCOMPARE(chevron->rotation(), 0.0);
        const auto switchPoint = sceneCenter(switchProfile);
        QTest::touchEvent(window, drawerTouch).press(0, switchPoint, window);
        QTest::touchEvent(window, drawerTouch).release(0, switchPoint, window);
        QTRY_VERIFY(drawer->property("choosingProfile").toBool());
        QTRY_COMPARE(chevron->rotation(), 180.0);
        QTest::touchEvent(window, drawerTouch).press(0, switchPoint, window);
        QTest::touchEvent(window, drawerTouch).release(0, switchPoint, window);
        QTRY_VERIFY(!drawer->property("choosingProfile").toBool());
        QTRY_COMPARE(chevron->rotation(), 0.0);
        QTest::touchEvent(window, drawerTouch).press(0, switchPoint, window);
        QTest::touchEvent(window, drawerTouch).release(0, switchPoint, window);
        QTRY_VERIFY(drawer->property("choosingProfile").toBool());
        for (const auto &example : importedProfiles) {
            auto *entry = sceneItem(drawerContent, QStringLiteral("drawerProfile-") + example.id);
            QVERIFY2(entry, qPrintable(example.id));
            const auto actual = entry->property("profileSubtitle").toString();
            QVERIFY2(actual == example.subtitle,
                     qPrintable(QStringLiteral("%1: expected \"%2\", got \"%3\"")
                                    .arg(example.id, example.subtitle, actual)));
        }
        QVERIFY(sceneItem(drawerContent, QStringLiteral("drawerProfile-") + customCar));
        QVERIFY(sceneItem(drawerContent, QStringLiteral("drawerProfile-") + customTruck));
        auto *diagManage = sceneItem(drawerContent, QStringLiteral("drawerManageProfiles"));
        QVERIFY(diagManage);
        auto *diagFlick = diagManage->parentItem();
        while (diagFlick && !diagFlick->property("contentY").isValid())
            diagFlick = diagFlick->parentItem();
        QVERIFY(diagFlick);
        const auto profileListReady = [&] {
            return diagManage->isVisible() && diagFlick->height() > 0
                && diagFlick->property("contentHeight").toReal() > diagFlick->height()
                && !diagFlick->property("moving").toBool();
        };
        const auto openManagementByScrolling = [&] {
            QTRY_VERIFY(profileListReady());
            const auto beforeCenter = map->center();
            const auto beforeY = diagFlick->property("contentY").toReal();
            const auto swipeProfiles = [&] {
                const QPoint start(130, 580), end(130, 200);
                auto sequence = QTest::touchEvent(window, drawerTouch);
                sequence.press(0, start, window).commit();
                for (int step = 1; step <= 12; ++step) {
                    QTest::qWait(20);
                    sequence.move(0, start + (end - start) * step / 12, window).commit();
                }
                sequence.release(0, end, window).commit();
            };
            swipeProfiles();
            QTRY_VERIFY(diagFlick->property("contentY").toReal() > beforeY);
            QTRY_VERIFY(!diagFlick->property("moving").toBool());
            QCOMPARE(map->center(), beforeCenter);
            for (int swipe = 0; swipe < 8; ++swipe) {
                const auto pos = diagFlick->mapFromScene(sceneCenter(diagManage));
                if (diagFlick->contains(pos))
                    break;
                swipeProfiles();
                QTRY_VERIFY(!diagFlick->property("moving").toBool());
            }
            QTRY_VERIFY(diagFlick->contains(diagFlick->mapFromScene(sceneCenter(diagManage))));
            saveScreenshot(window, QStringLiteral("phone-drawer-profile-list-bottom.png"));
            const auto scrolledManagePoint = sceneCenter(diagManage);
            QVERIFY(QRect(QPoint(), window->size()).contains(scrolledManagePoint));
            QTest::touchEvent(window, drawerTouch).press(0, scrolledManagePoint, window);
            QTest::touchEvent(window, drawerTouch).release(0, scrolledManagePoint, window);
            QTRY_VERIFY(!drawer->property("opened").toBool());
            auto *firstManagePage = sceneItem(window->contentItem(), QStringLiteral("profilesPage"));
            QTRY_VERIFY(firstManagePage && firstManagePage->isVisible());
            QVERIFY(QMetaObject::invokeMethod(firstManagePage, "closeRequested"));
            QVERIFY(profileLayersReady(window));
        };
        openManagementByScrolling();
        if (QTest::currentTestFailed())
            return;
        QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
        QTRY_VERIFY(drawer->property("opened").toBool());
        QTest::touchEvent(window, drawerTouch).press(0, switchPoint, window);
        QTest::touchEvent(window, drawerTouch).release(0, switchPoint, window);
        QTRY_VERIFY(drawer->property("choosingProfile").toBool());
        QTRY_VERIFY(profileListReady());
        QQuickItem *carEntry = nullptr;
        QTRY_VERIFY((carEntry = sceneItem(drawerContent, QStringLiteral("drawerProfile-car"))) && carEntry->isVisible());
        QVERIFY(diagFlick->setProperty("contentY", diagFlick->property("originY")));
        QTRY_VERIFY(profileListReady() && diagFlick->property("atYBeginning").toBool());
        QTRY_VERIFY(diagFlick->contains(diagFlick->mapFromScene(sceneCenter(carEntry))));
        QTRY_COMPARE(carEntry->property("profileSubtitle").toString(), QStringLiteral("Type: Car"));
        const QList<QPair<QString, QString>> expectedSubtitles = {
            {customCar, QStringLiteral("Type: Car")},
            {customTruck, QStringLiteral("User profile")},
            {QStringLiteral("default"), QStringLiteral("OsmAnd profile")},
            {QStringLiteral("pedestrian"), QStringLiteral("Type: On foot")},
            {QStringLiteral("boat"), QStringLiteral("Type: Boat")},
            {QStringLiteral("moped"), QStringLiteral("Type: Moped")},
            {QStringLiteral("train"), QStringLiteral("Type: Train")},
            {QStringLiteral("ski"), QStringLiteral("Type: Ski")},
            {QStringLiteral("horse"), QStringLiteral("Type: Horseback riding")},
            {QStringLiteral("truck"), QStringLiteral("Type: Truck")},
            {QStringLiteral("motorcycle"), QStringLiteral("Type: Motorcycle")},
            {QStringLiteral("aircraft"), QStringLiteral("Type: Straight line")},
        };
        for (const auto &[profileId, expected] : expectedSubtitles) {
            auto *entry = sceneItem(drawerContent, QStringLiteral("drawerProfile-") + profileId);
            const auto actual = entry ? entry->property("profileSubtitle").toString() : QString();
            QVERIFY2(entry && actual == expected,
                     qPrintable(QStringLiteral("%1: expected \"%2\", got \"%3\"")
                                    .arg(profileId, expected, actual)));
        }
        QVERIFY(!carEntry->property("profileIconSource").toUrl().isEmpty());
        saveScreenshot(window, QStringLiteral("phone-drawer-profile-switch.png"));
        const auto carPoint = sceneCenter(carEntry);
        QTest::touchEvent(window, drawerTouch).press(0, carPoint, window);
        QTest::touchEvent(window, drawerTouch).release(0, carPoint, window);
        QTRY_COMPARE(profiles.active(), QStringLiteral("car"));
        QTRY_VERIFY(!drawer->property("choosingProfile").toBool());
        QVERIFY(drawer->property("opened").toBool());
        QTRY_COMPARE(drawerName->property("text").toString(), profileLabel());
        QTRY_COMPARE(switchAccessible->text(QAccessible::Name), profileLabel());
        QTRY_COMPARE(drawerIcon->property("source").toString(), profileIcon());
        QCOMPARE(profileColor(), carColor);
        QTRY_COMPARE(drawerIcon->property("color").value<QColor>(), profileColor());
        QTRY_COMPARE(headerTint->property("color").value<QColor>(), carColor);
        saveScreenshot(window, QStringLiteral("phone-drawer-profile-car-tint.png"));
        QTRY_COMPARE(drawerSubtitle->property("text").toString(), QStringLiteral("Type: Car"));
        profiles.setActive(QStringLiteral("import_derived"));
        QTRY_COMPARE(drawerSubtitle->property("text").toString(), QStringLiteral("Type: Truck"));
        QCOMPARE(profiles.routingProfile(), QStringLiteral("car"));
        saveScreenshot(window, QStringLiteral("phone-drawer-profile-derived-header.png"));
        profiles.setActive(QStringLiteral("import_missing"));
        QTRY_COMPARE(drawerSubtitle->property("text").toString(), QStringLiteral("User profile"));
        QVERIFY(drawerSubtitle->isVisible());
        saveScreenshot(window, QStringLiteral("phone-drawer-profile-fallback-header.png"));
        if (qEnvironmentVariableIsSet("OSMLIN_TEST_DRAWER_ONLY"))
            return;
        profiles.setActive(QStringLiteral("pedestrian"));
        QCOMPARE(profiles.active(), QStringLiteral("pedestrian"));
        QTRY_COMPARE(drawerSubtitle->property("text").toString(), QStringLiteral("Type: On foot"));
        QVERIFY(drawer->property("opened").toBool());
    }

    void desktopMenu()
    {
        const auto activeProfile = [&] {
            return profileById(profiles, profiles.active());
        };
        const auto profileLabel = [&] { return activeProfile().value(QStringLiteral("label")).toString(); };
        QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
        QTRY_VERIFY(drawer->property("opened").toBool());
        auto *drawerContent = drawer->property("contentItem").value<QQuickItem *>();
        QVERIFY(drawerContent);
        auto *configureProfile = sceneItem(drawerContent, QStringLiteral("drawerConfigureProfile"));
        QVERIFY(configureProfile);
        QTRY_VERIFY(configureProfile->isVisible());
        auto *drawerIcon = sceneItem(drawerContent, QStringLiteral("drawerProfileIcon"));
        auto *drawerIconBacking = sceneItem(drawerContent, QStringLiteral("drawerProfileIconBacking"));
        QVERIFY(drawerIcon && drawerIconBacking);
        auto *drawerTouch = QTest::createTouchDevice();
        auto *stack = window->property("pageStack").value<QObject *>();
        QVERIFY(stack);
        auto *layers = stack->property("layers").value<QObject *>();
        QVERIFY(layers);
        QTRY_COMPARE(layers->property("depth").toInt(), 1);
        QTRY_VERIFY(!drawer->property("choosingProfile").toBool());
        const auto configurePoint = sceneCenter(configureProfile);
        QCOMPARE(layers->property("depth").toInt(), 1);
        QTest::touchEvent(window, drawerTouch).press(0, configurePoint, window);
        QTest::touchEvent(window, drawerTouch).release(0, configurePoint, window);
        QTRY_VERIFY(!drawer->property("opened").toBool());
        QTRY_COMPARE(layers->property("depth").toInt(), 2);
        auto *profilePage = sceneItem(window->contentItem(), QStringLiteral("profilesPage"));
        QVERIFY(profilePage && profilePage->isVisible());
        QVERIFY(QMetaObject::invokeMethod(profilePage, "closeRequested"));
        QTRY_COMPARE(layers->property("depth").toInt(), 1);
        QVERIFY(profileLayersReady(window));
        QVERIFY(map->isVisible());
        window->resize(1200, 720);
        QTRY_VERIFY(drawer->property("isMenu").toBool());
        QVERIFY(!configureProfile->isVisible());
        QTRY_COMPARE(drawerIcon->width(), 40.0);
        QCOMPARE(drawerIcon->height(), 40.0);
        QVERIFY(!drawerIconBacking->isVisible());
        auto *iconField = drawerIcon->parentItem();
        QVERIFY(iconField);
        QCOMPARE(iconField->width(), 40.0);
        QCOMPARE(iconField->height(), 40.0);
        QCOMPARE(iconField->mapToScene(iconField->boundingRect().center()),
                 drawerIcon->mapToScene(drawerIcon->boundingRect().center()));
        auto *desktopAction = window->findChild<QObject *>(QStringLiteral("desktopProfileAction"));
        QVERIFY(desktopAction);
        QQuickItem *menuHandle = nullptr;
        QTRY_VERIFY((menuHandle = desktopDrawerHandle(window, drawer)));
        const auto desktopHandlePoint = sceneCenter(menuHandle);
        QTest::touchEvent(window, drawerTouch).press(0, desktopHandlePoint, window);
        QTest::touchEvent(window, drawerTouch).release(0, desktopHandlePoint, window);
        auto *toolbarMenu = menuHandle->property("menu").value<QObject *>();
        QVERIFY(toolbarMenu);
        QTRY_VERIFY(toolbarMenu->property("opened").toBool());
        saveScreenshot(window, QStringLiteral("desktop-toolbar-menu.png"));
        QQuickItem *switchItem = nullptr;
        QTRY_VERIFY((switchItem = desktopDrawerAction(window, desktopAction)));
        const auto desktopSwitchPoint = sceneCenter(switchItem);
        QTest::touchEvent(window, drawerTouch).press(0, desktopSwitchPoint, window);
        QTest::touchEvent(window, drawerTouch).release(0, desktopSwitchPoint, window);
        auto *desktopMenu = window->findChild<QObject *>(QStringLiteral("desktopProfileMenu"));
        QVERIFY(desktopMenu);
        QTRY_VERIFY(desktopMenu->property("opened").toBool());
        auto *desktopMenuContent = desktopMenu->property("contentItem").value<QQuickItem *>();
        QVERIFY(desktopMenuContent);
        const auto desktopMenuItem = [desktopMenuContent](const QString &id) {
            return sceneItem(desktopMenuContent, QStringLiteral("desktopProfile-") + id);
        };
        auto *desktopBoat = desktopMenuItem(QStringLiteral("boat"));
        QTRY_VERIFY(desktopBoat && desktopBoat->isVisible());
        auto *desktopCar = desktopMenuItem(QStringLiteral("car"));
        QTRY_VERIFY(desktopCar && desktopCar->isVisible());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(desktopCar));
        QTRY_COMPARE(profiles.active(), QStringLiteral("car"));
        QTRY_VERIFY(!desktopMenu->property("opened").toBool());
        QVERIFY(desktopAction->property("text").toString().contains(profileLabel()));
        saveScreenshot(window, QStringLiteral("desktop-drawer-profile-selected.png"));
        QVERIFY(profiles.setAvailable(QStringLiteral("boat"), false));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(menuHandle));
        QTRY_VERIFY(toolbarMenu->property("opened").toBool());
        QTRY_VERIFY((switchItem = desktopDrawerAction(window, desktopAction)));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, sceneCenter(switchItem));
        QTRY_VERIFY(desktopMenu->property("opened").toBool());
        desktopCar = desktopMenuItem(QStringLiteral("car"));
        QTRY_VERIFY(desktopCar && desktopCar->isVisible());
        QVERIFY(desktopCar->property("checked").toBool());
        QTRY_VERIFY(!desktopMenuItem(QStringLiteral("boat")));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!desktopMenu->property("opened").toBool());
        QCOMPARE(profiles.active(), QStringLiteral("car"));
        QVERIFY(profiles.setAvailable(QStringLiteral("boat"), true));
        profiles.setActive(QStringLiteral("pedestrian"));
        window->resize(390, 720);
        QTRY_VERIFY(!drawer->property("isMenu").toBool());
    }

    void compactActions()
    {
        checkCompactSearchPalette(window, map);
        if (QTest::currentTestFailed())
            return;
        QPointingDevice *compactTouch = nullptr;
        configureCompactMap(window, map, compactTouch);
        if (QTest::currentTestFailed())
            return;
        openCompactRoute(window, map, compactTouch);
        if (QTest::currentTestFailed())
            return;
    }

    void startupChoice(QPointingDevice *touch)
    {
        auto *drawerTouch = QTest::createTouchDevice();
        auto *stack = window->property("pageStack").value<QObject *>();
        QVERIFY(stack);
        auto *layers = stack->property("layers").value<QObject *>();
        QVERIFY(layers);
        QTRY_COMPARE(layers->property("depth").toInt(), 1);
        QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
        QTRY_VERIFY(drawer->property("opened").toBool());
        auto *drawerContent = drawer->property("contentItem").value<QQuickItem *>();
        QVERIFY(drawerContent);
        auto *profileSwitch = sceneItem(drawerContent, QStringLiteral("drawerProfileSwitch"));
        QVERIFY(profileSwitch && profileSwitch->isVisible());
        const auto switchPoint = sceneCenter(profileSwitch);
        QTest::touchEvent(window, drawerTouch).press(0, switchPoint, window);
        QTest::touchEvent(window, drawerTouch).release(0, switchPoint, window);
        QTRY_VERIFY(drawer->property("choosingProfile").toBool());
        auto *manage = sceneItem(drawerContent, QStringLiteral("drawerManageProfiles"));
        QVERIFY(manage && manage->isVisible());
        auto *profileList = manage->parentItem();
        while (profileList && !profileList->property("contentY").isValid())
            profileList = profileList->parentItem();
        QVERIFY(profileList);
        const QPoint start(130, 580), end(130, 200);
        for (int swipe = 0; swipe < 8; ++swipe) {
            if (profileList->contains(profileList->mapFromScene(sceneCenter(manage))))
                break;
            auto sequence = QTest::touchEvent(window, drawerTouch);
            sequence.press(0, start, window).commit();
            for (int step = 1; step <= 12; ++step) {
                QTest::qWait(20);
                sequence.move(0, start + (end - start) * step / 12, window).commit();
            }
            sequence.release(0, end, window).commit();
            QTRY_VERIFY(!profileList->property("moving").toBool());
        }
        QTRY_VERIFY(profileList->contains(profileList->mapFromScene(sceneCenter(manage))));
        const auto secondPoint = sceneCenter(manage);
        QVERIFY(QRect(QPoint(), window->size()).contains(secondPoint));
        QTest::touchEvent(window, drawerTouch).press(0, secondPoint, window);
        QTest::touchEvent(window, drawerTouch).release(0, secondPoint, window);
        QTRY_VERIFY(!drawer->property("opened").toBool());
        QTRY_COMPARE(layers->property("depth").toInt(), 2);
        const auto item = [this](const char *name) {
            return sceneItem(window->contentItem(), QString::fromLatin1(name));
        };
        QTRY_VERIFY(item("profileStartupMobile") && item("profileStartupMobile")->isVisible());
        QVERIFY(profileLayersReady(window));
        QVERIFY(!window->grabWindow().isNull());
        QVERIFY(CheckedTouch::tapControl(window, touch, item("profileStartupMobile")));
        auto *startupSheet = window->findChild<QObject *>(QStringLiteral("profileStartupSheet"));
        QVERIFY(startupSheet);
        QTRY_VERIFY(startupSheet->property("opened").toBool());
        auto *choices = qvariant_cast<QQuickItem *>(startupSheet->property("contentItem"));
        QVERIFY(choices);
        auto *lastUsed = sceneItem(choices, QStringLiteral("profileStartupLastUsed"));
        QVERIFY(lastUsed);
        auto *startupCar = sceneItem(choices, QStringLiteral("profileStartupChoice-car"));
        QVERIFY(startupCar);
        QVERIFY(!lastUsed->property("checked").toBool());
        const auto oldStartup = profiles.startup();
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!startupSheet->property("opened").toBool());
        QCOMPARE(profiles.startup(), oldStartup);
        QVERIFY(!profiles.rememberLast());
        QVERIFY(CheckedTouch::tapControl(window, touch, item("profileStartupMobile")));
        QTRY_VERIFY(startupSheet->property("opened").toBool());
        startupCar = sceneItem(choices, QStringLiteral("profileStartupChoice-car"));
        QVERIFY(CheckedTouch::tapControl(window, touch, startupCar));
        QTRY_VERIFY(!startupSheet->property("opened").toBool());
        QCOMPARE(profiles.startup(), QStringLiteral("car"));
        QVERIFY(!profiles.rememberLast());
        QVERIFY(CheckedTouch::tapControl(window, touch, item("profileStartupMobile")));
        QTRY_VERIFY(startupSheet->property("opened").toBool());
        lastUsed = sceneItem(choices, QStringLiteral("profileStartupLastUsed"));
        startupCar = sceneItem(choices, QStringLiteral("profileStartupChoice-car"));
        QVERIFY(startupCar && startupCar->property("checked").toBool());
        QVERIFY(CheckedTouch::tapControl(window, touch, lastUsed));
        QTRY_VERIFY(profiles.rememberLast());
        QCOMPARE(profiles.startup(), QStringLiteral("car"));
        QTRY_VERIFY(!startupSheet->property("opened").toBool());

        QSignalSpy sameStartupSignals(&profiles, &ApplicationProfiles::startupChanged);
        QVERIFY(CheckedTouch::tapControl(window, touch, item("profileStartupMobile")));
        QTRY_VERIFY(startupSheet->property("opened").toBool());
        startupCar = sceneItem(choices, QStringLiteral("profileStartupChoice-car"));
        QVERIFY(CheckedTouch::tapControl(window, touch, startupCar));
        QTRY_VERIFY(!startupSheet->property("opened").toBool());
        QCOMPARE(profiles.startup(), QStringLiteral("car"));
        QVERIFY(!profiles.rememberLast());
        QCOMPARE(sameStartupSignals.count(), 1);
        settings.sync();
        QSettings reopenedSettings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
        ApplicationProfiles reopened(reopenedSettings);
        QCOMPARE(reopened.startup(), QStringLiteral("car"));
        QVERIFY(!reopened.rememberLast());
        profiles.setRememberLast(true);

        saveScreenshot(window, QStringLiteral("phone-profiles.png"));
    }

    void editWidgets(QPointingDevice *touch)
    {
        QVERIFY(profileLayersReady(window));
        editAndResetProfileWidgets(window, touch, profiles, settings);
    }

    void availability()
    {
        const auto item = [this](const char *name) {
            return sceneItem(window->contentItem(), QString::fromLatin1(name));
        };
        auto *page = item("profilesPage");
        QVERIFY(page);
        auto *activeProfileCombo = item("activeApplicationProfile");
        QTRY_VERIFY(activeProfileCombo && activeProfileCombo->isVisible());
        QVERIFY(profiles.setAvailable(QStringLiteral("bicycle"), true));
        const auto availableProfileIds = [activeProfileCombo] {
            const auto model = activeProfileCombo->property("model");
            QStringList ids;
            if (model.metaType().id() == QMetaType::QVariantList) {
                for (const auto &row : model.toList())
                    ids.append(row.toMap().value(QStringLiteral("id")).toString());
            } else if (model.metaType().id() == qMetaTypeId<QJSValue>()) {
                const auto array = model.value<QJSValue>();
                for (int index = 0; index < array.property("length").toInt(); ++index)
                    ids.append(array.property(index).property("id").toString());
            }
            return ids;
        };
        QTRY_VERIFY(availableProfileIds().contains(QStringLiteral("bicycle")));
        const auto beforeAvailabilityChange = availableProfileIds();
        const auto bicyclePosition = beforeAvailabilityChange.indexOf(QStringLiteral("bicycle"));
        QVERIFY(bicyclePosition >= 0);
        QCOMPARE(activeProfileCombo->property("currentValue").toString(), QStringLiteral("pedestrian"));
        QVERIFY(profiles.setAvailable(QStringLiteral("bicycle"), false));
        auto unavailableProfileIds = beforeAvailabilityChange;
        unavailableProfileIds.removeAt(bicyclePosition);
        QTRY_COMPARE(availableProfileIds(), unavailableProfileIds);
        QCOMPARE(activeProfileCombo->property("currentValue").toString(), QStringLiteral("pedestrian"));
        QVERIFY(profiles.setAvailable(QStringLiteral("bicycle"), true));
        QTRY_COMPARE(availableProfileIds(), beforeAvailabilityChange);
        QCOMPARE(availableProfileIds().indexOf(QStringLiteral("bicycle")), bicyclePosition);
        QCOMPARE(activeProfileCombo->property("currentValue").toString(), QStringLiteral("pedestrian"));
        QVERIFY(QMetaObject::invokeMethod(page, "closeRequested"));
        QVERIFY(profileLayersReady(window));
    }

    void shortcutRoute()
    {
        profiles.setActive(QStringLiteral("car"));
        const auto fixture = QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP));
        map->restoreMaps({fixture}, home, 16);
        QVERIFY(map->mapsLoading());
        const QVariant shortcut(QStringLiteral("navigate_to_home"));
        QVERIFY(QMetaObject::invokeMethod(window, "launchShortcut", Q_ARG(QVariant, shortcut)));
        QCOMPARE(window->property("pendingShortcut").toString(), shortcut.toString());
        QTRY_VERIFY(!map->mapsLoading());
        auto *planner = map->routePlanner();
        QCOMPARE(planner->state(), RoutePlanner::PickStart);
        planner->choosePoint({24.169659, 56.923128});
        QTRY_COMPARE_WITH_TIMEOUT(planner->state(), RoutePlanner::Ready, 15000);
        QVERIFY(QLineF(planner->points().last(), home).length() < 0.001);
        QVERIFY(window->property("pendingShortcut").toString().isEmpty());
    }

};
}

void SettingsScenariosTest::opensProfilesAndLauncherActions()
{
    LauncherWindow fixture;
    fixture.prepare();
    if (QTest::currentTestFailed())
        return;
    fixture.drawerProfiles();
}

void ProfilesTest::switchesDesktopProfileMenu()
{
    LauncherWindow fixture;
    fixture.prepare();
    if (QTest::currentTestFailed())
        return;
    fixture.desktopMenu();
}

void ProfilesTest::configuresCompactMapAndDirections()
{
    LauncherWindow fixture;
    fixture.prepare();
    if (QTest::currentTestFailed())
        return;
    fixture.compactActions();
}

void ProfilesTest::restoresLauncherProfileChoice()
{
    LauncherWindow fixture;
    fixture.prepare();
    if (QTest::currentTestFailed())
        return;
    auto *touch = QTest::createTouchDevice();
    fixture.startupChoice(touch);
    if (QTest::currentTestFailed())
        return;
    fixture.editWidgets(touch);
    if (QTest::currentTestFailed())
        return;
    fixture.availability();
    if (QTest::currentTestFailed())
        return;
    fixture.shortcutRoute();
}
