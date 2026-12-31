#include <OsmAndCore/GpxDocument.h>

#include "ProfilesTest.h"
#include "mapview/FramePresentation.h"
#include "mapview/settings/ProfilesTestSupport.h"
#include "mapview/MainWindow.h"
#include "desktop/TouchpadScroll.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "mapview/CheckedTouch.h"
#include "map/MapView.h"
#include "location/MapLocation.h"
#include "settings/ApplicationProfiles.h"
#include "plugins/BundledPlugins.h"
#include "tracks/Tracks.h"
#include "fixtures/MapDownloadFixtures.h"

#include <QAccessible>
#include <QFile>
#include <QDir>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QInputDevice>
#include <QJsonObject>
#include <QLocale>
#include <QMetaType>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QPointer>
#include <QPointingDevice>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariant>
#include <QWheelEvent>
#include <QtTest>

#include <cmath>
#include <limits>

using namespace MapViewTestSupport;

void ProfilesTest::observesActivationTokenOrdering()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setAvailable(QStringLiteral("car"), true));
    const auto initial = profiles.activeToken();
    QCOMPARE(initial, QString::number(profiles.activeGeneration()));
    profiles.setActive(profiles.active());
    profiles.setActive(QStringLiteral("not-a-profile"));
    QCOMPARE(profiles.activeToken(), initial);

    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("testProfiles"), &profiles);
    QQmlComponent component(&engine);
    component.setData(R"(
        import QtQml
        QtObject {
            property var observed: []
            property var types: []
            property Connections connection: Connections {
                target: testProfiles
                function onActiveChanged() {
                    observed = observed.concat(testProfiles.activeToken())
                    types = types.concat(typeof testProfiles.activeToken())
                }
            }
        }
    )", QUrl());
    QScopedPointer<QObject> observer(component.create());
    QVERIFY2(observer, qPrintable(component.errorString()));
    QStringList cppTokens;
    bool nested = false;
    QObject::connect(&profiles, &ApplicationProfiles::activeChanged, &profiles, [&] {
        cppTokens.append(profiles.activeToken());
        if (!nested && profiles.active() == QLatin1String("car")) {
            nested = true;
            profiles.setActive(QStringLiteral("default"));
            cppTokens.append(profiles.activeToken());
        }
    });
    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(profiles.active(), QStringLiteral("default"));
    const auto first = QString::number(initial.toULongLong() + 1);
    const auto second = QString::number(initial.toULongLong() + 2);
    QCOMPARE(cppTokens, (QStringList{first, second, second}));
    QCOMPARE(observer->property("observed").toStringList(), (QStringList{first, second}));
    QCOMPARE(observer->property("types").toStringList(), (QStringList{QStringLiteral("string"), QStringLiteral("string")}));
    profiles.setActive(QStringLiteral("car"));
    const auto beforeFallback = profiles.activeGeneration();
    QVERIFY(profiles.setAvailable(QStringLiteral("car"), false));
    QCOMPARE(profiles.active(), QStringLiteral("default"));
    QCOMPARE(profiles.activeGeneration(), beforeFallback + 1);
    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(profiles.activeGeneration(), beforeFallback + 1);
}

void ProfilesTest::profileRowSwipeDoesNotChangeAvailability()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("profiles.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 320}, {QStringLiteral("height"), 530},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    QVERIFY(triggerProfilesAction(window));
    auto row = [window] { return sceneItem(window->contentItem(), QStringLiteral("enableProfile-ski")); };
    QTRY_VERIFY(row());
    auto *page = sceneItem(window->contentItem(), QStringLiteral("profilesPage"));
    QVERIFY(page);
    auto *scroll = qobject_cast<QQuickItem *>(page->property("flickable").value<QObject *>());
    QVERIFY(scroll);
    QTRY_VERIFY(scroll->property("contentHeight").toReal() > scroll->height());
    auto *touch = QTest::createTouchDevice();
    QSignalSpy changes(&profiles, &ApplicationProfiles::availabilityChanged);
    for (int attempt = 0; attempt < 12 && !controlInViewport(window, row()); ++attempt) {
        auto gesture = QTest::touchEvent(window, touch, false);
        const QPoint start(8, 420), end(8, 120);
        gesture.press(0, start, window).commit();
        for (int step = 1; step <= 20; ++step) {
            gesture.move(0, start + (end - start) * step / 20, window).commit();
            QTest::qWait(15);
        }
        gesture.release(0, end, window).commit();
        QTRY_VERIFY(!scroll->property("moving").toBool());
    }
    QTRY_VERIFY(row() && controlInViewport(window, row()));
    QCOMPARE(changes.count(), 0);
    for (int direction : {-1, 1}) {
        QTRY_VERIFY(!scroll->property("moving").toBool());
        QVERIFY(row() && controlInViewport(window, row()));
        auto *current = row();
        QVERIFY(current);
        const auto center = current->mapToScene(current->boundingRect().center()).toPoint();
        const auto beforeY = scroll->property("contentY").toReal();
        const QPoint start = center - QPoint(direction * 80, 0);
        const QPoint end = center + QPoint(direction * 80, 0);
        auto sequence = QTest::touchEvent(window, touch, false);
        sequence.press(0, start, window).commit();
        QVERIFY(row() == current && current->property("pressed").toBool());
        for (int step = 1; step <= 16; ++step) {
            sequence.move(0, start + (end - start) * step / 16, window).commit();
            QTest::qWait(20);
        }
        sequence.release(0, end, window).commit();
        QTest::qWait(200);
        QCOMPARE(changes.count(), 0);
        QVERIFY(row() && !row()->property("checked").toBool());
        QCOMPARE(scroll->property("contentY").toReal(), beforeY);
    }
    QVERIFY(row() && controlInViewport(window, row()));
    QTRY_VERIFY(!scroll->property("moving").toBool());
    QVERIFY(CheckedTouch::tapControl(window, touch, row()));
    QTRY_COMPARE(changes.count(), 1);
    QTRY_VERIFY(row() && row()->property("checked").toBool());
    row()->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Space);
    QTRY_COMPARE(changes.count(), 2);
    QTRY_VERIFY(row() && !row()->property("checked").toBool());
    auto *accessible = QAccessible::queryAccessibleInterface(row());
    QVERIFY(accessible && accessible->actionInterface());
    accessible->actionInterface()->doAction(QAccessibleActionInterface::pressAction());
    QTRY_COMPARE(changes.count(), 3);
    QTRY_VERIFY(row() && row()->property("checked").toBool());
    QTRY_VERIFY(row()->width() > 200 && row()->height() >= 72 && controlInViewport(window, row()));
    QTRY_VERIFY(!scroll->property("moving").toBool());
    auto *indicator = row()->property("indicator").value<QQuickItem *>();
    QVERIFY(indicator);
    auto *thumb = sceneItem(indicator, QStringLiteral("switchThumb"));
    QVERIFY(thumb);
    const auto thumbCenter = thumb->mapToScene(thumb->boundingRect().center()).toPoint();
    auto drag = QTest::touchEvent(window, touch, false);
    drag.press(0, thumbCenter, window).commit();
    QVERIFY(row()->property("pressed").toBool());
    for (int step = 1; step <= 8; ++step) {
        drag.move(0, thumbCenter - QPoint(step * 3, 0), window).commit();
        QTest::qWait(20);
    }
    drag.release(0, thumbCenter - QPoint(24, 0), window).commit();
    QTRY_COMPARE(changes.count(), 4);
    QTRY_VERIFY(row() && !row()->property("checked").toBool());
}

void ProfilesTest::narrowDrawerFitsProfileAndUploadLabels()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadPhoneProfilesWindow(engine, profiles);
    QVERIFY(window);
    auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
    auto *upload = window->findChild<QObject *>(QStringLiteral("osmBulkUploadAction"));
    QVERIFY(drawer && upload && !drawer->property("isMenu").toBool());
    QVERIFY(upload->setProperty("visible", true));
    // At 1.5x scale the drawer occupies 192 logical pixels of a 360-pixel screen.
    QVERIFY(drawer->setProperty("width", 192));
    QVERIFY(QMetaObject::invokeMethod(drawer, "open"));
    QTRY_VERIFY(drawer->property("opened").toBool());
    QCOMPARE(drawer->property("width").toReal(), 192.0);
    auto *content = drawer->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    auto *profile = sceneItem(content, QStringLiteral("drawerProfileSwitch"));
    auto *subtitle = sceneItem(content, QStringLiteral("drawerHeaderProfileSubtitle"));
    auto *row = sceneItem(content, QStringLiteral("compactDrawerAction-osmBulkUploadAction"));
    auto *label = sceneItem(content, QStringLiteral("compactDrawerAction-osmBulkUploadAction-label"));
    QVERIFY(profile && subtitle && row && label);
    const auto fits = [](QQuickItem *text, QQuickItem *control) {
        return text->isVisible() && text->width() > 0 && text->height() > 0
            && !text->property("truncated").toBool()
            && text->property("contentWidth").toReal() <= text->width()
            && text->property("contentHeight").toReal() <= text->height()
            && control->boundingRect().contains(text->mapRectToItem(control, text->boundingRect()));
    };
    QCOMPARE(subtitle->property("text").toString(), QStringLiteral("OsmAnd profile"));
    QCOMPARE(label->property("text").toString(), QStringLiteral("Upload OpenStreetMap drafts"));
    QTRY_VERIFY(fits(subtitle, profile) && fits(label, row));
    QVERIFY(label->property("lineCount").toInt() > 1);
    const auto height = row->height();
    QVERIFY(subtitle->setProperty("text", QStringLiteral("Typ: Öffentliche Verkehrsmittel")));
    const auto translated = QStringLiteral("Gespeicherte OpenStreetMap-Änderungsentwürfe hochladen");
    QVERIFY(upload->setProperty("text", translated));
    QTRY_COMPARE(label->property("text").toString(), translated);
    QTRY_VERIFY(row->height() > height && subtitle->property("lineCount").toInt() > 1);
    QTRY_VERIFY(fits(subtitle, profile) && fits(label, row));
}

void ProfilesTest::profileHeaderLargeTextWithTouch()
{
    const QFont previousFont = QGuiApplication::font();
    const auto restoreFont = qScopeGuard([previousFont] { QGuiApplication::setFont(previousFont); });
    QFont enlarged = previousFont;
    QVERIFY(enlarged.pointSizeF() > 0);
    enlarged.setPointSizeF(enlarged.pointSizeF() * 1.5);
    QGuiApplication::setFont(enlarged);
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
    const auto configureButton = [content] { return sceneItem(content, QStringLiteral("drawerConfigureProfile")); };
    QTRY_VERIFY(configureButton() && configureButton()->isVisible());
    auto *configure = configureButton();
    auto *name = sceneItem(content, QStringLiteral("drawerProfileName"));
    auto *label = configure->property("contentItem").value<QQuickItem *>();
    QVERIFY(name && label);
    auto *icon = sceneItem(content, QStringLiteral("drawerProfileIcon"));
    auto *backing = sceneItem(content, QStringLiteral("drawerProfileIconBacking"));
    QVERIFY(icon && backing);
    QTRY_VERIFY(icon->isVisible() && backing->isVisible());
    QCOMPARE(icon->width(), 24.0);
    QCOMPARE(icon->height(), 24.0);
    QVERIFY(backing->width() > icon->width() && backing->height() > icon->height());
    QCOMPARE(backing->mapToScene(backing->boundingRect().center()),
             icon->mapToScene(icon->boundingRect().center()));
    QTRY_VERIFY(name->isVisible() && label->isVisible()
                && name->width() > 0 && name->height() > 0
                && label->width() > 0 && label->height() > 0
                && name->property("contentWidth").toReal() > 0 && label->property("contentWidth").toReal() > 0);
    const auto verifyFullTextFits = [](QQuickItem *item, const QString &expected) {
        QVERIFY(item->isVisible());
        QVERIFY(std::isfinite(item->width()) && std::isfinite(item->height()));
        QVERIFY(item->width() > 0 && item->height() > 0);
        const auto text = item->property("text");
        QVERIFY(text.isValid());
        QVERIFY(!expected.isEmpty());
        QCOMPARE(text.toString(), expected);
        QVERIFY(!expected.contains(QLatin1Char('\n')));
        const auto truncated = item->property("truncated");
        QVERIFY(truncated.isValid() && truncated.metaType().id() == QMetaType::Bool);
        QVERIFY(!truncated.toBool());
        const auto lines = item->property("lineCount");
        QVERIFY(lines.isValid());
        QCOMPARE(lines.toInt(), 1);
        const auto font = item->property("font");
        QVERIFY(font.isValid() && font.canConvert<QFont>());
        const auto left = item->property("leftPadding");
        const auto right = item->property("rightPadding");
        bool leftOk = false, rightOk = false;
        const qreal leftPadding = left.toReal(&leftOk);
        const qreal rightPadding = right.toReal(&rightOk);
        QVERIFY(leftOk && rightOk && leftPadding >= 0 && rightPadding >= 0);
        const qreal available = item->width() - leftPadding - rightPadding;
        QVERIFY(std::isfinite(available) && available > 0);
        bool contentOk = false;
        const qreal contentWidth = item->property("contentWidth").toReal(&contentOk);
        QVERIFY(contentOk && std::isfinite(contentWidth) && contentWidth > 0);
        QVERIFY(contentWidth <= available);
        const qreal textWidth = QFontMetricsF(font.value<QFont>()).horizontalAdvance(expected);
        QVERIFY(std::isfinite(textWidth) && textWidth > 0);
        QVERIFY(textWidth <= available);
    };
    verifyFullTextFits(name, drawer->property("title").toString());
    if (QTest::currentTestFailed())
        return;
    verifyFullTextFits(label, configure->property("text").toString());
    if (QTest::currentTestFailed())
        return;
    QVERIFY(QRect(QPoint(), window->size()).contains(sceneCenter(configure)));
    QVERIFY(CheckedTouch::tapControl(window, QTest::createTouchDevice(), configure));
    QTRY_VERIFY(!drawer->property("opened").toBool());
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("profilesPage"))
                && sceneItem(window->contentItem(), QStringLiteral("profilesPage"))->isVisible());
}

void ProfilesTest::persistsAccessibilitySpeechRate()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("speech-rate.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QCOMPARE(profiles.accessibilitySpeechRate(), 1.0);
    QVERIFY(!profiles.setAccessibilitySpeechRate(0.6));
    QVERIFY(!profiles.setAccessibilitySpeechRate(std::numeric_limits<double>::quiet_NaN()));
    QCOMPARE(profiles.accessibilitySpeechRate(), 1.0);
    QVERIFY(profiles.setAccessibilitySpeechRate(0.5));
    QCOMPARE(profiles.accessibilitySpeechRate(), 0.5);
    profiles.setActive(QStringLiteral("car"));
    QCOMPARE(profiles.accessibilitySpeechRate(), 1.0);
    QVERIFY(profiles.setAccessibilitySpeechRate(2.0));
    profiles.setActive(QStringLiteral("default"));
    QCOMPARE(profiles.accessibilitySpeechRate(), 0.5);
    ApplicationProfiles reopened(settings);
    QCOMPARE(reopened.accessibilitySpeechRate(), 0.5);
    reopened.setActive(QStringLiteral("car"));
    QCOMPARE(reopened.accessibilitySpeechRate(), 2.0);
    QCOMPARE(ApplicationProfiles::qtSpeechRate(0.5), -1.0);
    QCOMPARE(ApplicationProfiles::qtSpeechRate(0.75), std::log2(0.75));
    QCOMPARE(ApplicationProfiles::qtSpeechRate(1.0), 0.0);
    QCOMPARE(ApplicationProfiles::qtSpeechRate(1.25), std::log2(1.25));
    QCOMPARE(ApplicationProfiles::qtSpeechRate(1.5), std::log2(1.5));
    QCOMPARE(ApplicationProfiles::qtSpeechRate(2.0), 1.0);
    QCOMPARE(ApplicationProfiles::qtSpeechRate(9.0), 0.0);
    settings.setValue(QStringLiteral("profiles/car/accessibility/speechRate"), 9.0);
    QCOMPARE(reopened.accessibilitySpeechRate(), 1.0);
}

void ProfilesTest::changesAccessibilitySpeechRateWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("speech-rate.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadPhoneProfilesWindow(engine, profiles);
    QVERIFY(window);
    QVERIFY(triggerProfilesAction(window));
    const auto speechRate = [window] {
        return sceneItem(window->contentItem(), QStringLiteral("profileAccessibilitySpeechRate"));
    };
    QTRY_VERIFY(speechRate() && speechRate()->isVisible());
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed() && speechRate());
    revealControl(speechRate());
    auto *touch = QTest::createTouchDevice();
    QVERIFY(CheckedTouch::tapControl(window, touch, speechRate()));
    QTRY_VERIFY(profilePopupVisible(speechRate()));
    QTest::keyClick(window, Qt::Key_End);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(profiles.accessibilitySpeechRate(), 2.0);
    ApplicationProfiles reopened(settings);
    QCOMPARE(reopened.accessibilitySpeechRate(), 2.0);
}





namespace {
class NavigationMenuTouch
{
public:
    explicit NavigationMenuTouch(QQuickWindow *window)
        : window(window), menu(window->findChild<QObject *>(QStringLiteral("quickActionsMenu"))) {}

    void tap(QQuickItem *target) const
    {
        QVERIFY(target && target->isVisible() && target->window());
        auto *targetWindow = target->window();
        const auto point = sceneCenter(target);
        QTest::touchEvent(targetWindow, touch).press(0, point, targetWindow);
        QTest::touchEvent(targetWindow, touch).release(0, point, targetWindow);
    }

    void runAction(const QString &id) const
    {
        QVERIFY(menu);
        QTRY_VERIFY(menu && !menu->property("opened").toBool());
        // Guidance and profile changes can move the map controls during polish.
        QVERIFY(MapViewTestSupport::waitForFramePresentation(window));
        const auto button = [&] {
            return sceneItem(window->contentItem(), QStringLiteral("quickActionsButton"));
        };
        QTRY_VERIFY(button() && button()->isVisible() && button()->isEnabled()
                    && window->contentItem()->contains(sceneCenter(button())));
        tap(button());
        if (QTest::currentTestFailed())
            return;
        QTRY_VERIFY(menu && menu->property("opened").toBool());
        auto *content = menu->property("contentItem").value<QQuickItem *>();
        QVERIFY(content);
        const auto action = [&] { return sceneItem(content, QStringLiteral("quickActionRun-") + id); };
        QTRY_VERIFY(action() && action()->isVisible());
        auto *scrollView = sceneItem(window->contentItem(), QStringLiteral("quickActionsScroll"));
        QVERIFY(scrollView);
        auto *flickable = scrollView->property("contentItem").value<QQuickItem *>();
        QVERIFY(flickable);
        auto *scrollContent = flickable->property("contentItem").value<QQuickItem *>();
        QVERIFY(scrollContent);
        const auto origin = flickable->property("originY").toReal();
        const auto overflow = qMax(0.0, flickable->property("contentHeight").toReal() - flickable->height());
        const auto y = action()->mapToItem(scrollContent, QPointF(0, action()->height() / 2)).y();
        QVERIFY(flickable->setProperty("contentY", qBound(origin, y - flickable->height() / 2, origin + overflow)));
        QTRY_VERIFY(flickable->contains(flickable->mapFromScene(sceneCenter(action()))));
        QVERIFY(window->contentItem()->contains(sceneCenter(action())));
        tap(action());
    }

private:
    QQuickWindow *window;
    QPointer<QObject> menu;
    QPointingDevice *touch = QTest::createTouchDevice();
};
}

void ProfilesTest::pausesAndResumesNavigationWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("navigation-quick-actions.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("profiles/available"),
                      QStringList{RouteProvider::aircraftProfile, QStringLiteral("car")});
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings, &profiles);
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.development"), true));
    profiles.setActive(RouteProvider::aircraftProfile);
    profiles.setQuickActionsEnabled(true);
    QVERIFY(profiles.addQuickAction(QStringLiteral("location.simulation")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("navigationStartStop")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("navigationPauseResume")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("nav.destination.replace")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("nav.autozoom")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("nav.intermediate.add")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("nav.destination.remove")));
    profiles.setNavigationQuickActionManual(QStringLiteral("nav.destination.replace"), false);

    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                 {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("startupMaps"), QVariantList{QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    if (qEnvironmentVariableIsSet("OSMLIN_PORTRAIT_TOUCH"))
        window->showFullScreen();
    QVERIFY(window && QTest::qWaitForWindowActive(window));
    if (qEnvironmentVariableIsSet("OSMLIN_PORTRAIT_TOUCH")) {
        QTRY_COMPARE(window->visibility(), QWindow::FullScreen);
        QTRY_COMPARE(window->grabWindow().size(), QSize(720, 1280));
        QCOMPARE(window->devicePixelRatio(), 1.5);
    }
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_VERIFY(map->mapAvailable());
    waitForLayers(window);

    auto *planner = map->routePlanner();
    planner->setSettings(settings);
    planner->setProfile(RouteProvider::aircraftProfile);
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    planner->beginTo({0.02, 0}, fix);
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    const NavigationMenuTouch menu(window);
    const auto simulationPath = directory.filePath(QStringLiteral("quick-simulation.gpx"));
    QFile simulation(simulationPath);
    QVERIFY(simulation.open(QIODevice::WriteOnly));
    QVERIFY(simulation.write(R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"><time>2020-01-01T00:00:00Z</time></trkpt><trkpt lat="0.001" lon="0"><time>2020-01-01T00:01:00Z</time></trkpt></trkseg></trk></gpx>)") > 0);
    simulation.close();
    profiles.setGpxSimulationQuickAction({{QStringLiteral("selected"), true},
                                          {QStringLiteral("file"), simulationPath},
                                          {QStringLiteral("speedup"), 1.0},
                                          {QStringLiteral("cutoff"), 0}});
    menu.runAction(QStringLiteral("location.simulation"));
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(map->gpxSimulationActive());
    saveScreenshot(window, QStringLiteral("phone-quick-gpx-simulation.png"));
    menu.runAction(QStringLiteral("location.simulation"));
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(!map->gpxSimulationActive());
    QVERIFY(profiles.removeQuickAction(QStringLiteral("location.simulation")));

    // Selecting the map center immediately replaces the planned destination.
    map->showPlace({0.03, 0.01});
    QTRY_VERIFY(std::abs(map->center().x() - 0.03) < 0.001);
    const auto center = map->center();
    menu.runAction(QStringLiteral("nav.destination.replace"));
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(planner->nextTarget(), QGeoCoordinate(center.y(), center.x()));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    planner->beginTo({0.02, 0}, fix);
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);

    // A calculated route in planning mode can be started by Resume as on Android.
    menu.runAction(QStringLiteral("navigationPauseResume"));
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(planner->guiding());
    planner->updatePosition(fix);
    {
        const auto activeProfile = profiles.active();
        QVERIFY(activeProfile != QStringLiteral("car"));
        const auto activeAngle = profiles.angleUnit();
        const auto routeProfile = planner->profile();
        const auto routePoints = planner->points();
        QSignalSpy activeChanges(&profiles, &ApplicationProfiles::activeChanged);
        QSignalSpy unitChanges(&profiles, &ApplicationProfiles::unitsChanged);
        auto *settingsAction = window->findChild<QObject *>(QStringLiteral("settingsAction"));
        QVERIFY(settingsAction);
        QVERIFY(QMetaObject::invokeMethod(settingsAction, "trigger"));
        QQuickItem *editCar = nullptr;
        QTRY_VERIFY((editCar = sceneItem(window->contentItem(), QStringLiteral("settingsEditProfile-car"))));
        QVERIFY(QMetaObject::invokeMethod(editCar, "clicked"));
        QQuickItem *general = nullptr;
        QTRY_VERIFY((general = sceneItem(window->contentItem(), QStringLiteral("profileTargetGeneralEntry"))));
        QVERIFY(QMetaObject::invokeMethod(general, "clicked"));
        QQuickItem *angle = nullptr;
        QTRY_VERIFY((angle = sceneItem(window->contentItem(), QStringLiteral("profileTargetAngle"))));
        QVERIFY(QMetaObject::invokeMethod(angle, "clicked"));
        auto *sheet = window->findChild<QObject *>(QStringLiteral("profileDistanceSheet"));
        QVERIFY(sheet);
        QTRY_VERIFY(sheet->property("opened").toBool());
        auto *touch = QTest::createTouchDevice();
        auto *choice = sceneItem(window->contentItem(), QStringLiteral("profileAngleChoice-2"));
        QVERIFY(choice);
        QVERIFY(CheckedTouch::tapControl(window, touch, choice));
        QCOMPARE(sheet->property("selectedUnit").toInt(), int(UnitFormatter::Mils));
        auto *apply = sceneItem(window->contentItem(), QStringLiteral("applyProfileDistance"));
        QVERIFY(apply);
        QVERIFY(CheckedTouch::tapControl(window, touch, apply));
        QTRY_VERIFY(!sheet->property("visible").toBool());
        QCOMPARE(profiles.angleUnitForProfile(QStringLiteral("car")), int(UnitFormatter::Mils));
        QCOMPARE(profiles.active(), activeProfile);
        QVERIFY(profiles.active() != QStringLiteral("car"));
        QCOMPARE(profiles.angleUnit(), activeAngle);
        QCOMPARE(activeChanges.count(), 0);
        QCOMPARE(unitChanges.count(), 0);
        QVERIFY(planner->guiding());
        QCOMPARE(planner->profile(), routeProfile);
        QCOMPARE(planner->points(), routePoints);
        QVERIFY(QMetaObject::invokeMethod(sceneItem(window->contentItem(), QStringLiteral("profileTargetGeneral")), "closeRequested"));
        waitForLayers(window);
        QVERIFY(QMetaObject::invokeMethod(sceneItem(window->contentItem(), QStringLiteral("profileTargetHub")), "closeRequested"));
        waitForLayers(window);
        QVERIFY(QMetaObject::invokeMethod(sceneItem(window->contentItem(), QStringLiteral("settingsLandingPage")), "closeRequested"));
        waitForLayers(window);
    }
    planner->setAutoZoomScale(RoutePlanner::ZoomFarthest);
    menu.runAction(QStringLiteral("nav.autozoom"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(planner->autoZoomScale(), RoutePlanner::ZoomOff);
    menu.runAction(QStringLiteral("nav.autozoom"));
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(planner->autoZoomScale(), RoutePlanner::ZoomFarthest);
    map->showPlace({0.04, 0});
    QTRY_VERIFY(std::abs(map->center().x() - 0.04) < 0.001);
    const auto guidanceCenter = map->center();
    menu.runAction(QStringLiteral("nav.destination.replace"));
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(planner->guiding());
    QCOMPARE(planner->nextTarget(), QGeoCoordinate(guidanceCenter.y(), guidanceCenter.x()));
    map->showPlace({0.01, 0.01});
    QTRY_VERIFY(std::abs(map->center().x() - 0.01) < 0.001);
    const auto intermediate = map->center();
    menu.runAction(QStringLiteral("nav.intermediate.add"));
    if (QTest::currentTestFailed())
        return;
    auto *confirmPoint = sceneItem(window->contentItem(), QStringLiteral("navigationPointConfirm"));
    QTRY_VERIFY(confirmPoint && confirmPoint->isVisible());
    menu.tap(confirmPoint);
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(planner->guiding());
    QCOMPARE(planner->nextTarget(), QGeoCoordinate(intermediate.y(), intermediate.x()));
    menu.runAction(QStringLiteral("nav.destination.remove"));
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(planner->guiding());
    QCOMPARE(planner->nextTarget(), QGeoCoordinate(guidanceCenter.y(), guidanceCenter.x()));
    const auto points = planner->points();
    menu.runAction(QStringLiteral("navigationPauseResume"));
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(planner->guidancePaused());
    QVERIFY(!planner->guiding());
    QCOMPARE(planner->points(), points);
    const auto savedRoute = settings.value(QStringLiteral("navigation/activeRoute")).toMap();
    QVERIFY(savedRoute.value(QStringLiteral("paused")).toBool());
    QCOMPARE(savedRoute.value(QStringLiteral("profile")).toString(), RouteProvider::aircraftProfile);
    saveScreenshot(window, QStringLiteral("phone-navigation-paused.png"));

    profiles.setActive(QStringLiteral("car"));
    QVERIFY(planner->guidancePaused());
    QCOMPARE(planner->profile(), RouteProvider::aircraftProfile);

    RoutePlanner restored;
    restored.setSettings(settings);
    restored.restoreNavigation(nullptr, fix);
    QTRY_VERIFY(restored.guidancePaused());
    QVERIFY(!restored.guiding());
    QCOMPARE(restored.nextTarget(), QGeoCoordinate(guidanceCenter.y(), guidanceCenter.x()));

    profiles.setActive(RouteProvider::aircraftProfile);
    QTRY_VERIFY(profiles.quickActionsEnabled());
    QTRY_VERIFY(profiles.quickActions().contains(QStringLiteral("navigationPauseResume")));
    menu.runAction(QStringLiteral("navigationPauseResume"));
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(planner->guiding());
    QVERIFY(!planner->guidancePaused());
    QCOMPARE(planner->points(), points);
    profiles.setNavigationQuickActionConfirmStop(true);
    menu.runAction(QStringLiteral("navigationStartStop"));
    if (QTest::currentTestFailed())
        return;
    auto *dialog = window->findChild<QObject *>(QStringLiteral("stopNavigationQuickAction"));
    QTRY_VERIFY(dialog && dialog->property("opened").toBool());
    QVERIFY(planner->guiding());
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QVERIFY(planner->guiding());
    profiles.setNavigationQuickActionConfirmStop(false);
    menu.runAction(QStringLiteral("navigationStartStop"));
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(planner->state(), RoutePlanner::Idle);
    QVERIFY(!settings.contains(QStringLiteral("navigation/activeRoute")));

    auto document = std::make_shared<OsmAnd::GpxDocument>();
    auto track = std::make_shared<OsmAnd::GpxDocument::Track>();
    auto segment = std::make_shared<OsmAnd::GpxDocument::TrkSegment>();
    for (const QPointF point : {QPointF(0, 0), QPointF(0.01, 0), QPointF(0.02, 0)}) {
        auto entry = std::make_shared<OsmAnd::GpxDocument::WptPt>();
        entry->position = {point.y(), point.x()};
        segment->points.append(entry);
    }
    track->segments.append(segment);
    document->tracks.append(track);
    QVERIFY(planner->followTrack({document}, fix));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(planner->quickActionPoint({0.01, 0}, 3));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QCOMPARE(planner->stops().size(), 1);
    menu.runAction(QStringLiteral("nav.destination.remove"));
    if (QTest::currentTestFailed())
        return;
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(planner->stops().isEmpty());
    saveScreenshot(window, QStringLiteral("phone-follow-track-remove-next.png"));
}

static bool navigationMenuMatches(QObject *menu, const QString &resumeLabel,
                                  bool resumeEnabled, bool removeEnabled)
{
    auto *content = menu->property("contentItem").value<QQuickItem *>();
    if (!content)
        return false;
    const auto actionMatches = [content](const QString &key, const QString &label, bool enabled) {
        auto *action = sceneItem(content, QStringLiteral("quickActionRun-") + key);
        return action && action->isVisible()
            && action->property("text").toString() == label
            && action->isEnabled() == enabled;
    };
    return actionMatches(QStringLiteral("navigationPauseResume"), resumeLabel, resumeEnabled)
        && actionMatches(QStringLiteral("nav.resumepause"), resumeLabel, resumeEnabled)
        && actionMatches(QStringLiteral("navigationStartStop"), QStringLiteral("Start navigation"), true)
        && actionMatches(QStringLiteral("nav.destination.remove"),
                         QStringLiteral("Remove next destination"), removeEnabled);
}

static bool openNavigationMenu(QQuickWindow *window, QPointingDevice *touch, QObject *menu)
{
    if (menu->property("opened").toBool())
        return false;
    QQuickItem *button = nullptr;
    if (!QTest::qWaitFor([&] {
            button = sceneItem(window->contentItem(), QStringLiteral("quickActionsButton"));
            return controlInViewport(window, button);
        }))
        return false;
    if (!MapViewTestSupport::waitForFramePresentation(window))
        return false;
    button = sceneItem(window->contentItem(), QStringLiteral("quickActionsButton"));
    if (!controlInViewport(window, button))
        return false;
    return CheckedTouch::tapControl(window, touch, button);
}

void ProfilesTest::showsNavigationQuickActionLabelsAndEnabledState()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("navigation-menu.ini")), QSettings::IniFormat);
    settings.setValue(QStringLiteral("profiles/available"),
                      QStringList{RouteProvider::aircraftProfile, QStringLiteral("car")});
    ApplicationProfiles profiles(settings);
    const QByteArray gpx = "<gpx version=\"1.1\"><trk><trkseg>"
        "<trkpt lat=\"56\" lon=\"24\"/><trkpt lat=\"56\" lon=\"24.1\"/>"
        "</trkseg></trk></gpx>";
    const auto tracksDirectory = directory.filePath(QStringLiteral("tracks"));
    QVERIFY(QDir().mkpath(tracksDirectory));
    QVERIFY(MapDownloadFixtures::writeFile(QDir(tracksDirectory).filePath(QStringLiteral("sample.gpx")), gpx));
    Tracks tracks(tracksDirectory);
    BundledPlugins plugins(settings, &profiles);
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.development"), true));
    profiles.setActive(RouteProvider::aircraftProfile);
    profiles.setQuickActionsEnabled(true);
    QVERIFY(profiles.addQuickAction(QStringLiteral("navigationStartStop")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("navigationPauseResume")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("nav.resumepause")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("nav.destination.remove")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("favorites.showhide")));
    QVERIFY(profiles.addQuickAction(QStringLiteral("mapoverlay.showhide")));

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {
        {QStringLiteral("width"), 390},
        {QStringLiteral("height"), 720},
        {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
        {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
        {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
        {QStringLiteral("startupMaps"), QVariantList{testMap()}}
    });
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    waitForLayers(window);
    if (QTest::currentTestFailed())
        return;

    auto *catalog = window->findChild<QObject *>(QStringLiteral("quickActionCatalog"));
    QVERIFY(catalog);
    const auto callCatalogString = [catalog](const char *function, const QString &id) {
        QVariant result;
        const bool invoked = QMetaObject::invokeMethod(catalog, function, Q_RETURN_ARG(QVariant, result),
                                                       Q_ARG(QVariant, id));
        return invoked ? result.toString() : QString();
    };
    QCOMPARE(callCatalogString("canonicalize", QStringLiteral("navigationPauseResume")),
             QStringLiteral("nav.resumepause"));
    QCOMPARE(callCatalogString("name", QStringLiteral("not.a.quick.action")),
             QStringLiteral("not.a.quick.action"));

    auto *menu = window->findChild<QObject *>(QStringLiteral("quickActionsMenu"));
    QVERIFY(menu);
    const auto visibleActionText = [menu](const QString &id) {
        auto *content = menu->property("contentItem").value<QQuickItem *>();
        auto *action = content ? sceneItem(content, QStringLiteral("quickActionRun-") + id) : nullptr;
        return action && action->isVisible() ? action->property("text").toString() : QString();
    };
    auto *touch = QTest::createTouchDevice();

    auto *planner = map->routePlanner();
    QVERIFY(planner);
    planner->setSettings(settings);
    planner->setProfile(RouteProvider::aircraftProfile);
    QCOMPARE(planner->state(), RoutePlanner::Idle);
    QVERIFY(openNavigationMenu(window, touch, menu));
    QTRY_VERIFY(menu->property("opened").toBool());
    QTRY_VERIFY(navigationMenuMatches(menu, QStringLiteral("Resume navigation"), false, false));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menu->property("opened").toBool());

    planner->beginTo({0.02, 0}, QGeoPositionInfo(
        QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(openNavigationMenu(window, touch, menu));
    QTRY_VERIFY(menu->property("opened").toBool());
    QTRY_VERIFY(navigationMenuMatches(menu, QStringLiteral("Resume navigation"), true, true));

    QVERIFY(profiles.showFavorites());
    QTRY_COMPARE(visibleActionText(QStringLiteral("favorites.showhide")), QStringLiteral("Hide favorites"));
    profiles.setShowFavorites(false);
    QTRY_COMPARE(visibleActionText(QStringLiteral("favorites.showhide")), QStringLiteral("Show favorites"));

    map->setRasterOverlay(true);
    QTRY_COMPARE(visibleActionText(QStringLiteral("mapoverlay.showhide")), QStringLiteral("Hide map overlay"));
    map->setRasterOverlay(false);
    QTRY_COMPARE(visibleActionText(QStringLiteral("mapoverlay.showhide")), QStringLiteral("Show map overlay"));

    QCOMPARE(tracks.shownFiles(), QStringList{QStringLiteral("sample.gpx")});
    QCOMPARE(callCatalogString("runName", QStringLiteral("gpx.showhide")), QStringLiteral("Hide all tracks"));
    QVERIFY(tracks.setShownFiles({}));
    QCOMPARE(callCatalogString("runName", QStringLiteral("gpx.showhide")), QStringLiteral("Show all tracks"));
}

void ProfilesTest::persistsApplicationProfiles()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    {
        ApplicationProfiles profiles(settings);
        QCOMPARE(profiles.active(), QStringLiteral("default"));
        profiles.setActive(QStringLiteral("truck"));
        QCOMPARE(profiles.active(), QStringLiteral("default"));
        QVERIFY(profiles.setAvailable(QStringLiteral("truck"), true));
        profiles.setStartup(QStringLiteral("bicycle"));
        profiles.setActive(QStringLiteral("truck"));
        QVERIFY(!profiles.setAvailable(QStringLiteral("missing"), true));
        QVERIFY(!profiles.setAvailable(QStringLiteral("default"), false));
        QCOMPARE(profiles.active(), QStringLiteral("truck"));
        QCOMPARE(profiles.startup(), QStringLiteral("bicycle"));
    }
    {
        ApplicationProfiles profiles(settings);
        QCOMPARE(profiles.active(), QStringLiteral("bicycle"));
        auto available = settings.value(QStringLiteral("profiles/available")).toStringList();
        QCOMPARE(available.removeAll(QStringLiteral("truck")), 1);
        QCOMPARE(settings.value(QStringLiteral("profiles/lastUsed")).toString(), QStringLiteral("truck"));
        QVERIFY(profiles.setAvailable(QStringLiteral("truck"), false));
        QCOMPARE(profiles.active(), QStringLiteral("bicycle"));
        QCOMPARE(profiles.startup(), QStringLiteral("bicycle"));
        QCOMPARE(settings.value(QStringLiteral("profiles/available")).toStringList(), available);
        QCOMPARE(settings.value(QStringLiteral("profiles/lastUsed")).toString(), QStringLiteral("default"));
        QVERIFY(profiles.setAvailable(QStringLiteral("truck"), true));
        profiles.setActive(QStringLiteral("truck"));
        profiles.setRememberLast(true);
    }
    {
        ApplicationProfiles profiles(settings);
        QCOMPARE(profiles.active(), QStringLiteral("truck"));
        QVERIFY(profiles.setAvailable(QStringLiteral("truck"), false));
        QCOMPARE(profiles.active(), QStringLiteral("default"));
        QCOMPARE(profiles.startup(), QStringLiteral("bicycle"));
        profiles.setActive(QStringLiteral("bicycle"));
        QCOMPARE(profiles.active(), QStringLiteral("bicycle"));
        QCOMPARE(settings.value(QStringLiteral("profiles/default")).toString(), QStringLiteral("bicycle"));
        QCOMPARE(settings.value(QStringLiteral("profiles/lastUsed")).toString(), QStringLiteral("bicycle"));
        QVERIFY(profiles.setAvailable(QStringLiteral("bicycle"), false));
        QCOMPARE(profiles.active(), QStringLiteral("default"));
        QCOMPARE(profiles.startup(), QStringLiteral("default"));
        QCOMPARE(settings.value(QStringLiteral("profiles/default")).toString(), QStringLiteral("default"));
        QCOMPARE(settings.value(QStringLiteral("profiles/lastUsed")).toString(), QStringLiteral("default"));
    }
    ApplicationProfiles profiles(settings);
    QCOMPARE(profiles.active(), QStringLiteral("default"));
    QCOMPARE(profiles.startup(), QStringLiteral("default"));
}

void ProfilesTest::ordersDuplicateWidgetIdsInSavedLayout()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);

    const auto widgets = profiles.widgets();
    const auto landscape = profiles.widgetsForLayout(QStringLiteral("landscape"));
    const auto invalidLayout = profiles.widgetsForLayout(QStringLiteral("invalid"));
    const auto indexForId = [&widgets](const QString &id) {
        for (qsizetype i = 0; i < widgets.size(); ++i) {
            if (widgets.at(i).toMap().value(QStringLiteral("id")).toString() == id)
                return i;
        }
        return qsizetype(-1);
    };
    const auto averageIndex = indexForId(QStringLiteral("average_speed"));
    const auto maximumIndex = indexForId(QStringLiteral("max_speed"));
    const auto altitudeIndex = indexForId(QStringLiteral("altitude"));
    const auto bearingIndex = indexForId(QStringLiteral("trueBearing"));
    QVERIFY(averageIndex >= 0);
    QVERIFY(maximumIndex >= 0);
    QVERIFY(altitudeIndex >= 0);
    QVERIFY(bearingIndex >= 0);
    QCOMPARE(maximumIndex, averageIndex + 1);
    QCOMPARE(altitudeIndex, maximumIndex + 1);
    QCOMPARE(bearingIndex, altitudeIndex + 1);
    QVERIFY(widgets.at(averageIndex).toMap().contains(QStringLiteral("placement")));
    QVERIFY(widgets.at(maximumIndex).toMap().contains(QStringLiteral("placement")));
    QVERIFY(!widgets.at(altitudeIndex).toMap().contains(QStringLiteral("placement")));
    QVERIFY(widgets.at(bearingIndex).toMap().contains(QStringLiteral("placement")));

    auto expected = widgets;
    const auto average = expected.at(averageIndex);
    const auto maximum = expected.at(maximumIndex);
    const auto bearing = expected.at(bearingIndex);
    expected[averageIndex] = bearing;
    expected[maximumIndex] = average;
    expected[bearingIndex] = maximum;

    settings.setValue(QStringLiteral("widgets/default/panelOrder/portrait"),
                      QStringList{QStringLiteral("trueBearing"), QStringLiteral("future_widget"),
                                  QStringLiteral("trueBearing")});
    QCOMPARE(profiles.widgetsForLayout(QStringLiteral("portrait")), expected);
    QCOMPARE(profiles.widgetsForLayout(QStringLiteral("landscape")), landscape);
    QCOMPARE(profiles.widgetsForLayout(QStringLiteral("invalid")), invalidLayout);
}

void ProfilesTest::scrollsProfileWithPhasedWheel_data()
{
    QTest::addColumn<int>("width");
    QTest::addColumn<int>("angle");
    QTest::newRow("desktop") << 1100 << 12;
    QTest::newRow("mobile") << 390 << 12;
    QTest::newRow("mobile-pixel") << 390 << 0;
}

namespace {
struct ProfileWheel
{
    QQuickWindow *window;
    QPointingDevice &touchpad;
    int angle;
    const QPoint pos{window->width() / 2, window->height() * 3 / 4};
    ulong timestamp = 1000;

    void operator()(Qt::ScrollPhase phase, int pixels)
    {
        QWheelEvent event(pos, window->mapToGlobal(pos), QPoint(0, pixels), QPoint(0, pixels * angle),
                          Qt::NoButton, Qt::NoModifier, phase, false,
                          Qt::MouseEventSynthesizedBySystem, &touchpad);
        event.setTimestamp(timestamp += 16);
        QCoreApplication::sendEvent(window, &event);
    }
};
}

void ProfilesTest::scrollsProfileWithPhasedWheel()
{
    QFETCH(int, width);
    QFETCH(int, angle);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("units.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QPointingDevice touchpad(QStringLiteral("test touchpad"), 123, QInputDevice::DeviceType::TouchPad,
                             QPointingDevice::PointerType::Finger,
                             QInputDevice::Capability::Position | QInputDevice::Capability::Scroll, 2, 0);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), width}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    QVERIFY(triggerProfilesAction(window));
    const auto row = [window, width] {
        return sceneItem(window->contentItem(), width == 390 ? QStringLiteral("profileDistanceUnitMobile") : QStringLiteral("profileDistanceUnit"));
    };
    QTRY_VERIFY(row() && row()->isVisible());
    QVERIFY(layersReady(window));
    QVERIFY(!window->grabWindow().isNull());
    ProfileWheel wheel{window, touchpad, angle};
    const auto *distanceRow = row();
    QVERIFY(distanceRow && distanceRow->isVisible());
    QPointer<QQuickItem> scroll = distanceRow->parentItem();
    while (scroll && !scroll->property("contentY").isValid())
        scroll = scroll->parentItem();
    QVERIFY(scroll);
    const auto before = scroll->property("contentY").toReal();
    QTest::qWait(80);
    QVERIFY(scroll);
    QCOMPARE(scroll->property("contentY").toReal(), before);
    wheel(Qt::ScrollBegin, 0);
    for (int step = 0; step < 5; ++step) {
        wheel(Qt::ScrollUpdate, -15);
        QTest::qWait(16);
        if (width == 390)
            QCOMPARE(scroll->property("contentY").toReal(), before + 15 * (step + 1));
    }
    QTRY_VERIFY(scroll && scroll->property("contentY").toReal() >= before + 10);
    wheel(Qt::ScrollEnd, 0);
    if (width == 390) {
        QTest::qWait(80);
        QCOMPARE(scroll->property("contentY").toReal(), before + 75);
        wheel(Qt::ScrollBegin, 0);
        wheel(Qt::ScrollUpdate, 15);
        QCOMPARE(scroll->property("contentY").toReal(), before + 60);
        wheel(Qt::ScrollEnd, 0);

        auto *helper = window->findChild<TouchpadScroll *>();
        QVERIFY(helper && helper->isEnabled());
        QCOMPARE(helper->view(), scroll.data());
        auto *drawer = window->findChild<QObject *>(QStringLiteral("mainDrawer"));
        QVERIFY(drawer && QMetaObject::invokeMethod(drawer, "open"));
        QTRY_VERIFY(drawer->property("opened").toBool());
        QVERIFY(!helper->isEnabled());
        wheel(Qt::ScrollBegin, 0);
        wheel(Qt::ScrollUpdate, -15);
        wheel(Qt::ScrollEnd, 0);
        QTest::qWait(80);
        QCOMPARE(scroll->property("contentY").toReal(), before + 60);
        QVERIFY(QMetaObject::invokeMethod(drawer, "close"));
        if (drawer->property("visible").toBool())
            QVERIFY(!helper->isEnabled());
        QTRY_VERIFY(!drawer->property("visible").toBool());
        QTRY_VERIFY(helper->isEnabled());
        wheel(Qt::ScrollBegin, 0);
        wheel(Qt::ScrollUpdate, -15);
        wheel(Qt::ScrollMomentum, -5);
        wheel(Qt::ScrollEnd, 0);
        QTRY_COMPARE(scroll->property("contentY").toReal(), before + 80);

        auto *sheet = window->findChild<QObject *>(QStringLiteral("profileDistanceSheet"));
        QVERIFY(sheet && QMetaObject::invokeMethod(sheet, "open"));
        QTRY_VERIFY(sheet->property("opened").toBool());
        const auto behind = scroll->property("contentY").toReal();
        wheel(Qt::ScrollBegin, 0);
        wheel(Qt::ScrollUpdate, -15);
        wheel(Qt::ScrollEnd, 0);
        QTest::qWait(80);
        QCOMPARE(scroll->property("contentY").toReal(), behind);
    }
}
