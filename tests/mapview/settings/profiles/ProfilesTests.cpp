#include <OsmAndCore/GpxDocument.h>

#include "ProfilesTest.h"
#include "mapview/settings/ProfilesTestSupport.h"
#include "mapview/MainWindow.h"
#include "desktop/TouchpadScroll.h"
#include "mapview/TestSupport.h"
#include "mapview/CheckedTouch.h"
#include "map/MapView.h"
#include "settings/ApplicationProfiles.h"
#include "places/Favorites.h"
#include "plugins/BundledPlugins.h"
#include "search/SearchHistory.h"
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
    auto *touch = QTest::createTouchDevice();
    const auto tap = [touch](QQuickItem *target) {
        QVERIFY(target && target->isVisible() && target->window());
        auto *targetWindow = target->window();
        const auto point = sceneCenter(target);
        QTest::touchEvent(targetWindow, touch).press(0, point, targetWindow);
        QTest::touchEvent(targetWindow, touch).release(0, point, targetWindow);
    };
    auto *menu = window->findChild<QObject *>(QStringLiteral("quickActionsMenu"));
    QVERIFY(menu);
    const auto runAction = [&](const QString &id) {
        QTRY_VERIFY(!menu->property("opened").toBool());
        // Guidance and profile changes can move the map controls during polish.
        QSignalSpy frame(window, &QQuickWindow::frameSwapped);
        window->update();
        QTRY_VERIFY(!frame.isEmpty());
        const auto button = [&] {
            return sceneItem(window->contentItem(), QStringLiteral("quickActionsButton"));
        };
        QTRY_VERIFY(button() && button()->isVisible() && button()->isEnabled()
                    && window->contentItem()->contains(sceneCenter(button())));
        tap(button());
        QTRY_VERIFY(menu->property("opened").toBool());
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
    };
    const auto simulationPath = directory.filePath(QStringLiteral("quick-simulation.gpx"));
    QFile simulation(simulationPath);
    QVERIFY(simulation.open(QIODevice::WriteOnly));
    QVERIFY(simulation.write(R"(<gpx version="1.1" creator="test" xmlns="http://www.topografix.com/GPX/1/1"><trk><trkseg><trkpt lat="0" lon="0"><time>2020-01-01T00:00:00Z</time></trkpt><trkpt lat="0.001" lon="0"><time>2020-01-01T00:01:00Z</time></trkpt></trkseg></trk></gpx>)") > 0);
    simulation.close();
    profiles.setGpxSimulationQuickAction({{QStringLiteral("selected"), true},
                                          {QStringLiteral("file"), simulationPath},
                                          {QStringLiteral("speedup"), 1.0},
                                          {QStringLiteral("cutoff"), 0}});
    runAction(QStringLiteral("location.simulation"));
    QTRY_VERIFY(map->gpxSimulationActive());
    saveScreenshot(window, QStringLiteral("phone-quick-gpx-simulation.png"));
    runAction(QStringLiteral("location.simulation"));
    QTRY_VERIFY(!map->gpxSimulationActive());
    QVERIFY(profiles.removeQuickAction(QStringLiteral("location.simulation")));

    // Selecting the map center immediately replaces the planned destination.
    map->showPlace({0.03, 0.01});
    QTRY_VERIFY(std::abs(map->center().x() - 0.03) < 0.001);
    const auto center = map->center();
    runAction(QStringLiteral("nav.destination.replace"));
    QTRY_COMPARE(planner->nextTarget(), QGeoCoordinate(center.y(), center.x()));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    planner->beginTo({0.02, 0}, fix);
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);

    // A calculated route in planning mode can be started by Resume as on Android.
    runAction(QStringLiteral("navigationPauseResume"));
    QTRY_VERIFY(planner->guiding());
    planner->updatePosition(fix);
    planner->setAutoZoomScale(RoutePlanner::ZoomFarthest);
    runAction(QStringLiteral("nav.autozoom"));
    QCOMPARE(planner->autoZoomScale(), RoutePlanner::ZoomOff);
    runAction(QStringLiteral("nav.autozoom"));
    QCOMPARE(planner->autoZoomScale(), RoutePlanner::ZoomFarthest);
    map->showPlace({0.04, 0});
    QTRY_VERIFY(std::abs(map->center().x() - 0.04) < 0.001);
    const auto guidanceCenter = map->center();
    runAction(QStringLiteral("nav.destination.replace"));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(planner->guiding());
    QCOMPARE(planner->nextTarget(), QGeoCoordinate(guidanceCenter.y(), guidanceCenter.x()));
    map->showPlace({0.01, 0.01});
    QTRY_VERIFY(std::abs(map->center().x() - 0.01) < 0.001);
    const auto intermediate = map->center();
    runAction(QStringLiteral("nav.intermediate.add"));
    auto *confirmPoint = sceneItem(window->contentItem(), QStringLiteral("navigationPointConfirm"));
    QTRY_VERIFY(confirmPoint && confirmPoint->isVisible());
    tap(confirmPoint);
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(planner->guiding());
    QCOMPARE(planner->nextTarget(), QGeoCoordinate(intermediate.y(), intermediate.x()));
    runAction(QStringLiteral("nav.destination.remove"));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(planner->guiding());
    QCOMPARE(planner->nextTarget(), QGeoCoordinate(guidanceCenter.y(), guidanceCenter.x()));
    const auto points = planner->points();
    runAction(QStringLiteral("navigationPauseResume"));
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
    runAction(QStringLiteral("navigationPauseResume"));
    QTRY_VERIFY(planner->guiding());
    QVERIFY(!planner->guidancePaused());
    QCOMPARE(planner->points(), points);
    profiles.setNavigationQuickActionConfirmStop(true);
    runAction(QStringLiteral("navigationStartStop"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("stopNavigationQuickAction"));
    QTRY_VERIFY(dialog && dialog->property("opened").toBool());
    QVERIFY(planner->guiding());
    QVERIFY(QMetaObject::invokeMethod(dialog, "reject"));
    QTRY_VERIFY(!dialog->property("opened").toBool());
    QVERIFY(planner->guiding());
    profiles.setNavigationQuickActionConfirmStop(false);
    runAction(QStringLiteral("navigationStartStop"));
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
    runAction(QStringLiteral("nav.destination.remove"));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(planner->stops().isEmpty());
    saveScreenshot(window, QStringLiteral("phone-follow-track-remove-next.png"));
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
    const auto navigationMenuMatches = [menu](const QString &resumeLabel, bool resumeEnabled,
                                               bool removeEnabled) {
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
    };
    const auto openMenu = [window, touch, menu] {
        if (menu->property("opened").toBool())
            return false;
        QQuickItem *button = nullptr;
        if (!QTest::qWaitFor([&] {
                button = sceneItem(window->contentItem(), QStringLiteral("quickActionsButton"));
                return controlInViewport(window, button);
            }))
            return false;
        QSignalSpy frame(window, &QQuickWindow::frameSwapped);
        window->update();
        if (!QTest::qWaitFor([&frame] { return !frame.isEmpty(); }))
            return false;
        button = sceneItem(window->contentItem(), QStringLiteral("quickActionsButton"));
        if (!controlInViewport(window, button))
            return false;
        return CheckedTouch::tapControl(window, touch, button);
    };

    auto *planner = map->routePlanner();
    QVERIFY(planner);
    planner->setSettings(settings);
    planner->setProfile(RouteProvider::aircraftProfile);
    QCOMPARE(planner->state(), RoutePlanner::Idle);
    QVERIFY(openMenu());
    QTRY_VERIFY(menu->property("opened").toBool());
    QTRY_VERIFY(navigationMenuMatches(QStringLiteral("Resume navigation"), false, false));
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!menu->property("opened").toBool());

    planner->beginTo({0.02, 0}, QGeoPositionInfo(
        QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc()));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(openMenu());
    QTRY_VERIFY(menu->property("opened").toBool());
    QTRY_VERIFY(navigationMenuMatches(QStringLiteral("Resume navigation"), true, true));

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
    const QPoint pos(window->width() / 2, window->height() * 3 / 4);
    ulong timestamp = 1000;
    const auto wheel = [&](Qt::ScrollPhase phase, int pixels) {
        QWheelEvent event(pos, window->mapToGlobal(pos), QPoint(0, pixels), QPoint(0, pixels * angle),
                          Qt::NoButton, Qt::NoModifier, phase, false,
                          Qt::MouseEventSynthesizedBySystem, &touchpad);
        event.setTimestamp(timestamp += 16);
        QCoreApplication::sendEvent(window, &event);
    };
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



void ProfilesTest::opensDashboardAndMyPlacesWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings, &profiles);
    auto options = profiles.dashboardOptions();
    QCOMPARE(options.value(QStringLiteral("historyRows")).toInt(), 5);
    QVERIFY(options.value(QStringLiteral("favorites")).toBool());
    auto invalidOptions = options;
    invalidOptions.insert(QStringLiteral("historyRows"), 11);
    invalidOptions.insert(QStringLiteral("favorites"), false);
    QVERIFY(!profiles.setDashboardOptions(invalidOptions));
    QCOMPARE(profiles.dashboardOptions(), options);
    options.insert(QStringLiteral("historyRows"), 2);
    options.insert(QStringLiteral("favorites"), false);
    QVERIFY(profiles.setDashboardOptions(options));
    ApplicationProfiles reopened(settings);
    QCOMPARE(reopened.dashboardOptions(), options);
    options.insert(QStringLiteral("historyRows"), 5);
    options.insert(QStringLiteral("favorites"), true);
    QVERIFY(profiles.setDashboardOptions(options));
    profiles.setMyPlacesTab(1);
    profiles.setMyPlacesTab(-1);
    QCOMPARE(profiles.myPlacesTab(), 1);
    Favorites favorites(directory.filePath(QStringLiteral("favorites.gpx")));
    const QPointF location(24.159547, 56.92607);
    QVERIFY(favorites.add(QStringLiteral("Farther"), {}, QPointF(25, 57)));
    QVERIFY(favorites.add(QStringLiteral("Nearby"), {}, location));
    QCOMPARE(favorites.nearby(location, 1).first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("Nearby"));
    QVERIFY(favorites.nearby(location, 0).isEmpty());
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    SearchHistory history(directory.filePath(QStringLiteral("history.json")));
    QVERIFY(history.record(QStringLiteral("Riga"), QStringLiteral("Latvia"), location));

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                           {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                           {QStringLiteral("favorites"), QVariant::fromValue(&favorites)},
                                           {QStringLiteral("tracks"), QVariant::fromValue(&tracks)},
                                           {QStringLiteral("searchHistory"), QVariant::fromValue(&history)}});
    QVERIFY(window);
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *touch = QTest::createTouchDevice();
    const auto tap = [](QQuickWindow *target, QPointingDevice *device, QQuickItem *control) {
        return controlInViewport(target, control) && control->window() == target
            && control->contains(control->mapFromScene(sceneCenter(control)))
            && CheckedTouch::tapControl(target, device, control);
    };
    QVERIFY(QMetaObject::invokeMethod(window, "launchShortcut",
                                     Q_ARG(QVariant, QVariant(QStringLiteral("my_places")))));
    QTRY_VERIFY(item("tracksPage") && item("tracksPage")->isVisible());
    QVERIFY(profileLayersReady(window));
    window->grabWindow();
    QVERIFY(tap(window, touch, item("myPlacesFavoritesTab")));
    QTRY_COMPARE(profiles.myPlacesTab(), 0);
    QTRY_VERIFY(item("favoriteEntry") && item("favoriteEntry")->isVisible());
    saveScreenshot(window, QStringLiteral("phone-my-places.png"));
    QVERIFY(QMetaObject::invokeMethod(item("myPlacesPage"), "closeRequested"));
    QVERIFY(profileLayersReady(window));
    auto *dashboard = window->findChild<QObject *>(QStringLiteral("dashboardAction"));
    QVERIFY(dashboard && QMetaObject::invokeMethod(dashboard, "trigger"));
    QTRY_VERIFY(item("dashboardHistoryEntry") && item("dashboardHistoryEntry")->isVisible());
    for (const auto &[name, expected] : {
             std::pair{"dashboardAllHistory", "Show all history"},
             std::pair{"dashboardAllFavorites", "Show all favorites"}}) {
        auto *control = item(name);
        QVERIFY(control);
        auto *accessible = QAccessible::queryAccessibleInterface(control);
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name), QString::fromLatin1(expected));
    }
    QVERIFY(profileLayersReady(window));
    QTRY_VERIFY(item("useDashboard") && item("useDashboard")->isVisible());
    QVERIFY(tap(window, touch, item("useDashboard")));
    QTRY_COMPARE(profiles.dashboardEntry(), QStringLiteral("dashboard"));
    QTRY_VERIFY(!item("useDashboard") || !item("useDashboard")->isVisible());
    QCOMPARE(reopened.dashboardEntry(), QStringLiteral("dashboard"));
    QVERIFY(QMetaObject::invokeMethod(item("dashboardPage"), "closeRequested"));
    QVERIFY(profileLayersReady(window));
    QVERIFY(QMetaObject::invokeMethod(dashboard, "trigger"));
    QTRY_VERIFY(item("dashboardPage") && item("dashboardPage")->isVisible());
    QVERIFY(profileLayersReady(window));
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    planner->setProfile(RouteProvider::aircraftProfile);
    const QPointF stop(24.165, 56.928);
    const QPointF destination(24.17, 56.93);
    QVERIFY(planner->beginThrough({location, stop, destination}));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QTRY_VERIFY(item("dashboardDestination") && item("dashboardDestination")->isVisible());
    auto *destinationDirections = item("dashboardDestinationDirections");
    QVERIFY(destinationDirections);
    auto *directionsAccessible = QAccessible::queryAccessibleInterface(destinationDirections);
    QVERIFY(directionsAccessible);
    QCOMPARE(directionsAccessible->text(QAccessible::Name),
             QStringLiteral("Directions to Destination"));
    auto *collapsedActions = item("dashboardWaypointActions-1");
    QVERIFY(collapsedActions && collapsedActions->isVisible());
    auto *collapsedAccessible = QAccessible::queryAccessibleInterface(collapsedActions);
    QVERIFY(collapsedAccessible);
    QCOMPARE(collapsedAccessible->text(QAccessible::Name), QStringLiteral("Remove Destination"));
    QVERIFY(!item("dashboardWaypoint-0"));
    QVERIFY(tap(window, touch, item("dashboardShowWaypoints")));
    QTRY_VERIFY(item("dashboardWaypoint-0") && item("dashboardWaypoint-0")->isVisible());
    QTRY_VERIFY(sceneCenter(item("dashboardWaypoint-0")).y()
                < sceneCenter(item("dashboardDestination")).y());
    QVERIFY(tap(window, touch, item("dashboardWaypoint-0")));
    QTRY_COMPARE(item("placeName")->property("text").toString(), QStringLiteral("Stop 1"));
    QVERIFY(QMetaObject::invokeMethod(dashboard, "trigger"));
    QTRY_VERIFY(item("dashboardEditWaypoints") && item("dashboardEditWaypoints")->isVisible());
    QVERIFY(profileLayersReady(window));
    QVERIFY(tap(window, touch, item("dashboardEditWaypoints")));
    QTRY_VERIFY(item("routeStopsPage") && item("routeStopsPage")->isVisible());
    QCOMPARE(planner->stops(), QList<QPointF>{stop});
    auto *closeStops = item("routeStopsPage")->findChild<QObject *>(QStringLiteral("closeRouteStops"));
    QVERIFY(closeStops && QMetaObject::invokeMethod(closeStops, "trigger"));
    QVERIFY(profileLayersReady(window));
    QTRY_VERIFY(!item("routeStopsPage") || !item("routeStopsPage")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(dashboard, "trigger"));
    QVERIFY(profileLayersReady(window));
    QTRY_VERIFY(item("dashboardShowWaypoints") && item("dashboardShowWaypoints")->isVisible());
    if (!item("dashboardWaypoint-0") || !item("dashboardWaypoint-0")->isVisible())
        QVERIFY(tap(window, touch, item("dashboardShowWaypoints")));
    QTRY_VERIFY(item("dashboardWaypoint-0") && item("dashboardWaypoint-0")->isVisible());
    QTRY_VERIFY(item("dashboardWaypointActions-1") && item("dashboardWaypointActions-1")->isVisible());
    auto *waypointAccessible = QAccessible::queryAccessibleInterface(item("dashboardWaypointActions-1"));
    QVERIFY(waypointAccessible);
    QCOMPARE(waypointAccessible->text(QAccessible::Name), QStringLiteral("Actions for Destination"));
    QVERIFY(tap(window, touch, item("dashboardWaypointActions-1")));
    QTRY_VERIFY(item("dashboardVisitBefore-1") && item("dashboardVisitBefore-1")->isVisible());
    QVERIFY(tap(window, touch, item("dashboardVisitBefore-1")));
    QTRY_COMPARE(planner->stops(), QList<QPointF>{destination});
    QTRY_COMPARE(planner->accessibilityDestination(), QGeoCoordinate(stop.y(), stop.x()));
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    QVERIFY(tap(window, touch, item("dashboardWaypointActions-1")));
    QTRY_VERIFY(item("dashboardRemoveWaypoint-1") && item("dashboardRemoveWaypoint-1")->isVisible());
    QVERIFY(tap(window, touch, item("dashboardRemoveWaypoint-1")));
    auto *removal = window->findChild<QObject *>(QStringLiteral("dashboardWaypointRemoval"));
    QVERIFY(removal);
    QTRY_VERIFY(removal->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(removal, "reject"));
    QTRY_VERIFY(!removal->property("visible").toBool());
    QCOMPARE(planner->accessibilityDestination(), QGeoCoordinate(stop.y(), stop.x()));
    QVERIFY(tap(window, touch, item("dashboardWaypointActions-1")));
    QTRY_VERIFY(item("dashboardRemoveWaypoint-1") && item("dashboardRemoveWaypoint-1")->isVisible());
    QVERIFY(tap(window, touch, item("dashboardRemoveWaypoint-1")));
    QTRY_VERIFY(removal->property("opened").toBool());
    QVERIFY(QMetaObject::invokeMethod(removal, "accept"));
    QTRY_VERIFY(!removal->property("visible").toBool());
    QTRY_COMPARE(planner->accessibilityDestination(), QGeoCoordinate(destination.y(), destination.x()));
    QVERIFY(planner->stops().isEmpty());
    QTRY_COMPARE(planner->state(), RoutePlanner::Ready);
    planner->startGuidance();
    QVERIFY(planner->guiding());
    QTRY_VERIFY(item("dashboardGuidance") && item("dashboardGuidance")->isVisible()
                && item("dashboardGuidance")->property("text").toString() == QStringLiteral("Pause"));
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(tap(window, touch, item("dashboardGuidance")));
    QTRY_VERIFY(planner->guidancePaused());
    QVERIFY(tap(window, touch, item("dashboardGuidance")));
    QTRY_VERIFY(planner->guiding() && !planner->guidancePaused());
    planner->clear();
    auto *optionsDialog = item("dashboardPage")->findChild<QObject *>(QStringLiteral("dashboardOptions"));
    QVERIFY(optionsDialog);
    QVERIFY(QMetaObject::invokeMethod(item("dashboardConfigure"), "clicked"));
    QTRY_VERIFY(optionsDialog->property("opened").toBool());
    item("dashboardHistoryEnabled")->setProperty("checked", false);
    QVERIFY(QMetaObject::invokeMethod(optionsDialog, "reject"));
    QTRY_VERIFY(!optionsDialog->property("visible").toBool());
    QVERIFY(profiles.dashboardOptions().value(QStringLiteral("history")).toBool());
    QVERIFY(QMetaObject::invokeMethod(item("dashboardConfigure"), "clicked"));
    QTRY_VERIFY(optionsDialog->property("opened").toBool());
    item("dashboardHistoryEnabled")->setProperty("checked", false);
    QVERIFY(QMetaObject::invokeMethod(optionsDialog, "accept"));
    QTRY_VERIFY(!item("dashboardHistory")->isVisible());
    QVERIFY(!profiles.dashboardOptions().value(QStringLiteral("history")).toBool());
    options.insert(QStringLiteral("history"), true);
    QVERIFY(profiles.setDashboardOptions(options));
    QTRY_VERIFY(item("dashboardHistoryEntry")->isVisible());
    QVERIFY(tap(window, touch, item("dashboardAllHistory")));
    QTRY_VERIFY(item("searchHistoryTab") && item("searchHistoryTab")->property("checked").toBool());
    QTRY_VERIFY(item("searchHistoryEntry") && item("searchHistoryEntry")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(dashboard, "trigger"));
    QTRY_VERIFY(item("dashboardHistoryEntry") && item("dashboardHistoryEntry")->isVisible());
    QVERIFY(profileLayersReady(window));
    saveScreenshot(window, QStringLiteral("phone-dashboard.png"));
    QVERIFY(tap(window, touch, item("dashboardHistoryEntry")));
    QTRY_COMPARE(item("placeName")->property("text").toString(), QStringLiteral("Riga"));

    for (const auto *key : {"route", "waypoints", "history", "favorites"})
        options.insert(QString::fromLatin1(key), false);
    QVERIFY(profiles.setDashboardOptions(options));
    QVERIFY(QMetaObject::invokeMethod(dashboard, "trigger"));
    QTRY_VERIFY(item("dashboardPlugin-osmand.aistracker"));
    QVERIFY(profileLayersReady(window));
    auto *dashboardPage = item("dashboardPage");
    QCOMPARE(dashboardPage->property("featuredPlugins").toList().size(), 5);
    QVERIFY(!item("dashboardPlugin-skimaps.plugin"));
    auto *recording = item("dashboardPlugin-osmand.monitoring");
    QVERIFY(recording && recording->isVisible());
    QCOMPARE(recording->property("text").toString(), QStringLiteral("Trip recording · Enabled"));
    QVERIFY(!window->grabWindow().isNull());
    QVERIFY(tap(window, touch, recording));
    QTRY_VERIFY(item("pluginsPage") && item("pluginsPage")->isVisible());

    QQmlApplicationEngine restarted;
    const auto previousStart = QDateTime::fromString(QStringLiteral("2026-12-03T08:30:00Z"), Qt::ISODate);
    auto *restartedWindow = loadMainWindow(restarted, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                                       {QStringLiteral("profiles"), QVariant::fromValue(&reopened)},
                                                       {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                                       {QStringLiteral("previousRunStarted"), previousStart},
                                                       {QStringLiteral("searchHistory"), QVariant::fromValue(&history)}});
    QVERIFY(restartedWindow);
    auto *restartedTouch = QTest::createTouchDevice();
    const auto restartedItem = [restartedWindow](const char *name) {
        return sceneItem(restartedWindow->contentItem(), QString::fromLatin1(name));
    };
    QTRY_VERIFY(restartedItem("dashboardPage"));
    QVERIFY(profileLayersReady(restartedWindow));
    QTRY_VERIFY(restartedItem("dashboardRunDiagnostics") && restartedItem("dashboardRunDiagnostics")->isVisible());
    QVERIFY(tap(restartedWindow, restartedTouch, restartedItem("dashboardRunDiagnostics")));
    auto *diagnostics = restartedWindow->findChild<QObject *>(QStringLiteral("dashboardRunDiagnosticsDialog"));
    QVERIFY(diagnostics);
    QTRY_VERIFY(diagnostics->property("opened").toBool());
    const auto started = QLocale().toString(previousStart.toLocalTime(), QLocale::ShortFormat);
    QTRY_VERIFY(restartedItem("dashboardRunDiagnosticsText"));
    QVERIFY(restartedItem("dashboardRunDiagnosticsText")->property("text").toString().contains(started));
    QVERIFY(QMetaObject::invokeMethod(diagnostics, "close"));
    QTRY_VERIFY(!diagnostics->property("visible").toBool());
    QVERIFY(tap(restartedWindow, restartedTouch, restartedItem("dismissDashboardRunNotice")));
    QTRY_VERIFY(!restartedItem("dashboardRunDiagnostics") || !restartedItem("dashboardRunDiagnostics")->isVisible());

    QSettings menuSettings(directory.filePath(QStringLiteral("menu.ini")), QSettings::IniFormat);
    ApplicationProfiles menuProfiles(menuSettings);
    QQmlApplicationEngine menuEngine;
    auto *menuWindow = loadPhoneProfilesWindow(menuEngine, menuProfiles);
    QVERIFY(menuWindow);
    auto *menuTouch = QTest::createTouchDevice();
    auto *menuDashboard = menuWindow->findChild<QObject *>(QStringLiteral("dashboardAction"));
    QVERIFY(menuDashboard && QMetaObject::invokeMethod(menuDashboard, "trigger"));
    QVERIFY(profileLayersReady(menuWindow));
    QQuickItem *useMenu = nullptr;
    QTRY_VERIFY((useMenu = sceneItem(menuWindow->contentItem(), QStringLiteral("useMainMenu")))
                && useMenu->isVisible());
    QVERIFY(tap(menuWindow, menuTouch, useMenu));
    QTRY_COMPARE(menuProfiles.dashboardEntry(), QStringLiteral("menu"));
    QTRY_VERIFY(!sceneItem(menuWindow->contentItem(), QStringLiteral("dashboardPage")));
    ApplicationProfiles reopenedMenu(menuSettings);
    QCOMPARE(reopenedMenu.dashboardEntry(), QStringLiteral("menu"));
}
