#include "MapViewTest.h"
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

void MapViewTest::opensProfilesAndLauncherActions()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    const struct {
        QString id;
        QString routing;
        QString derived;
        QString subtitle;
    } importedProfiles[] = {
        {"import_known", "car", "default", "Type: Car"},
        {"import_derived", "car", "truck", "Type: Truck"},
        {"import_motorcycle", "car", "motorcycle", "Type: Motorcycle"},
        {"import_wrong_derived", "bicycle", "truck", "User profile"},
        {"import_future_derived", "car", "future", "User profile"},
        {"import_case_derived", "CAR", "truck", "User profile"},
        {"import_missing", "car", QString(), "User profile"},
        {"import_unknown", "future_router", "default", "User profile"},
    };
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
    const auto profileById = [](const ApplicationProfiles &model, const QString &id) {
        for (const auto &entry : model.profiles()) {
            const auto row = entry.toMap();
            if (row.value(QStringLiteral("id")).toString() == id)
                return row;
        }
        return QVariantMap();
    };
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
    const auto customCar = profiles.createProfile(QStringLiteral("car"), QStringLiteral("Custom car"));
    QVERIFY(!customCar.isEmpty());
    const auto customTruck = profiles.createProfile(QStringLiteral("truck"), QStringLiteral("Custom truck"));
    QVERIFY(!customTruck.isEmpty());
    for (const auto &id : {QStringLiteral("boat"), QStringLiteral("moped"), QStringLiteral("train"),
                           QStringLiteral("ski"), QStringLiteral("horse"), QStringLiteral("truck"),
                           QStringLiteral("motorcycle"), QStringLiteral("aircraft")})
        QVERIFY2(profiles.setAvailable(id, true), qPrintable(id));
    const QColor walkingColor(QStringLiteral("#e14030"));
    const QColor carColor(QStringLiteral("#2470d0"));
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
    const auto precedes = [](const QStringList &ids, const QString &first, const QString &second) {
        return ids.contains(first) && ids.contains(second) && ids.indexOf(first) < ids.indexOf(second);
    };
    QVERIFY(precedes(legacyIds, QStringLiteral("battery"), QStringLiteral("plain_time")));
    settings.remove(QStringLiteral("widgets/pedestrian/order"));
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    const QPointF home(24.159547, 56.92607);
    QVERIFY(favorites.add(QStringLiteral("home"), QStringLiteral("personal"), home));
    QVERIFY(!favorites.specialLocation(QStringLiteral("work")).isValid());
    QCOMPARE(favorites.specialLocation(QStringLiteral("home")).toPointF(), home);

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                           {QStringLiteral("favorites"), QVariant::fromValue(&favorites)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QCOMPARE(map->routePlanner()->profile(), QStringLiteral("pedestrian"));
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer);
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
    QVERIFY(drawerName && drawerIcon && drawerIconBacking && drawerSubtitle);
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
    auto *headerTint = sceneItem(drawerContent, QStringLiteral("drawerHeaderTint"));
    QVERIFY(headerTint && headerTint->isVisible());
    QCOMPARE(headerTint->opacity(), 0.15);
    QCOMPARE(headerTint->property("color").value<QColor>(), walkingColor);
    QVERIFY(sceneCenter(drawerName).y() < sceneCenter(configureProfile).y());
    saveScreenshot(window, QStringLiteral("phone-drawer-profile-shortcut.png"));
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
    // Theme captures exercise only the drawer; the ordinary case continues
    // through the independent desktop and Configure map interactions below.
    if (qEnvironmentVariableIsSet("OSMLIN_TEST_DRAWER_ONLY"))
        return;
    profiles.setActive(QStringLiteral("pedestrian"));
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
    auto *compactConfigure = sceneItem(window->contentItem(), QStringLiteral("compactConfigureMap"));
    auto *compactTouch = QTest::createTouchDevice();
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
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    QTRY_VERIFY(configureProfile->isVisible());
    const auto secondPoint = sceneCenter(configureProfile);
    QTest::touchEvent(window, drawerTouch).press(0, secondPoint, window);
    QTest::touchEvent(window, drawerTouch).release(0, secondPoint, window);
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QTRY_COMPARE(layers->property("depth").toInt(), 2);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("profileStartupMobile") && item("profileStartupMobile")->isVisible());
    QVERIFY(profileLayersReady(window));
    QVERIFY(!window->grabWindow().isNull());
    auto *touch = QTest::createTouchDevice();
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
    saveScreenshot(window, QStringLiteral("phone-profiles.png"));

    const auto tap = [window, touch, &item](const char *name) {
        if (!QTest::qWaitFor([&] { return item(name) && item(name)->isVisible(); }, 5000))
            return false;
        if (window->grabWindow().isNull())
            return false;
        return CheckedTouch::tapControl(window, touch, item(name));
    };
    QVERIFY(tap("configureMapWidgets"));
    QVERIFY(profileLayersReady(window));
    QTRY_VERIFY(item("editWidgetPanelOrder") && item("editWidgetPanelOrder")->isVisible());
    QVERIFY(item("widgetsPage"));
    auto *pageViewport = qobject_cast<QQuickItem *>(
        item("widgetsPage")->property("flickable").value<QObject *>());
    QVERIFY(pageViewport);
    QVERIFY(pageViewport->contains(pageViewport->mapFromScene(sceneCenter(item("editWidgetPanelOrder")))));
    QVERIFY(tap("editWidgetPanelOrder"));
    QTRY_VERIFY(item("editWidgetPanelOrder")->property("checked").toBool());
    QTRY_VERIFY(item("panelMoveUp-battery") && item("panelMoveUp-battery")->isVisible());
    QVERIFY(tap("widgetPanelTab-left"));
    QTRY_VERIFY(item("widgetPanelTab-left")->property("checked").toBool());
    QTRY_VERIFY(!item("panelMoveUp-battery")->isVisible());
    QVERIFY(tap("widgetPanelTab-right"));
    QTRY_VERIFY(item("panelMoveUp-battery")->isVisible());
    QVERIFY(item("widgetsPage"));
    auto *widgetScroll = qobject_cast<QQuickItem *>(
        item("widgetsPage")->property("flickable").value<QObject *>());
    QVERIFY(widgetScroll);
    auto *widgetContent = widgetScroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(widgetContent);
    const auto origin = widgetScroll->property("originY").toReal();
    const auto overflow = qMax(0.0, widgetScroll->property("contentHeight").toReal() - widgetScroll->height());
    const auto targetY = item("panelMoveUp-battery")->mapToItem(widgetContent,
        QPointF(0, item("panelMoveUp-battery")->height() / 2)).y();
    QVERIFY(widgetScroll->setProperty("contentY",
        qBound(origin, targetY - widgetScroll->height() / 2, origin + overflow)));
    QVERIFY(tap("panelMoveUp-battery"));
    const auto panelIds = [](const ApplicationProfiles &source, const QString &layout) {
        QStringList ids;
        for (const auto &entry : source.widgetsForLayout(layout)) {
            const auto widget = entry.toMap();
            if (widget.value(QStringLiteral("placement")) == QLatin1String("right"))
                ids.append(widget.value(QStringLiteral("id")).toString());
        }
        return ids;
    };
    const auto portrait = panelIds(profiles, QStringLiteral("portrait"));
    QVERIFY(precedes(portrait, QStringLiteral("battery"), QStringLiteral("plain_time")));
    saveScreenshot(window, QStringLiteral("phone-widget-panel-order.png"));
    const auto landscape = panelIds(profiles, QStringLiteral("landscape"));
    QVERIFY(precedes(landscape, QStringLiteral("plain_time"), QStringLiteral("battery")));
    QVERIFY(!profiles.moveWidgetInPanel(QStringLiteral("battery"), -1, QStringLiteral("bad")));
    QVERIFY(!profiles.moveWidgetInPanel(QStringLiteral("missing"), -1, QStringLiteral("portrait")));
    settings.sync();
    QSettings reopenedSettings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles orderedReopened(reopenedSettings);
    orderedReopened.setActive(QStringLiteral("pedestrian"));
    QCOMPARE(panelIds(orderedReopened, QStringLiteral("portrait")), portrait);
    QCOMPARE(panelIds(orderedReopened, QStringLiteral("landscape")), landscape);
    orderedReopened.setActive(QStringLiteral("car"));
    QCOMPARE(panelIds(orderedReopened, QStringLiteral("portrait")), landscape);
    orderedReopened.setActive(QStringLiteral("pedestrian"));
    const auto landscapeKey = QStringLiteral("widgets/pedestrian/panelOrder/landscape");
    const auto pluginId = QStringLiteral("future_plugin_widget");
    settings.setValue(landscapeKey, QStringList{pluginId});
    QCOMPARE(panelIds(profiles, QStringLiteral("landscape")), landscape);
    QVERIFY(profiles.moveWidgetInPanel(QStringLiteral("battery"), -1, QStringLiteral("landscape")));
    QCOMPARE(settings.value(landscapeKey).toStringList().value(0), pluginId);
    QCOMPARE(panelIds(profiles, QStringLiteral("portrait")), portrait);
    QCOMPARE(panelIds(profiles, QStringLiteral("landscape")), portrait);
    QVERIFY(profiles.setWidgetPlacement(QStringLiteral("battery"), QStringLiteral("left")));
    QVERIFY(!profiles.moveWidgetInPanel(QStringLiteral("battery"), -1, QStringLiteral("portrait")));
    QVERIFY(profiles.setWidgetPlacement(QStringLiteral("battery"), QStringLiteral("right")));
    QVERIFY(widgetScroll->setProperty("contentY", origin));
    QVERIFY(tap("editWidgetPanelOrder"));
    QTRY_VERIFY(item("showWidget-trip_recording_time"));
    QTRY_VERIFY(item("showWidget-monitoring"));
    QVERIFY(!item("showWidget-trip_recording_time")->isEnabled());
    QVERIFY(item("showWidget-trip_recording_time")->property("checked").toBool());
    QVERIFY(!item("showWidget-monitoring")->isEnabled());
    QVERIFY(!item("showWidget-monitoring")->property("checked").toBool());
    for (const auto *name : {"showWidget-trip_recording_time", "showWidget-monitoring"}) {
        auto *control = item(name);
        const bool checked = control->property("checked").toBool();
        revealControl(control);
        QTRY_VERIFY(control->isVisible());
        const auto center = sceneCenter(control);
        QVERIFY(widgetScroll->contains(widgetScroll->mapFromScene(center)));
        QVERIFY(QRect(QPoint(), window->size()).contains(center));
        QVERIFY(!control->isEnabled());
        QTest::touchEvent(window, touch).press(0, center, window);
        QTest::touchEvent(window, touch).release(0, center, window);
        QTest::qWait(100);
        QCOMPARE(control->property("checked").toBool(), checked);
        QVERIFY(!control->isEnabled());
    }
    QVERIFY(widgetScroll->setProperty("contentY", origin));
    QTRY_VERIFY(widgetScroll->property("atYBeginning").toBool()
                && !widgetScroll->property("atYEnd").toBool());
    for (int swipe = 0; swipe < 15 && !widgetScroll->property("atYEnd").toBool(); ++swipe) {
        saveScreenshot(window, QStringLiteral("phone-disabled-widget-%1.png").arg(swipe, 2, 10, QLatin1Char('0')));
        const auto before = widgetScroll->property("contentY").toReal();
        const auto start = widgetScroll->mapToScene(QPointF(widgetScroll->width() * 0.7, widgetScroll->height() * 0.8)).toPoint();
        const auto end = widgetScroll->mapToScene(QPointF(widgetScroll->width() * 0.7, widgetScroll->height() * 0.25)).toPoint();
        QTest::touchEvent(window, touch).press(0, start, window);
        QTest::qWait(50);
        QTest::touchEvent(window, touch).move(0, (start + end) / 2, window);
        QTest::qWait(50);
        QTest::touchEvent(window, touch).move(0, end, window);
        QTest::touchEvent(window, touch).release(0, end, window);
        QTRY_VERIFY(widgetScroll->property("contentY").toReal() > before
                    && widgetScroll->property("moving") == QVariant(false));
    }
    saveScreenshot(window, QStringLiteral("phone-disabled-widget-bottom.png"));
    QVERIFY(widgetScroll->property("atYEnd").toBool());
    QVERIFY(widgetScroll->setProperty("contentY", origin));
    QTRY_VERIFY(item("showWidget-followingTurn") && item("showWidget-followingTurn")->isVisible());
    QVERIFY(profileLayersReady(window));
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(item("showWidget-streetName") && !item("showWidget-streetName")->property("checked").toBool());
    QVERIFY(tap("showWidget-streetName"));
    QTRY_VERIFY(item("showWidget-streetName")
                && item("showWidget-streetName")->property("checked").toBool());
    ApplicationProfiles streetReopened(settings);
    const auto streetNameEnabled = [](const ApplicationProfiles &source) {
        for (const auto &widget : source.widgets()) {
            const auto entry = widget.toMap();
            if (entry.value(QStringLiteral("id")) == QStringLiteral("streetName"))
                return entry.value(QStringLiteral("enabled")).toBool();
        }
        return false;
    };
    QVERIFY(streetNameEnabled(streetReopened));
    QVERIFY(!profiles.moveWidget(QStringLiteral("nextTurn"), -1));
    QVERIFY(!profiles.moveWidget(QStringLiteral("lanes"), 1));
    QVERIFY(!profiles.setWidgetVisible(QStringLiteral("unknown"), false));
    const auto orderKey = QStringLiteral("widgets/pedestrian/order");
    settings.setValue(orderKey, QStringList{QStringLiteral("nextTurn"),
        QStringLiteral("future_plugin_widget"), QStringLiteral("followingTurn")});
    QVERIFY(profileLayersReady(window));
    QVERIFY(tap("showWidget-followingTurn"));
    QTRY_VERIFY(item("showWidget-followingTurn")
                && !item("showWidget-followingTurn")->property("checked").toBool());
    QVERIFY(tap("moveWidgetUp-followingTurn"));
    QTRY_COMPARE(profiles.widgets().first().toMap().value(QStringLiteral("id")).toString(),
                 QStringLiteral("followingTurn"));
    QCOMPARE(settings.value(orderKey).toStringList().at(1), QStringLiteral("future_plugin_widget"));
    ApplicationProfiles reopened(settings);
    QCOMPARE(reopened.widgets(), profiles.widgets());
    reopened.setActive(QStringLiteral("car"));
    QVERIFY(!streetNameEnabled(reopened));
    QCOMPARE(reopened.widgets().first().toMap().value(QStringLiteral("id")).toString(),
             QStringLiteral("nextTurn"));
    saveScreenshot(window, QStringLiteral("phone-widgets.png"));
    auto *resetAction = window->findChild<QObject *>(QStringLiteral("resetMapWidgets"));
    auto *resetDialog = window->findChild<QObject *>(QStringLiteral("resetWidgetsConfirmation"));
    QVERIFY(resetAction && resetDialog);
    const auto editedWidgets = profiles.widgets();
    const auto carWidgets = reopened.widgets();
    QQuickItem *resetEntry = nullptr;
    const auto findReset = [&](auto &&self, QQuickItem *parent) -> QQuickItem * {
        if (parent->isVisible() && parent->isEnabled()
            && parent->property("text").toString() == resetAction->property("text").toString()
            && parent->width() > 0 && parent->height() > 0)
            return parent;
        for (auto *child : parent->childItems())
            if (auto *found = self(self, child))
                return found;
        return nullptr;
    };
    QTRY_VERIFY((resetEntry = findReset(findReset, window->contentItem())));
    const auto resetCenter = sceneCenter(resetEntry);
    QVERIFY(QRect(QPoint(), window->size()).contains(resetCenter));
    const auto portraitKey = QStringLiteral("widgets/pedestrian/panelOrder/portrait");
    const auto portraitOrder = settings.value(portraitKey).toStringList();
    const auto landscapeOrder = settings.value(landscapeKey).toStringList();
    QVERIFY(!portraitOrder.isEmpty());
    QVERIFY(!landscapeOrder.isEmpty());
    QTest::touchEvent(window, touch).press(0, resetCenter, window);
    QTest::touchEvent(window, touch).release(0, resetCenter, window);
    QTRY_VERIFY(resetDialog->property("visible").toBool());
    saveScreenshot(window, QStringLiteral("phone-widget-reset-confirmation.png"));
    QVERIFY(tap("cancelWidgetReset"));
    QTRY_VERIFY(!resetDialog->property("visible").toBool());
    QCOMPARE(settings.value(portraitKey).toStringList(), portraitOrder);
    QCOMPARE(settings.value(landscapeKey).toStringList(), landscapeOrder);
    QCOMPARE(profiles.widgets(), editedWidgets);
    ApplicationProfiles cancelledReopened(settings);
    cancelledReopened.setActive(QStringLiteral("pedestrian"));
    QCOMPARE(cancelledReopened.widgets(), editedWidgets);

    QVERIFY(QMetaObject::invokeMethod(resetAction, "trigger"));
    QTRY_VERIFY(resetDialog->property("visible").toBool());
    profiles.setActive(QStringLiteral("car"));
    QTRY_VERIFY(!resetDialog->property("visible").toBool());
    QCOMPARE(profiles.widgets(), carWidgets);
    profiles.setActive(QStringLiteral("pedestrian"));
    QCOMPARE(profiles.widgets(), editedWidgets);

    QVERIFY(QMetaObject::invokeMethod(resetAction, "trigger"));
    QTRY_VERIFY(resetDialog->property("visible").toBool());
    QCOMPARE(settings.value(portraitKey).toStringList(), portraitOrder);
    QCOMPARE(settings.value(landscapeKey).toStringList(), landscapeOrder);
    QVERIFY(tap("confirmWidgetReset"));
    QTRY_VERIFY(!resetDialog->property("visible").toBool());
    QVERIFY(!settings.contains(portraitKey));
    QVERIFY(!settings.contains(landscapeKey));
    QTRY_VERIFY(!streetNameEnabled(profiles));
    QCOMPARE(profiles.widgets().first().toMap().value(QStringLiteral("id")).toString(),
             QStringLiteral("nextTurn"));
    ApplicationProfiles resetReopened(settings);
    resetReopened.setActive(QStringLiteral("pedestrian"));
    QCOMPARE(resetReopened.widgets(), profiles.widgets());
    resetReopened.setActive(QStringLiteral("car"));
    QCOMPARE(resetReopened.widgets(), carWidgets);

    QVERIFY(QMetaObject::invokeMethod(item("widgetsPage"), "closeRequested"));
    QVERIFY(profileLayersReady(window));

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
