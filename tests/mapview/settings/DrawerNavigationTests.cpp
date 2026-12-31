#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/CheckedTouch.h"
#include "mapview/FramePresentation.h"
#include "ProfilesTestSupport.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QLocale>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QTranslator>
#include <QtTest>

#include <algorithm>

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
    QQmlApplicationEngine engine;
    auto *window = loadPhoneProfilesWindow(engine, profiles);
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
    QVERIFY(CheckedTouch::tapControl(window, touch, rightPanel));
    QTRY_VERIFY(item("widgetsPage") && item("widgetsPage")->isVisible());
    QTRY_VERIFY(!layers->property("busy").toBool()
                && layers->property("currentItem").value<QQuickItem *>() == item("widgetsPage"));
    QCOMPARE(item("widgetsPage")->property("initialPanel").toString(), QStringLiteral("right"));
    QCOMPARE(item("widgetsPage")->property("initialLayout").toString(), layout);
    QVERIFY(item("editWidgetPanelOrder")->property("checked").toBool());
    int displayedEnabled = 0;
    for (const auto &widget : legacyWidgets) {
        const auto values = widget.toMap();
        if (values.value(QStringLiteral("placement")).toString() != QLatin1String("right"))
            continue;
        const auto name = QStringLiteral("panelWidget-") + values.value(QStringLiteral("id")).toString();
        auto *row = sceneItem(window->contentItem(), name);
        QVERIFY(row);
        QVERIFY(row->isVisible());
        QCOMPARE(row->property("widgetEnabled").toBool(), values.value(QStringLiteral("enabled")).toBool());
        if (row->property("widgetEnabled").toBool())
            ++displayedEnabled;
    }
    QCOMPARE(displayedEnabled, rightCount);
    auto *moveDown = item("panelMoveDown-trueBearing");
    QVERIFY(moveDown);
    QVERIFY(moveDown->isEnabled());
    QStringList rightBefore;
    for (const auto &widget : profiles.widgetsForLayout(layout)) {
        const auto values = widget.toMap();
        if (values.value(QStringLiteral("placement")).toString() == QLatin1String("right"))
            rightBefore.append(values.value(QStringLiteral("id")).toString());
    }
    const auto bearingIndex = rightBefore.indexOf(QStringLiteral("trueBearing"));
    QVERIFY(bearingIndex >= 0 && bearingIndex + 1 < rightBefore.size());
    auto expectedRight = rightBefore;
    expectedRight.swapItemsAt(bearingIndex, bearingIndex + 1);
    const auto beforeOrder = settings.value(QStringLiteral("widgets/default/panelOrder/portrait")).toStringList();
    QVERIFY(CheckedTouch::tapControl(window, touch, moveDown));
    QTRY_VERIFY(settings.value(QStringLiteral("widgets/default/panelOrder/portrait")).toStringList() != beforeOrder);
    const auto changedOrder = settings.value(QStringLiteral("widgets/default/panelOrder/portrait")).toStringList();
    QStringList rightAfter;
    for (const auto &widget : profiles.widgetsForLayout(layout)) {
        const auto values = widget.toMap();
        if (values.value(QStringLiteral("placement")).toString() == QLatin1String("right"))
            rightAfter.append(values.value(QStringLiteral("id")).toString());
    }
    QCOMPARE(rightAfter, expectedRight);
    QTRY_COMPARE(settings.value(QStringLiteral("widgets/default/panelOrder/portrait")).toStringList()
                     .count(QStringLiteral("future_widget")), 1);
    QVERIFY(QMetaObject::invokeMethod(item("widgetsPage"), "closeRequested"));
    QTRY_VERIFY(!layers->property("busy").toBool()
                && layers->property("currentItem").value<QQuickItem *>() == hub);
    for (const auto &panel : {QStringLiteral("left"), QStringLiteral("top"), QStringLiteral("bottom")}) {
        const auto name = QStringLiteral("configureScreenPanel-") + panel;
        auto *entry = sceneItem(window->contentItem(), name);
        QVERIFY(entry);
        QVERIFY(CheckedTouch::tapControl(window, touch, entry));
        QTRY_VERIFY(item("widgetsPage") && item("widgetsPage")->isVisible());
        QTRY_VERIFY(!layers->property("busy").toBool()
                    && layers->property("currentItem").value<QQuickItem *>() == item("widgetsPage"));
        QCOMPARE(item("widgetsPage")->property("initialPanel").toString(), panel);
        QVERIFY(QMetaObject::invokeMethod(item("widgetsPage"), "closeRequested"));
        QTRY_VERIFY(!layers->property("busy").toBool()
                    && layers->property("currentItem").value<QQuickItem *>() == hub);
    }
    QVERIFY(CheckedTouch::tapControl(window, touch, rightPanel));
    QTRY_VERIFY(item("widgetsPage") && item("widgetsPage")->isVisible());
    QTRY_VERIFY(!layers->property("busy").toBool()
                && layers->property("currentItem").value<QQuickItem *>() == item("widgetsPage"));
    QCOMPARE(settings.value(QStringLiteral("widgets/default/panelOrder/portrait")).toStringList()
                 .count(QStringLiteral("future_widget")), 1);
    QCOMPARE(settings.value(QStringLiteral("widgets/default/panelOrder/portrait")).toStringList(), changedOrder);
    QStringList reopenedRight;
    for (const auto &widget : profiles.widgetsForLayout(layout)) {
        const auto values = widget.toMap();
        if (values.value(QStringLiteral("placement")).toString() == QLatin1String("right"))
            reopenedRight.append(values.value(QStringLiteral("id")).toString());
    }
    QCOMPARE(reopenedRight, expectedRight);
    QVERIFY(QMetaObject::invokeMethod(item("widgetsPage"), "closeRequested"));
    QTRY_VERIFY(!layers->property("busy").toBool()
                && layers->property("currentItem").value<QQuickItem *>() == hub);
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
