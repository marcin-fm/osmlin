#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/CheckedTouch.h"
#include "mapview/FramePresentation.h"
#include "ProfilesTestSupport.h"
#include "widgets/AverageSpeed.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QLocale>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QTranslator>
#include <QtTest>

#include <algorithm>
#include <cmath>

using namespace MapViewTestSupport;

void MapViewTest::opensArabicDrawerSearchWithTouch()
{
    const QLocale previousLocale;
    const auto previousDirection = QGuiApplication::layoutDirection();
    const auto restore = qScopeGuard([previousLocale, previousDirection] {
        QLocale::setDefault(previousLocale);
        QGuiApplication::setLayoutDirection(previousDirection);
    });
    QLocale::setDefault(QLocale(QLocale::Arabic));
    QGuiApplication::setLayoutDirection(Qt::RightToLeft);
    QCOMPARE(QLocale().textDirection(), Qt::RightToLeft);
    QTranslator translator;
    QVERIFY(translator.load(QStringLiteral("osmlin_ar"), QCoreApplication::applicationDirPath()));
    QVERIFY(QCoreApplication::installTranslator(&translator));
    const auto removeTranslator = qScopeGuard([&translator] { QCoreApplication::removeTranslator(&translator); });
    const QString expected = QString::fromUtf8("بحث");
    QCOMPARE(QCoreApplication::translate("Main", "Search"), expected);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadPhoneProfilesWindow(engine, profiles);
    QVERIFY(window);
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer && !drawer->property("isMenu").toBool());
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    QCOMPARE(drawer->property("edge").toInt(), int(Qt::RightEdge));
    auto *content = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    auto *action = window->findChild<QObject *>(QStringLiteral("searchAction"));
    QVERIFY(action);
    QCOMPARE(action->property("text").toString(), expected);
    auto *row = sceneItem(content, QStringLiteral("compactDrawerAction-searchAction"));
    auto *label = sceneItem(content, QStringLiteral("compactDrawerAction-searchAction-label"));
    QVERIFY(row && label);
    QTRY_VERIFY(row->isVisible() && row->isEnabled() && label->isVisible());
    QCOMPARE(row->property("text").toString(), expected);
    QCOMPARE(label->property("text").toString(), expected);
    QSignalSpy clicked(row, SIGNAL(clicked()));
    QSignalSpy triggered(action, SIGNAL(triggered(QObject*)));
    QVERIFY(clicked.isValid());
    QVERIFY(triggered.isValid());
    const auto point = sceneCenter(row);
    QVERIFY(QRect(QPoint(), window->size()).contains(point));
    auto *touch = QTest::createTouchDevice();
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_COMPARE(clicked.count(), 1);
    QTRY_COMPARE(triggered.count(), 1);
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("searchPage"))
                && sceneItem(window->contentItem(), QStringLiteral("searchPage"))->isVisible());
}

void MapViewTest::switchesDrawerProfileInRtlWithTouch()
{
    const auto previousDirection = QGuiApplication::layoutDirection();
    const auto restore = qScopeGuard([previousDirection] {
        QGuiApplication::setLayoutDirection(previousDirection);
    });
    QGuiApplication::setLayoutDirection(Qt::RightToLeft);
    QCOMPARE(QGuiApplication::layoutDirection(), Qt::RightToLeft);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadPhoneProfilesWindow(engine, profiles);
    QVERIFY(window);
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    QVERIFY(drawer && !drawer->property("isMenu").toBool());
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    auto *content = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    auto *profileSwitch = sceneItem(content, QStringLiteral("drawerProfileSwitch"));
    QVERIFY(profileSwitch && profileSwitch->isVisible() && profileSwitch->isEnabled());
    QCOMPARE(drawer->property("edge").toInt(), int(Qt::RightEdge));
    auto *icon = sceneItem(content, QStringLiteral("drawerProfileIcon"));
    auto *backing = sceneItem(content, QStringLiteral("drawerProfileIconBacking"));
    auto *name = sceneItem(content, QStringLiteral("drawerProfileName"));
    QVERIFY(icon && backing && name && icon->isVisible() && backing->isVisible() && name->isVisible());
    QCOMPARE(icon->width(), 24.0);
    QCOMPARE(icon->height(), 24.0);
    QVERIFY(backing->width() > icon->width() && backing->height() > icon->height());
    QCOMPARE(backing->mapToScene(backing->boundingRect().center()),
             icon->mapToScene(icon->boundingRect().center()));
    QTRY_VERIFY(sceneCenter(icon).x() > sceneCenter(name).x());
    const auto point = sceneCenter(profileSwitch);
    QVERIFY(QRect(QPoint(), window->size()).contains(point));
    for (auto *ancestor = profileSwitch; ancestor; ancestor = ancestor->parentItem())
        if (ancestor->clip())
            QVERIFY(ancestor->contains(ancestor->mapFromScene(point)));
    auto *touch = QTest::createTouchDevice();
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(drawer->property("choosingProfile").toBool());
    QTest::touchEvent(window, touch).press(0, point, window);
    QTest::touchEvent(window, touch).release(0, point, window);
    QTRY_VERIFY(!drawer->property("choosingProfile").toBool());
    QVERIFY(drawer->property("opened").toBool());
    auto *configure = sceneItem(content, QStringLiteral("drawerConfigureProfile"));
    QVERIFY(configure && configure->isVisible() && configure->isEnabled());
    const auto configurePoint = sceneCenter(configure);
    QTest::touchEvent(window, touch).press(0, configurePoint, window);
    QTest::touchEvent(window, touch).release(0, configurePoint, window);
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("profilesPage"))
                && sceneItem(window->contentItem(), QStringLiteral("profilesPage"))->isVisible());
    auto *page = sceneItem(window->contentItem(), QStringLiteral("profilesPage"));
    QCOMPARE(page->property("title").toString(), QStringLiteral("Configure profile"));
    QVERIFY(QMetaObject::invokeMethod(page, "closeRequested"));
    QTRY_VERIFY(!sceneItem(window->contentItem(), QStringLiteral("profilesPage"))
                || !sceneItem(window->contentItem(), QStringLiteral("profilesPage"))->isVisible());
    QVERIFY(!drawer->property("opened").toBool());
}

void MapViewTest::opensDashboardFromDrawerWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadPhoneProfilesWindow(engine, profiles);
    QVERIFY(window);
    auto *dashboard = window->findChild<QObject *>(QStringLiteral("dashboardAction"));
    QVERIFY(dashboard);
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    auto *touch = QTest::createTouchDevice();
    tapDrawerAction(window, drawer, dashboard, touch,
                    QStringLiteral("phone-drawer-dashboard-icon.png"));
    if (QTest::currentTestFailed()) return;
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("dashboardPage"))
                && sceneItem(window->contentItem(), QStringLiteral("dashboardPage"))->isVisible());
}

void MapViewTest::opensConfigureScreenFromDrawer()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    // Legacy orders can contain unknown IDs and omit placement keys entirely.
    settings.setValue(QStringLiteral("widgets/default/panelOrder/portrait"),
                      QStringList{QStringLiteral("trueBearing"), QStringLiteral("future_widget")});
    ApplicationProfiles profiles(settings);
    const auto otherProfile = profiles.createProfile(QStringLiteral("default"), QStringLiteral("Other"));
    QVERIFY(!otherProfile.isEmpty());
    const auto otherStopsKey = QStringLiteral("widgets/%1/averageSpeed/skipStops").arg(otherProfile);
    settings.setValue(QStringLiteral("widgets/default/averageSpeed/skipStops"), true);
    settings.setValue(otherStopsKey, true);
    settings.setValue(QStringLiteral("widgets/default/placement/average_speed"), QStringLiteral("left"));
    settings.setValue(QStringLiteral("widgets/%1/placement/average_speed").arg(otherProfile), QStringLiteral("top"));
    QQmlApplicationEngine engine;
    QQmlComponent relay(&engine);
    relay.setData(R"(import QtQml
        Connections { function onActiveChanged() { objectName = target.active } })", QUrl());
    QScopedPointer<QObject> observer(relay.createWithInitialProperties(
        {{QStringLiteral("target"), QVariant::fromValue(&profiles)}}));
    QVERIFY2(observer, qPrintable(relay.errorString()));
    std::function<void()> earlyAction;
    QStringList activationOrder;
    QObject::connect(observer.data(), &QObject::objectNameChanged, &engine, [&] {
        activationOrder << profiles.active();
        qInfo() << "RELAY_EVENT" << activationOrder.size() << profiles.active()
                << observer->objectName() << bool(earlyAction);
        if (earlyAction && profiles.active() == otherProfile) {
            profiles.setActive(QStringLiteral("default"));
        } else if (earlyAction && profiles.active() == QLatin1String("default")) {
            earlyAction();
        }
    });
    AverageSpeed speed;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
        {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
        {QStringLiteral("averageSpeed"), QVariant::fromValue(&speed)}});
    QVERIFY(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("configureScreenAction"));
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    auto *touch = QTest::createTouchDevice();
    tapDrawerAction(window, drawer, action, touch, QStringLiteral("phone-drawer-screen.png"));
    if (QTest::currentTestFailed()) return;
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(item("configureScreenPage") && item("configureScreenPage")->isVisible());
    auto *hub = item("configureScreenPage");
    auto *pageStack = window->property("pageStack").value<QObject *>();
    QVERIFY(pageStack);
    auto *layers = pageStack->property("layers").value<QObject *>();
    QVERIFY(layers);
    QTRY_VERIFY(!layers->property("busy").toBool()
                && layers->property("currentItem").value<QQuickItem *>() == hub);
    QVERIFY(item("configureScreenProfile")->property("text").toString().contains(
        profiles.profiles().first().toMap().value(QStringLiteral("label")).toString()));
    auto *leftPanel = item("configureScreenPanel-left");
    QVERIFY(leftPanel);
    auto *map = hub->property("mapView").value<QQuickItem *>();
    QVERIFY(map);
    const auto layout = map->width() > map->height() ? QStringLiteral("landscape") : QStringLiteral("portrait");
    const auto legacyWidgets = profiles.widgetsForLayout(layout);
    auto membership = [](const QVariantList &widgets) {
        QMap<QString, QPair<QString, bool>> result;
        for (const auto &widget : widgets) {
            const auto values = widget.toMap();
            if (values.contains(QStringLiteral("placement")))
                result.insert(values.value(QStringLiteral("id")).toString(),
                              {values.value(QStringLiteral("placement")).toString(),
                               values.value(QStringLiteral("enabled")).toBool()});
        }
        return result;
    };
    QCOMPARE(membership(profiles.widgetsForLayout(QStringLiteral("portrait"))),
             membership(profiles.widgetsForLayout(QStringLiteral("landscape"))));
    const auto legacyBearing = std::find_if(legacyWidgets.cbegin(), legacyWidgets.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("id")).toString() == QLatin1String("trueBearing");
    });
    QVERIFY(legacyBearing != legacyWidgets.cend());
    QCOMPARE(legacyBearing->toMap().value(QStringLiteral("placement")).toString(), QStringLiteral("right"));
    QVERIFY(!settings.contains(QStringLiteral("widgets/default/placement/trueBearing")));
    auto *rightPanel = item("configureScreenPanel-right");
    QVERIFY(rightPanel);
    int rightCount = 0;
    for (const auto &widget : legacyWidgets) {
        const auto values = widget.toMap();
        if (values.value(QStringLiteral("placement")).toString() == QLatin1String("right")
            && values.value(QStringLiteral("enabled")).toBool())
            ++rightCount;
    }
    QCOMPARE(rightPanel->property("text").toString(), QStringLiteral("Right panel: %1").arg(rightCount));
    int expectedCount = 0;
    for (const auto &widget : profiles.widgetsForLayout(layout)) {
        const auto values = widget.toMap();
        if (values.value(QStringLiteral("placement")).toString() == QLatin1String("left")
            && values.value(QStringLiteral("enabled")).toBool())
            ++expectedCount;
    }
    QCOMPARE(leftPanel->property("text").toString(), QStringLiteral("Left panel: %1").arg(expectedCount));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("trueBearing"), true));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("relative_bearing"), true));
    QVERIFY(CheckedTouch::tapControl(window, touch, rightPanel));
    QTRY_VERIFY(item("widgetPanelPage") && item("widgetPanelPage")->isVisible());
    QTRY_VERIFY(!layers->property("busy").toBool()
                && layers->property("currentItem").value<QQuickItem *>() == item("widgetPanelPage"));
    QCOMPARE(item("widgetPanelPage")->property("selectedPanel").toString(), QStringLiteral("right"));
    QCOMPARE(item("widgetPanelPage")->property("layout").toString(), layout);
    const auto profileA = profiles.createProfile(QStringLiteral("default"),
        QStringLiteral("A very long synthetic profile with a shared prefix ending alpha"));
    const auto profileB = profiles.createProfile(QStringLiteral("default"),
        QStringLiteral("A very long synthetic profile with a shared prefix ending bravo"));
    QVERIFY(!profileA.isEmpty());
    QVERIFY(!profileB.isEmpty());
    for (const auto &profileId : {profileA, profileB}) {
        profiles.setActive(profileId);
        auto *profileButton = item("widgetPanelProfile");
        QVERIFY(profileButton);
        QTRY_VERIFY(profileButton->property("text").toString().contains(
            profileId == profileA ? QStringLiteral("alpha") : QStringLiteral("bravo")));
        QVERIFY(CheckedTouch::tapControl(window, touch, profileButton));
        auto *nameDialog = window->findChild<QObject *>(QStringLiteral("widgetProfileNameDialog"));
        QVERIFY(nameDialog);
        QTRY_VERIFY(nameDialog->property("opened").toBool());
        QVERIFY(item("widgetProfileFullName")->property("text").toString().endsWith(
            profileId == profileA ? QStringLiteral("alpha") : QStringLiteral("bravo")));
        QVERIFY(QMetaObject::invokeMethod(nameDialog, "close"));
        QTRY_VERIFY(!nameDialog->property("visible").toBool());
    }
    profiles.setActive(QStringLiteral("default"));
    auto *firstUp = item("panelEditorMoveUp-trueBearing");
    auto *lastDown = item("panelEditorMoveDown-relative_bearing");
    QVERIFY(firstUp && !firstUp->isEnabled());
    QVERIFY(lastDown && !lastDown->isEnabled());
    auto *add = item("addPanelWidget");
    QVERIFY(add && CheckedTouch::tapControl(window, touch, add));
    auto *addDialog = window->findChild<QObject *>(QStringLiteral("addPanelWidgetDialog"));
    QVERIFY(addDialog);
    QTRY_VERIFY(addDialog->property("opened").toBool());
    const auto originalSize = window->size();
    for (const int width : {390, 320}) {
        window->resize(width, originalSize.height());
        QTRY_VERIFY(qAbs(addDialog->property("x").toReal()
                         - (width - addDialog->property("width").toReal()) / 2) < 1);
        const qreal left = addDialog->property("x").toReal();
        const qreal right = width - left - addDialog->property("width").toReal();
        QVERIFY(left >= 0);
        QVERIFY(right >= 0);
        QVERIFY(qAbs(left - right) < 1);
    }
    window->resize(originalSize);
    QVERIFY(!item("addPanelWidget-trip_recording_max_speed"));
    auto *search = item("widgetCatalogSearch");
    QVERIFY(search);
    search->forceActiveFocus();
    QTRY_VERIFY(search->hasActiveFocus());
    QVERIFY(search->setProperty("text", QStringLiteral("current TIME")));
    QTRY_VERIFY(item("addPanelWidget-plain_time") && item("addPanelWidget-plain_time")->isVisible());
    QTRY_VERIFY(!item("addPanelWidget-battery") || !item("addPanelWidget-battery")->isVisible());
    QVERIFY(search->setProperty("text", QStringLiteral("battery")));
    QTRY_VERIFY(item("addPanelWidget-battery") && item("addPanelWidget-battery")->isVisible());
    QTRY_VERIFY(!item("addPanelWidget-plain_time") || !item("addPanelWidget-plain_time")->isVisible());
    QVERIFY(search->setProperty("text", QStringLiteral("bearing")));
    QTRY_VERIFY(item("widgetCatalogGroup-bearing") && item("widgetCatalogGroup-bearing")->isVisible());
    QTRY_VERIFY(item("addPanelWidget-magnetic_bearing") && item("addPanelWidget-magnetic_bearing")->isVisible());
    QVERIFY(CheckedTouch::tapControl(window, touch, item("widgetCatalogGroup-bearing")));
    QTRY_COMPARE(addDialog->property("selectedCategory").toString(), QStringLiteral("bearing"));
    QTRY_VERIFY(item("addPanelWidget-magnetic_bearing") && item("addPanelWidget-magnetic_bearing")->isVisible());
    auto *groupBack = item("widgetCatalogGroupBack");
    QVERIFY(groupBack);
    groupBack->forceActiveFocus();
    QTRY_VERIFY(groupBack->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_COMPARE(addDialog->property("selectedCategory").toString(), QString());
    QCOMPARE(search->property("text").toString(), QStringLiteral("bearing"));
    QTRY_VERIFY(search->hasActiveFocus());
    QVERIFY(search->setProperty("text", QStringLiteral("no such widget")));
    QTRY_VERIFY(!item("addPanelWidget-plain_time") || !item("addPanelWidget-plain_time")->isVisible());
    auto *clear = item("widgetCatalogClear");
    QVERIFY(clear);
    QTRY_VERIFY(clear->isVisible() && clear->isEnabled());
    QSignalSpy clearPressed(clear, SIGNAL(pressed()));
    QSignalSpy clearClicked(clear, SIGNAL(clicked()));
    QVERIFY(CheckedTouch::tapControl(window, touch, clear));
    QTRY_COMPARE(clearPressed.count(), 1);
    QTRY_COMPARE(clearClicked.count(), 1);
    QTRY_COMPARE(search->property("text").toString(), QString());
    QTRY_VERIFY(item("addPanelWidget-plain_time") && item("addPanelWidget-plain_time")->isVisible());
    const auto beforeCancel = profiles.widgets();
    QVERIFY(QMetaObject::invokeMethod(addDialog, "close"));
    QTRY_VERIFY(!addDialog->property("opened").toBool());
    QCOMPARE(profiles.widgets(), beforeCancel);
    QVERIFY(CheckedTouch::tapControl(window, touch, add));
    QTRY_VERIFY(addDialog->property("opened").toBool());
    profiles.setActive(profileA);
    QTRY_VERIFY(!addDialog->property("visible").toBool());
    profiles.setActive(QStringLiteral("default"));
    QVERIFY(!addDialog->property("visible").toBool());
    QVERIFY(CheckedTouch::tapControl(window, touch, add));
    QTRY_VERIFY(addDialog->property("opened").toBool());
    QVERIFY(search->setProperty("text", QStringLiteral("average speed")));
    QTRY_VERIFY(item("addPanelWidget-average_speed") && item("addPanelWidget-average_speed")->isVisible());
    auto *averageChoice = item("addPanelWidget-average_speed");
    QVERIFY(CheckedTouch::tapControl(window, touch, averageChoice));
    auto *speedDialog = window->findChild<QObject *>(QStringLiteral("averageSpeedSettingsDialog"));
    QVERIFY(speedDialog);
    QTRY_VERIFY(speedDialog->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(speedDialog, "reject"));
    QTRY_VERIFY(!speedDialog->property("visible").toBool());
    QVERIFY(addDialog->property("opened").toBool());
    QCOMPARE(search->property("text").toString(), QStringLiteral("average speed"));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("addPanelWidget-average_speed")));
    QTRY_VERIFY(speedDialog->property("opened").toBool());
    auto *takeStops = item("averageSpeedTakeStops");
    QVERIFY(takeStops && CheckedTouch::tapControl(window, touch, takeStops));
    const auto defaultBeforeSwitch = profiles.widgets();
    profiles.setActive(profileA);
    const auto otherBefore = profiles.widgets();
    QTRY_VERIFY(!speedDialog->property("visible").toBool());
    QTRY_VERIFY(!addDialog->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(speedDialog, "accept"));
    QCOMPARE(profiles.widgets(), otherBefore);
    profiles.setActive(QStringLiteral("default"));
    QCOMPARE(profiles.widgets(), defaultBeforeSwitch);
    QVERIFY(!addDialog->property("visible").toBool());
    QVERIFY(CheckedTouch::tapControl(window, touch, add));
    QTRY_VERIFY(addDialog->property("opened").toBool());
    QVERIFY(search->setProperty("text", QStringLiteral("average speed")));
    QTRY_VERIFY(item("addPanelWidget-average_speed"));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("addPanelWidget-average_speed")));
    QTRY_VERIFY(speedDialog->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(speedDialog, "accept"));
    QTRY_VERIFY(!addDialog->property("opened").toBool());
    QVERIFY(!settings.contains(QStringLiteral("widgets/default/placement/average_speed")));
    const auto addedWidgets = profiles.widgets();
    const auto added = std::find_if(addedWidgets.cbegin(), addedWidgets.cend(), [](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("id")) == QLatin1String("average_speed");
    });
    QVERIFY(added != addedWidgets.cend());
    QCOMPARE(added->toMap().value(QStringLiteral("placement")).toString(), QStringLiteral("right"));
    QVERIFY(added->toMap().value(QStringLiteral("enabled")).toBool());
    QVERIFY(settings.value(QStringLiteral("widgets/default/enabled")).toStringList().contains(QStringLiteral("average_speed")));
    QCOMPARE(settings.value(QStringLiteral("widgets/%1/placement/average_speed").arg(otherProfile)).toString(), QStringLiteral("top"));
    QVERIFY(!settings.value(QStringLiteral("widgets/%1/enabled").arg(otherProfile)).toStringList().contains(QStringLiteral("average_speed")));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("average_speed"), false));
    auto ids = [&profiles](const QString &orientation) {
        QStringList result;
        for (const auto &widget : profiles.widgetsForLayout(orientation))
            if (widget.toMap().contains(QStringLiteral("placement")))
                result.append(widget.toMap().value(QStringLiteral("id")).toString());
        return result;
    };
    const auto landscapeBefore = ids(QStringLiteral("landscape"));
    auto expected = ids(layout);
    const int first = expected.indexOf(QStringLiteral("trueBearing"));
    const int last = expected.indexOf(QStringLiteral("relative_bearing"));
    QVERIFY(first >= 0 && last > first + 1);
    const int hidden = expected.indexOf(QStringLiteral("magnetic_bearing"));
    QVERIFY(hidden > first && hidden < last);
    const auto visibleState = membership(profiles.widgetsForLayout(layout));
    QVERIFY(visibleState.contains(QStringLiteral("magnetic_bearing")));
    QVERIFY(!visibleState.value(QStringLiteral("magnetic_bearing")).second);
    expected.swapItemsAt(first, last);
    auto *moveDown = item("panelEditorMoveDown-trueBearing");
    QVERIFY(moveDown && moveDown->isEnabled());
    qInfo() << "REORDER_STATE" << addDialog->property("visible") << addDialog->property("opened")
            << speedDialog->property("visible") << window->activeFocusItem() << ids(layout);
    QSignalSpy movePressed(moveDown, SIGNAL(pressed()));
    QSignalSpy moveClicked(moveDown, SIGNAL(clicked()));
    QVERIFY(CheckedTouch::tapControl(window, touch, moveDown));
    qInfo() << "REORDER_RECEIVER" << movePressed.count() << moveClicked.count() << window->mouseGrabberItem()
            << addDialog->property("visible") << ids(layout);
    QTRY_COMPARE(ids(layout), expected);
    QCOMPARE(ids(QStringLiteral("landscape")), landscapeBefore);
    QCOMPARE(settings.value(QStringLiteral("widgets/default/panelOrder/portrait")).toStringList()
                 .count(QStringLiteral("future_widget")), 1);
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("magnetic_bearing"), true));
    QCOMPARE(ids(layout), expected);
    QVERIFY(QMetaObject::invokeMethod(item("widgetPanelPage"), "closeRequested"));
    QTRY_VERIFY(!layers->property("busy").toBool()
                && layers->property("currentItem").value<QQuickItem *>() == hub);
    for (const auto &panel : {QStringLiteral("left"), QStringLiteral("top"), QStringLiteral("bottom"), QStringLiteral("right")}) {
        const auto name = QStringLiteral("configureScreenPanel-") + panel;
        auto *entry = sceneItem(window->contentItem(), name);
        QVERIFY(entry && CheckedTouch::tapControl(window, touch, entry));
        QTRY_VERIFY(item("widgetPanelPage") && item("widgetPanelPage")->isVisible());
        QTRY_VERIFY(!layers->property("busy").toBool()
                    && layers->property("currentItem").value<QQuickItem *>() == item("widgetPanelPage"));
        QCOMPARE(item("widgetPanelPage")->property("selectedPanel").toString(), panel);
        QVERIFY(QMetaObject::invokeMethod(item("widgetPanelPage"), "closeRequested"));
        QTRY_VERIFY(!layers->property("busy").toBool()
                    && layers->property("currentItem").value<QQuickItem *>() == hub);
    }
    QCOMPARE(ids(layout), expected);
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("trueBearing"), false));
    auto *widgets = item("configureScreenWidgets");
    QVERIFY(widgets);
    QSignalSpy widgetsPressed(widgets, SIGNAL(pressed()));
    QSignalSpy widgetsClicked(widgets, SIGNAL(clicked()));
    QVERIFY(CheckedTouch::tapControl(window, touch, widgets));
    QTRY_COMPARE(widgetsPressed.count(), 1);
    QTRY_COMPARE(widgetsClicked.count(), 1);
    QTRY_VERIFY(item("widgetsPage") && item("widgetsPage")->isVisible());
    QTRY_VERIFY(!layers->property("busy").toBool()
                && layers->property("currentItem").value<QQuickItem *>() == item("widgetsPage"));
    auto *settingsButton = item("widgetAverageSpeedSettings-average_speed");
    QVERIFY(settingsButton);
    revealControl(settingsButton);
    QVERIFY(QTest::qWaitFor([&] { QPointF center; return CheckedTouch::centerVisibleThroughClips(settingsButton, center); }));
    QVERIFY(CheckedTouch::tapControl(window, touch, settingsButton));
    auto *editorSpeedDialog = window->findChild<QObject *>(QStringLiteral("averageSpeedSettingsDialog"));
    QVERIFY(editorSpeedDialog);
    QTRY_VERIFY(editorSpeedDialog->property("opened").toBool());
    auto *reset = item("resetAverageSpeed");
    QVERIFY(reset && reset->isVisible() && reset->isEnabled());
    QCOMPARE(editorSpeedDialog->property("averageSpeed").value<AverageSpeed *>(), &speed);
    QGeoPositionInfo sample(QGeoCoordinate(1, 2), QDateTime::currentDateTimeUtc());
    sample.setAttribute(QGeoPositionInfo::GroundSpeed, 5.0);
    speed.addFix(sample, QDateTime::currentMSecsSinceEpoch());
    QVERIFY(std::isfinite(speed.value()) && speed.value() > 0);
    QVERIFY(CheckedTouch::tapControl(window, touch, reset));
    QTRY_VERIFY(!std::isfinite(speed.value()));
    speed.addFix(sample, QDateTime::currentMSecsSinceEpoch() + 2);
    QTRY_VERIFY(std::isfinite(speed.value()) && speed.value() > 0);
    const auto editorBeforeCancel = profiles.widgets();
    auto *stops = item("averageSpeedTakeStops");
    QVERIFY(stops && CheckedTouch::tapControl(window, touch, stops));
    QVERIFY(QMetaObject::invokeMethod(editorSpeedDialog, "reject"));
    QTRY_VERIFY(!editorSpeedDialog->property("visible").toBool());
    QCOMPARE(profiles.widgets(), editorBeforeCancel);
    QVERIFY(CheckedTouch::tapControl(window, touch, settingsButton));
    QTRY_VERIFY(editorSpeedDialog->property("opened").toBool());
    // Settled A -> B -> A, with no synthetic action.
    activationOrder.clear();
    earlyAction = [] {};
    profiles.setActive(otherProfile);
    earlyAction = {};
    qInfo() << "NESTED_NO_ACTION" << activationOrder << editorSpeedDialog->property("visible")
            << editorSpeedDialog->property("editValid");
    QTRY_VERIFY(!editorSpeedDialog->property("visible").toBool());
    QCOMPARE(activationOrder, QStringList({otherProfile, QStringLiteral("default")}));
    QCOMPARE(profiles.widgets(), editorBeforeCancel);
    QVERIFY(std::isfinite(speed.value()) && speed.value() > 0);

    QVERIFY(CheckedTouch::tapControl(window, touch, settingsButton));
    QTRY_VERIFY(editorSpeedDialog->property("opened").toBool());
    auto *earlyReset = item("resetAverageSpeed");
    QVERIFY(earlyReset);
    bool injected = false;
    double beforeEarlyReset = 0;
    double afterEarlyReset = 0;
    activationOrder.clear();
    const int resetGeneration = editorSpeedDialog->property("editGeneration").toInt();
    earlyAction = [&] {
        qInfo() << "INNER_A_RESET" << profiles.active() << editorSpeedDialog->property("editGeneration")
                << editorSpeedDialog->property("editValid") << editorSpeedDialog->property("visible") << speed.value();
        QCOMPARE(editorSpeedDialog->property("editGeneration").toInt(), resetGeneration);
        beforeEarlyReset = speed.value();
        injected = QMetaObject::invokeMethod(earlyReset, "clicked");
        afterEarlyReset = speed.value();
        qInfo() << "RESET_IMMEDIATE_VALUES" << beforeEarlyReset << afterEarlyReset;
    };
    profiles.setActive(otherProfile);
    earlyAction = {};
    qInfo() << "RESET_UNWOUND_VALUES" << beforeEarlyReset << afterEarlyReset << speed.value()
            << "ORDER" << activationOrder;
    QVERIFY(injected);
    QCOMPARE(activationOrder, QStringList({otherProfile, QStringLiteral("default")}));
    QCOMPARE(profiles.active(), QStringLiteral("default"));
    QTRY_VERIFY(!editorSpeedDialog->property("visible").toBool());
    QCOMPARE(profiles.widgets(), editorBeforeCancel);
    QVERIFY(std::isfinite(speed.value()) && speed.value() > 0);

    QVERIFY(CheckedTouch::tapControl(window, touch, settingsButton));
    QTRY_VERIFY(editorSpeedDialog->property("opened").toBool());
    stops = item("averageSpeedTakeStops");
    QVERIFY(stops);
    const bool savedSkipStops = settings.value(QStringLiteral("widgets/default/averageSpeed/skipStops"), true).toBool();
    QVERIFY(CheckedTouch::tapControl(window, touch, stops));
    QCOMPARE(stops->property("checked").toBool(), savedSkipStops);
    QSignalSpy applied(editorSpeedDialog, SIGNAL(optionsApplied(QString,int)));
    QSignalSpy changes(&profiles, SIGNAL(widgetsChanged()));
    activationOrder.clear();
    const int acceptGeneration = editorSpeedDialog->property("editGeneration").toInt();
    injected = false;
    earlyAction = [&] {
        qInfo() << "INNER_A_ACCEPT" << profiles.active() << editorSpeedDialog->property("editGeneration")
                << editorSpeedDialog->property("editValid") << editorSpeedDialog->property("visible")
                << stops->property("checked");
        QCOMPARE(editorSpeedDialog->property("editGeneration").toInt(), acceptGeneration);
        injected = QMetaObject::invokeMethod(editorSpeedDialog, "accept");
    };
    profiles.setActive(otherProfile);
    earlyAction = {};
    QVERIFY(injected);
    QCOMPARE(activationOrder, QStringList({otherProfile, QStringLiteral("default")}));
    QTRY_VERIFY(!editorSpeedDialog->property("visible").toBool());
    QCOMPARE(settings.value(QStringLiteral("widgets/default/averageSpeed/skipStops"), true).toBool(), savedSkipStops);
    QCOMPARE(settings.value(otherStopsKey).toBool(), savedSkipStops);
    QCOMPARE(applied.count(), 0);

    // Positive control: a fresh editor really can apply a changed value.
    QVERIFY(CheckedTouch::tapControl(window, touch, settingsButton));
    QTRY_VERIFY(editorSpeedDialog->property("opened").toBool());
    stops = item("averageSpeedTakeStops");
    QVERIFY(stops && CheckedTouch::tapControl(window, touch, stops));
    QVERIFY(QMetaObject::invokeMethod(editorSpeedDialog, "accept"));
    QTRY_COMPARE(applied.count(), 1);
    QCOMPARE(settings.value(QStringLiteral("widgets/default/averageSpeed/skipStops"), true).toBool(), !savedSkipStops);
    QCOMPARE(settings.value(otherStopsKey).toBool(), savedSkipStops);
    for (const bool expected : {true, false}) {
        QPointer<QQuickItem> checkbox;
        const auto ready = [&] {
            checkbox = item("showWidget-trueBearing");
            if (!checkbox)
                return false;
            revealControl(checkbox);
            if (!waitForFramePresentation(window) || !checkbox || checkbox != item("showWidget-trueBearing"))
                return false;
            const auto bounds = checkbox->mapRectToScene(checkbox->boundingRect());
            QPointF center;
            return waitForFramePresentation(window) && checkbox && checkbox == item("showWidget-trueBearing")
                && checkbox->mapRectToScene(checkbox->boundingRect()) == bounds
                && CheckedTouch::centerVisibleThroughClips(checkbox, center);
        };
        QVERIFY(QTest::qWaitFor(ready));
        QCOMPARE(checkbox->property("checked").toBool(), !expected);
        QVERIFY(CheckedTouch::tapControl(window, touch, checkbox));
        QTRY_VERIFY(item("showWidget-trueBearing")
                    && item("showWidget-trueBearing")->property("checked").toBool() == expected);
    }
    QVERIFY(QMetaObject::invokeMethod(item("widgetsPage"), "closeRequested"));
    QTRY_VERIFY(hub->isVisible());
    QTRY_VERIFY(!layers->property("busy").toBool()
                && layers->property("currentItem").value<QQuickItem *>() == hub);
    auto *distance = item("configureScreenDistanceByTap");
    QVERIFY(distance);
    QSignalSpy distancePressed(distance, SIGNAL(pressed()));
    QSignalSpy distanceClicked(distance, SIGNAL(clicked()));
    QVERIFY(CheckedTouch::tapControl(window, touch, distance));
    QTRY_COMPARE(distancePressed.count(), 1);
    QTRY_COMPARE(distanceClicked.count(), 1);
    auto *dialog = window->findChild<QObject *>(QStringLiteral("distanceByTapDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    auto *toggle = item("showDistanceByTap");
    QVERIFY(toggle);
    const bool initial = toggle->property("checked").toBool();
    QVERIFY(CheckedTouch::tapControl(window, touch, toggle));
    QTRY_COMPARE(toggle->property("checked").toBool(), !initial);
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(CheckedTouch::tapControl(window, touch, distance));
    QTRY_VERIFY(dialog->property("opened").toBool());
    QCOMPARE(item("showDistanceByTap")->property("checked").toBool(), !initial);
    QVERIFY(QMetaObject::invokeMethod(dialog, "close"));
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(hub, "closeRequested"));
    QTRY_VERIFY(!item("configureScreenPage") || !item("configureScreenPage")->isVisible());
}
