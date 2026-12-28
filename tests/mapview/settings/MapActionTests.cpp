#include "MapActionTest.h"
#include "mapview/CheckedTouch.h"
#include "routing/RoutePlanner.h"
#include "fixtures/MapDownloadFixtures.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "map/MapSession.h"
#include "plugins/BundledPlugins.h"
#include "map/MapView.h"
#include "map/OnlineRasterSources.h"
#include "settings/ApplicationProfiles.h"

#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQmlProperty>
#include <QMetaMethod>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace MapViewTestSupport;

void PointClearObserver::actionChanged()
{
    if (!window->property("navigationPointAction").toString().isEmpty())
        return;
    map->showPlace(target);
    reached = QTest::qWaitFor([this] { return (map->center() - target).manhattanLength() < 0.00001; });
}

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
        window = loadMainWindow(engine, properties);
        QVERIFY(window);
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

    bool tapQuickActionWithTouch(const char *name, const char *labelName = nullptr,
                                 const QString &expectedLabel = {}) const
    {
        if (!QTest::qWaitFor([this] { return touchTargetReady(item("quickActionsButton")); }))
            return false;
        tap(item("quickActionsButton"));

        if (!QTest::qWaitFor([this, name] { return touchTargetReady(item(name)); }))
            return false;
        auto *action = item(name);
        if (labelName && !QTest::qWaitFor([this, labelName, &expectedLabel] {
                auto *labelItem = item(labelName);
                return labelItem && labelItem->isVisible()
                    && labelItem->property("text").toString() == expectedLabel;
            }))
            return false;

        QSignalSpy clicked(action, SIGNAL(clicked()));
        if (!clicked.isValid())
            return false;
        tap(action);
        return clicked.count() == 1;
    }

    void openQuickActions() const
    {
        auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
        QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
        QTRY_VERIFY(item("profilesPage") && item("profilesPage")->isVisible());
        QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "configureQuickActionsRequested"));
        QTRY_VERIFY(item("quickActionsPage") && item("quickActionsPage")->isVisible());
        waitForLayers(window);
    }

    bool touchTargetReady(QQuickItem *target) const
    {
        if (target && target->window() != window)
            return false;
        QPointF center;
        if (!CheckedTouch::centerVisibleThroughClips(target, center))
            return false;
        if (!QRectF(QPointF(), QSizeF(window->size())).contains(center))
            return false;
        return true;
    }

    void tapChooserChoice(QQuickItem *choice, QQuickItem *popupItem) const
    {
        QVERIFY(choice && choice->isVisible() && choice->isEnabled());
        QVERIFY(popupItem);
        QTRY_COMPARE(choice->width(), popupItem->width());
        QTRY_VERIFY(QRect(QPoint(0, 0), window->size()).contains(sceneCenter(choice)));
        QTRY_VERIFY(popupItem->contains(popupItem->mapFromScene(sceneCenter(choice))));
        QSignalSpy clicked(choice, SIGNAL(clicked()));
        QVERIFY(clicked.isValid());
        tap(choice);
        QCOMPARE(clicked.count(), 1);
    }

    bool selectComboValue(QQuickItem *combo, const QString &value, QString *error)
    {
        if (!combo) {
            *error = QStringLiteral("ComboBox control was not found");
            return false;
        }
        revealControl(combo);
        if (!QTest::qWaitFor([this, combo] { return touchTargetReady(combo); })) {
            *error = QStringLiteral("ComboBox '%1' did not become touchable").arg(combo->objectName());
            return false;
        }
        QQmlExpression expression(engine.rootContext(), combo,
                                  QStringLiteral("indexOfValue('%1')").arg(value));
        bool ok = false;
        const int index = expression.evaluate().toInt(&ok);
        if (expression.hasError() || !ok || index < 0) {
            *error = QStringLiteral("ComboBox has no value '%1': %2").arg(value, expression.error().toString());
            return false;
        }
        tap(combo);
        auto *popup = combo->property("popup").value<QObject *>();
        if (!popup || !QTest::qWaitFor([popup] { return popup->property("visible").toBool(); })) {
            *error = QStringLiteral("ComboBox popup did not open for '%1'").arg(value);
            return false;
        }
        auto *list = qobject_cast<QQuickItem *>(popup->property("contentItem").value<QObject *>());
        if (!list) {
            *error = QStringLiteral("ComboBox popup has no list content");
            return false;
        }
        auto *context = QQmlEngine::contextForObject(list);
        if (!context) {
            *error = QStringLiteral("ComboBox popup list has no QML context");
            return false;
        }
        QQmlExpression positionExpression(context, list,
                                          QStringLiteral("positionViewAtIndex(%1, 2)").arg(index));
        positionExpression.evaluate();
        if (positionExpression.hasError()) {
            *error = QStringLiteral("ComboBox popup list could not reveal '%1'").arg(value);
            return false;
        }
        QQuickItem *choice = nullptr;
        if (!QTest::qWaitFor([&] {
                QQmlExpression choiceExpression(context, list,
                                               QStringLiteral("itemAtIndex(%1)").arg(index));
                const auto result = choiceExpression.evaluate();
                if (choiceExpression.hasError())
                    return false;
                choice = qobject_cast<QQuickItem *>(result.value<QObject *>());
                return touchTargetReady(choice);
            })) {
            *error = QStringLiteral("ComboBox popup row '%1' did not become touchable").arg(value);
            return false;
        }
        tap(choice);
        if (!QTest::qWaitFor([popup] { return !popup->property("visible").toBool(); })) {
            *error = QStringLiteral("ComboBox popup did not close after selecting '%1'").arg(value);
            return false;
        }
        return true;
    }

    bool tapControl(const char *name, QString *error)
    {
        auto *control = item(name);
        if (control)
            revealControl(control);
        if (!QTest::qWaitFor([this, control] { return touchTargetReady(control); })) {
            *error = QStringLiteral("Control '%1' did not become touchable").arg(QString::fromLatin1(name));
            return false;
        }
        tap(control);
        return true;
    }

    bool incrementSpinBox(const char *name, QString *error)
    {
        auto *spinBox = item(name);
        if (!spinBox) {
            *error = QStringLiteral("SpinBox '%1' was not found").arg(QString::fromLatin1(name));
            return false;
        }
        revealControl(spinBox);
        auto *up = qobject_cast<QQuickItem *>(
            QQmlProperty(spinBox, QStringLiteral("up.indicator")).read().value<QObject *>());
        if (!QTest::qWaitFor([this, up] { return touchTargetReady(up); })) {
            *error = QStringLiteral("SpinBox '%1' increment control did not become touchable")
                         .arg(QString::fromLatin1(name));
            return false;
        }
        tap(up);
        return true;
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
    QSignalSpy rasterLayersChanged(map, SIGNAL(rasterLayersChanged()));
    QVERIFY(rasterLayersChanged.isValid());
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
    // An explicit choice bypasses the chooser and applies the requested layer.
    QVERIFY(QMetaObject::invokeMethod(window, "runQuickAction",
        Q_ARG(QVariant, QStringLiteral("mapoverlay.change")), Q_ARG(QVariant, false),
        Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QStringLiteral("none"))));
    QVERIFY(!chooser->property("visible").toBool());
    QVERIFY(!map->rasterOverlay());
    QVERIFY(map->rasterUnderlay());
    map->setRasterOverlay(true);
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
    const auto verifyDeniedShowHide = [&](bool overlay, bool underlay, const QString &source) {
        rasterLayersChanged.clear();
        for (const auto &action : {QStringLiteral("mapoverlay.showhide"), QStringLiteral("mapunderlay.showhide")}) {
            QVERIFY(QMetaObject::invokeMethod(window, "runQuickAction",
                Q_ARG(QVariant, action), Q_ARG(QVariant, false), Q_ARG(QVariant, QVariant()),
                Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QVariant())));
            QCOMPARE(map->rasterOverlay(), overlay);
            QCOMPARE(map->rasterUnderlay(), underlay);
            QCOMPARE(map->onlineRasterSource(MapView::OverlayRaster), source);
            QCOMPARE(map->onlineRasterSource(MapView::UnderlayRaster), source);
            QVERIFY(rasterLayersChanged.isEmpty());
        }
    };

    verifyDeniedShowHide(true, true, QStringLiteral("Survey"));
    if (QTest::currentTestFailed())
        return;

    map->setRasterOverlay(false);
    map->setRasterUnderlay(false);
    QVERIFY(map->setOnlineRasterSource(MapView::OverlayRaster, &sources, QString()));
    QVERIFY(map->setOnlineRasterSource(MapView::UnderlayRaster, &sources, QString()));
    map->setRasterLayersEnabled(true);
    QVERIFY(map->rasterLayersEnabled());
    QVERIFY(map->onlineRasterSource(MapView::OverlayRaster).isEmpty());
    QVERIFY(map->onlineRasterSource(MapView::UnderlayRaster).isEmpty());
    QVERIFY(map->localOverlayTitle().isEmpty());
    QVERIFY(map->localUnderlayTitle().isEmpty());
    verifyDeniedShowHide(false, false, QString());
}

void MapActionTest::firstIntermediateActionCreatesMissingDestination()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    profiles.setQuickActionsEnabled(true);
    QVERIFY(profiles.addQuickAction(QStringLiteral("navAddFirstIntermediate")));
    profiles.setNavigationQuickActionManual(QStringLiteral("nav.intermediate.add"), false);
    QVERIFY(!profiles.navigationQuickActionManual(QStringLiteral("nav.intermediate.add")));
    QVERIFY(profiles.navigationQuickActionManual(QStringLiteral("navAddFirstIntermediate")));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                           {QStringLiteral("startupMaps"), QVariantList{testMap()}}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_VERIFY(map->mapAvailable());
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    auto *planner = map->routePlanner();
    QCOMPARE(planner->state(), RoutePlanner::Idle);
    QVERIFY(!planner->hasDestination());
    const QPointF originalCenter = map->center();
    QVERIFY(CheckedTouch::tapControl(window, touch, item("quickActionsButton")));
    const auto action = [&] { return item("quickActionRun-navAddFirstIntermediate"); };
    QTRY_VERIFY(action() && action()->isVisible() && action()->isEnabled());
    const auto originalState = planner->state();
    const auto originalHasDestination = planner->hasDestination();
    const auto originalStops = planner->stops();
    QVERIFY(CheckedTouch::tapControl(window, touch, action()));
    auto *confirm = item("navigationPointConfirm");
    QTRY_VERIFY(confirm && confirm->isVisible() && confirm->isEnabled());
    QCOMPARE(window->property("navigationPointAction").toString(), QStringLiteral("navAddFirstIntermediate"));
    QVERIFY(!planner->hasDestination());
    QCOMPARE(planner->state(), RoutePlanner::Idle);
    auto *cancel = item("navigationPointCancel");
    QTRY_VERIFY(cancel && cancel->isVisible() && cancel->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, cancel));
    QTRY_VERIFY(!cancel->isVisible());
    QCOMPARE(window->property("navigationPointAction").toString(), QString());
    QCOMPARE(planner->state(), originalState);
    QCOMPARE(planner->hasDestination(), originalHasDestination);
    QCOMPARE(planner->stops(), originalStops);

    QVERIFY(CheckedTouch::tapControl(window, touch, item("quickActionsButton")));
    QTRY_VERIFY(action() && action()->isVisible() && action()->isEnabled());
    QVERIFY(CheckedTouch::tapControl(window, touch, action()));
    QTRY_VERIFY(confirm && confirm->isVisible() && confirm->isEnabled());
    QCOMPARE(window->property("navigationPointAction").toString(), QStringLiteral("navAddFirstIntermediate"));
    QVERIFY(!planner->hasDestination());
    QCOMPARE(planner->state(), RoutePlanner::Idle);

    const QPointF target(0.03, 0.01);
    map->showPlace(target);
    QTRY_VERIFY((map->center() - target).manhattanLength() < 0.00001);
    const QPointF confirmationCenter = map->center();
    QVERIFY(confirmationCenter != originalCenter);
    QVERIFY(CheckedTouch::tapControl(window, touch, confirm));

    QTRY_VERIFY(planner->hasDestination());
    QCOMPARE(planner->accessibilityDestination(), QGeoCoordinate(confirmationCenter.y(), confirmationCenter.x()));
    QVERIFY(planner->stops().isEmpty());
}

void MapActionTest::programmaticPointSelectionReadsCenterAfterClear()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                           {QStringLiteral("startupMaps"), QVariantList{testMap()}}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    QTRY_VERIFY(map->mapAvailable());
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    PointClearObserver observer;
    observer.window = window;
    observer.map = map;
    observer.target = QPointF(0.03, 0.01);
    const QPointF initialCenter = map->center();
    QVERIFY(qAbs(initialCenter.x() - observer.target.x()) >= 0.00001
            || qAbs(initialCenter.y() - observer.target.y()) >= 0.00001);
    QVERIFY(window->setProperty("navigationPointAction", QStringLiteral("navAddFirstIntermediate")));
    const int signalIndex = window->metaObject()->indexOfSignal("navigationPointActionChanged()");
    QVERIFY(signalIndex >= 0);
    const int slotIndex = observer.metaObject()->indexOfSlot("actionChanged()");
    QVERIFY(slotIndex >= 0);
    QVERIFY(QObject::connect(window, window->metaObject()->method(signalIndex),
                             &observer, observer.metaObject()->method(slotIndex)));
    QVERIFY(QMetaObject::invokeMethod(window, "applyNavigationPoint"));
    QVERIFY(observer.reached);
    QCOMPARE(window->property("navigationPointAction").toString(), QString());
    QTRY_VERIFY(map->routePlanner()->hasDestination());
    const auto destination = map->routePlanner()->accessibilityDestination();
    QVERIFY(qAbs(destination.latitude() - 0.01) < 0.00001);
    QVERIFY(qAbs(destination.longitude() - 0.03) < 0.00001);
}

void MapActionTest::transitNavigationConfirmationAvailability()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setAvailable(RouteProvider::transitProfile, true));
    profiles.setActive(RouteProvider::transitProfile);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    QCOMPARE(planner->profile(), RouteProvider::transitProfile);
    QVERIFY(planner->publicTransport());
    QVERIFY(!planner->followingTrack());
    QCOMPARE(planner->state(), RoutePlanner::Idle);
    QVERIFY(!planner->hasDestination());
    QVERIFY(planner->transitLegs().isEmpty());

    auto *confirm = sceneItem(window->contentItem(), QStringLiteral("navigationPointConfirm"));
    QVERIFY(confirm);
    const QList<QPair<QString, bool>> actions{
        {QStringLiteral("navDirectionsFrom"), true},
        {QStringLiteral("nav.directions"), true},
        {QStringLiteral("navReplaceDestination"), true},
        {QStringLiteral("nav.destination.replace"), true},
        {QStringLiteral("navAddDestination"), false},
        {QStringLiteral("nav.destination.add"), false},
        {QStringLiteral("navAddFirstIntermediate"), false},
        {QStringLiteral("nav.intermediate.add"), false},
    };
    for (const auto &[action, enabled] : actions) {
        QVERIFY2(window->setProperty("navigationPointAction", action),
                 qPrintable(QStringLiteral("could not set navigationPointAction to %1").arg(action)));
        QTRY_VERIFY2(confirm->isVisible(), qPrintable(QStringLiteral("%1 did not show confirmation").arg(action)));
        QCOMPARE(confirm->window(), window);
        QTRY_VERIFY2(QRect(QPoint(0, 0), window->size()).contains(sceneCenter(confirm)), qPrintable(action));
        QTRY_VERIFY2(confirm->isEnabled() == enabled,
                     qPrintable(QStringLiteral("%1 had unexpected confirmation enabled state").arg(action)));

        QVERIFY(window->setProperty("navigationPointAction", QString()));
        QTRY_VERIFY2(!confirm->isVisible(), qPrintable(QStringLiteral("%1 left stale confirmation state").arg(action)));
    }
    QCOMPARE(planner->state(), RoutePlanner::Idle);
    QVERIFY(!planner->hasDestination());
    QVERIFY(planner->transitLegs().isEmpty());
}

void MapActionTest::cyclesAvailableProfilesWithQuickActions()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath("settings.ini"), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QVERIFY(profiles.setAvailable(QStringLiteral("car"), false));
    QVERIFY(profiles.setAvailable(QStringLiteral("bicycle"), false));
    QVERIFY(profiles.setAvailable(QStringLiteral("public_transport"), false));
    const auto custom = profiles.createProfile(QStringLiteral("pedestrian"), QStringLiteral("Custom walking"));
    QCOMPARE(custom, QStringLiteral("pedestrian_1"));

    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}});
    QVERIFY(window);
    QCOMPARE(profiles.active(), QStringLiteral("default"));

    const auto run = [window](const QString &action) {
        return QMetaObject::invokeMethod(window, "runQuickAction",
            Q_ARG(QVariant, action), Q_ARG(QVariant, false), Q_ARG(QVariant, QVariant()),
            Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QVariant()));
    };
    QVERIFY(run(QStringLiteral("change.profile.next")));
    QTRY_COMPARE(profiles.active(), QStringLiteral("pedestrian"));
    QVERIFY(run(QStringLiteral("change.profile.next")));
    QTRY_COMPARE(profiles.active(), QStringLiteral("pedestrian_1"));
    QVERIFY(run(QStringLiteral("change.profile.next")));
    QTRY_COMPARE(profiles.active(), QStringLiteral("default"));
    QVERIFY(run(QStringLiteral("change.profile.previous")));
    QTRY_COMPARE(profiles.active(), QStringLiteral("pedestrian_1"));
    QVERIFY(run(QStringLiteral("change.profile.previous")));
    QTRY_COMPARE(profiles.active(), QStringLiteral("pedestrian"));
}

void MapActionTest::mapLayerQuickActionsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapActionFixture ui(directory);
    ui.setup();
    if (QTest::currentTestFailed())
        return;
    QVERIFY(ui.profiles.addQuickAction("mapoverlay.showhide"));
    QVERIFY(ui.profiles.addQuickAction("mapunderlay.showhide"));
    const auto visibleLabel = [&](const char *name) {
        auto *action = ui.item(name);
        return action && action->isVisible() ? action->property("text").toString() : QString();
    };
    const auto checkToggle = [&](bool overlay) {
        const auto *name = overlay ? "quickActionRun-mapoverlay.showhide" : "quickActionRun-mapunderlay.showhide";
        const auto role = overlay ? MapView::OverlayRaster : MapView::UnderlayRaster;
        const auto key = overlay ? QStringLiteral("map/onlineOverlaySource") : QStringLiteral("map/onlineUnderlaySource");
        for (bool enabled : {false, true}) {
            QVERIFY(ui.tapQuickActionWithTouch(name));
            QTRY_COMPARE(ui.map->rasterOverlay(), overlay && enabled);
            QTRY_COMPARE(ui.map->rasterUnderlay(), !overlay && enabled);
            QCOMPARE(ui.map->onlineRasterSource(role), QStringLiteral("Survey"));
            QCOMPARE(ui.settings.value(key).toString(), QStringLiteral("Survey"));
        }
    };
    QTRY_VERIFY(ui.item("quickActionsButton") && ui.item("quickActionsButton")->isVisible());
    ui.tap(ui.item("quickActionsButton"));
    QTRY_VERIFY(ui.item("quickActionRun-mapoverlay.change") && ui.item("quickActionRun-mapoverlay.change")->isVisible());
    QTRY_COMPARE(visibleLabel("quickActionRun-mapoverlay.showhide"), QStringLiteral("Show map overlay"));
    ui.tap(ui.item("quickActionRun-mapoverlay.change"));
    QTRY_VERIFY(ui.map->rasterOverlay());
    QCOMPARE(ui.map->onlineRasterSource(MapView::OverlayRaster), QStringLiteral("Survey"));
    QCOMPARE(ui.settings.value(QStringLiteral("map/onlineOverlaySource")).toString(), QStringLiteral("Survey"));
    checkToggle(true);
    QVERIFY(!QTest::currentTestFailed());
    saveScreenshot(ui.window, QStringLiteral("phone-quick-map-overlay.png"));
    ui.tap(ui.item("quickActionsButton"));
    QTRY_VERIFY(ui.item("quickActionRun-mapoverlay.change") && ui.item("quickActionRun-mapoverlay.change")->isVisible());
    QTRY_COMPARE(visibleLabel("quickActionRun-mapoverlay.showhide"), QStringLiteral("Hide map overlay"));
    ui.tap(ui.item("quickActionRun-mapoverlay.change"));
    QTRY_VERIFY(!ui.map->rasterOverlay());
    ui.tap(ui.item("quickActionsButton"));
    QTRY_VERIFY(ui.item("quickActionRun-mapsource.change") && ui.item("quickActionRun-mapsource.change")->isVisible());
    QTRY_COMPARE(visibleLabel("quickActionRun-mapoverlay.showhide"), QStringLiteral("Show map overlay"));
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

    QVERIFY(ui.profiles.addQuickAction("mapunderlay.change"));
    ui.profiles.setMapQuickActionChoices("mapunderlay.change", {"online:Survey", "none"});
    ui.profiles.setMapQuickActionShowsDialog("mapunderlay.change", true);
    QVERIFY(!ui.map->rasterUnderlay());
    auto *chooser = ui.window->findChild<QObject *>(QStringLiteral("mapQuickActionChooser"));
    QVERIFY(chooser);
    auto *popupItem = qobject_cast<QQuickItem *>(chooser->property("contentItem").value<QObject *>());
    QVERIFY(popupItem);
    const auto runUnderlay = [&](const QString &expectedLabel) {
        return ui.tapQuickActionWithTouch("quickActionRun-mapunderlay.change",
                                          "quickActionRun-mapunderlay.showhide", expectedLabel);
    };
    for (const auto &choice : {QStringLiteral("online:Survey"), QStringLiteral("none")}) {
        QVERIFY(runUnderlay(choice == QStringLiteral("online:Survey")
                                ? QStringLiteral("Show map underlay") : QStringLiteral("Hide map underlay")));
        QVERIFY(!QTest::currentTestFailed());
        QTRY_VERIFY(chooser->property("opened").toBool());
        const auto choiceName = QStringLiteral("mapQuickActionChoose-") + choice;
        QTRY_VERIFY(ui.item(qPrintable(choiceName)) && ui.item(qPrintable(choiceName))->isVisible());
        ui.tapChooserChoice(ui.item(qPrintable(choiceName)), popupItem);
        QVERIFY(!QTest::currentTestFailed());
        QTRY_VERIFY(!chooser->property("visible").toBool());
        QTRY_COMPARE(ui.map->rasterUnderlay(), choice == QStringLiteral("online:Survey"));
        QCOMPARE(ui.map->onlineRasterSource(MapView::UnderlayRaster), QStringLiteral("Survey"));
        QCOMPARE(ui.settings.value(QStringLiteral("map/onlineUnderlaySource")).toString(), QStringLiteral("Survey"));
        QCOMPARE(ui.map->mapSource(), MapView::OnlineRaster);
        QCOMPARE(ui.map->onlineRasterSource(MapView::BaseRaster), QStringLiteral("Survey"));
        QVERIFY(!ui.map->rasterOverlay());
        QCOMPARE(ui.map->onlineRasterSource(MapView::OverlayRaster), QStringLiteral("Survey"));
        if (choice == QStringLiteral("online:Survey")) {
            checkToggle(false);
            QVERIFY(!QTest::currentTestFailed());
        }
    }
    ui.settings.sync();
    QCOMPARE(ui.settings.status(), QSettings::NoError);
    const auto copiedSettings = directory.filePath("underlay-reopened.ini");
    QVERIFY(QFile::copy(directory.filePath("quick-layer.ini"), copiedSettings));
    QSettings reopened(copiedSettings, QSettings::IniFormat);
    QCOMPARE(reopened.value(QStringLiteral("map/onlineUnderlaySource")).toString(), QStringLiteral("Survey"));

    // With no explicit "none" choice, the second tap still switches the layer off.
    ui.profiles.setMapQuickActionChoices("mapunderlay.change", {"online:Survey"});
    ui.profiles.setMapQuickActionShowsDialog("mapunderlay.change", false);
    QCOMPARE(ui.profiles.mapQuickActionChoices("mapunderlay.change"), QStringList{"online:Survey"});
    for (bool enabled : {true, false}) {
        QVERIFY(runUnderlay(enabled ? QStringLiteral("Show map underlay") : QStringLiteral("Hide map underlay")));
        QVERIFY(!QTest::currentTestFailed());
        QTRY_COMPARE(ui.map->rasterUnderlay(), enabled);
        QVERIFY(!chooser->property("visible").toBool());
        QCOMPARE(ui.map->onlineRasterSource(MapView::UnderlayRaster), QStringLiteral("Survey"));
        QCOMPARE(ui.settings.value(QStringLiteral("map/onlineUnderlaySource")).toString(), QStringLiteral("Survey"));
    }
}

void MapActionTest::rejectsUnavailableStylesWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapActionFixture ui(directory);
    ui.setup();
    if (QTest::currentTestFailed())
        return;
    ui.profiles.setMapQuickActionShowsDialog("mapstyle.change", true);
    auto *chooser = ui.window->findChild<QObject *>(QStringLiteral("mapQuickActionChooser"));
    QVERIFY(chooser);
    QSignalSpy chooserVisibilityChanged(chooser, SIGNAL(visibleChanged()));
    QVERIFY(chooserVisibilityChanged.isValid());
    const QStringList unavailableStyles{"removed-custom-style", "nautical"};
    ui.profiles.setMapQuickActionChoices("mapstyle.change", unavailableStyles);
    QVERIFY(ui.tapQuickActionWithTouch("quickActionRun-mapstyle.change"));
    QCOMPARE(chooserVisibilityChanged.count(), 0);
    QVERIFY(!chooser->property("visible").toBool());
    QCOMPARE(ui.map->mapStyle(), QStringLiteral("default"));
    QCOMPARE(ui.profiles.mapQuickActionChoices("mapstyle.change"), unavailableStyles);
}

void MapActionTest::mapStyleQuickActionsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapActionFixture ui(directory);
    ui.setup();
    if (QTest::currentTestFailed())
        return;
    const auto runStyleAction = [&] {
        return ui.tapQuickActionWithTouch("quickActionRun-mapstyle.change");
    };
    QVERIFY(runStyleAction());
    QTRY_COMPARE(ui.map->mapStyle(), QStringLiteral("topo"));
    ui.profiles.setMapQuickActionShowsDialog("mapstyle.change", true);
    QVERIFY(runStyleAction());
    QTRY_VERIFY(ui.item("mapQuickActionChoose-default") && ui.item("mapQuickActionChoose-default")->isVisible());
    auto *chooser = ui.window->findChild<QObject *>(QStringLiteral("mapQuickActionChooser"));
    QVERIFY(chooser);
    QTRY_VERIFY(chooser->property("opened").toBool());
    auto *defaultChoice = ui.item("mapQuickActionChoose-default");
    auto *popupItem = qobject_cast<QQuickItem *>(chooser->property("contentItem").value<QObject *>());
    QVERIFY(popupItem);
    // Cancel leaves the style unchanged and does not prevent reopening.
    QVERIFY(QMetaObject::invokeMethod(chooser, "reject"));
    QTRY_VERIFY(!chooser->property("visible").toBool());
    QCOMPARE(ui.map->mapStyle(), QStringLiteral("topo"));
    QVERIFY(runStyleAction());
    QTRY_VERIFY(chooser->property("opened").toBool());
    QTRY_VERIFY(ui.item("mapQuickActionChoose-default") && ui.item("mapQuickActionChoose-default")->isVisible());
    defaultChoice = ui.item("mapQuickActionChoose-default");
    QTRY_VERIFY(QRect(QPoint(0, 0), ui.window->size()).contains(sceneCenter(defaultChoice)));
    QTRY_VERIFY(popupItem->contains(popupItem->mapFromScene(sceneCenter(defaultChoice))));
    const auto tapChoice = [&](QQuickItem *choice) { ui.tapChooserChoice(choice, popupItem); };
    tapChoice(defaultChoice);
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(!chooser->property("visible").toBool());
    QTRY_VERIFY2_WITH_TIMEOUT(ui.map->mapStyle() == QStringLiteral("default"), qPrintable(ui.map->mapStyleError()), 5000);
    // Cycling skips a disabled plugin style while retaining the configured choice.
    ui.profiles.setMapQuickActionShowsDialog("mapstyle.change", false);
    const QStringList cycleStyles{"nautical", "topo"};
    ui.profiles.setMapQuickActionChoices("mapstyle.change", cycleStyles);
    QVERIFY(runStyleAction());
    QTRY_COMPARE(ui.map->mapStyle(), QStringLiteral("topo"));
    QCOMPARE(ui.profiles.mapQuickActionChoices("mapstyle.change"), cycleStyles);
    QVERIFY(ui.map->setMapAppearance(QStringLiteral("default"), ui.map->mapMagnifier(), ui.map->mapTextScale()));
    ui.profiles.setMapQuickActionShowsDialog("mapstyle.change", true);

    QSignalSpy chooserVisibilityChanged(chooser, SIGNAL(visibleChanged()));
    QVERIFY(chooserVisibilityChanged.isValid());
    const QStringList savedStyles{"removed-custom-style", "nautical", "topo"};
    ui.profiles.setMapQuickActionChoices("mapstyle.change", savedStyles);
    QVERIFY(runStyleAction());
    QTRY_VERIFY(chooserVisibilityChanged.count() > 0);
    QTRY_VERIFY(chooser->property("opened").toBool());
    QVERIFY(!ui.item("mapQuickActionChoose-removed-custom-style"));
    QVERIFY(!ui.item("mapQuickActionChoose-nautical"));
    QTRY_VERIFY(ui.item("mapQuickActionChoose-topo") && ui.item("mapQuickActionChoose-topo")->isVisible());
    saveScreenshot(ui.window, QStringLiteral("phone-quick-style-nautical-disabled.png"));
    tapChoice(ui.item("mapQuickActionChoose-topo"));
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(!chooser->property("visible").toBool());
    QTRY_COMPARE(ui.map->mapStyle(), QStringLiteral("topo"));

    ui.profiles.setMapQuickActionShowsDialog("mapstyle.change", false);
    QVERIFY(ui.plugins.setEnabled(QStringLiteral("nauticalPlugin.plugin"), true));
    QVERIFY(runStyleAction());
    QTRY_COMPARE(ui.map->mapStyle(), QStringLiteral("nautical"));
    ui.profiles.setMapQuickActionShowsDialog("mapstyle.change", true);
    QVERIFY(runStyleAction());
    QTRY_VERIFY(chooser->property("opened").toBool());
    QTRY_VERIFY(ui.item("mapQuickActionChoose-nautical") && ui.item("mapQuickActionChoose-nautical")->isVisible());
    QTRY_VERIFY(ui.item("mapQuickActionChoose-topo") && ui.item("mapQuickActionChoose-topo")->isVisible());
    saveScreenshot(ui.window, QStringLiteral("phone-quick-style-nautical-enabled.png"));
    tapChoice(ui.item("mapQuickActionChoose-nautical"));
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(!chooser->property("visible").toBool());

    // The chosen value can outlive the menu snapshot when a plugin is disabled.
    QVERIFY(ui.plugins.setEnabled(QStringLiteral("nauticalPlugin.plugin"), false));
    QVERIFY(ui.map->setMapAppearance(QStringLiteral("topo"), ui.map->mapMagnifier(), ui.map->mapTextScale()));
    QVERIFY(QMetaObject::invokeMethod(ui.window, "runQuickAction",
        Q_ARG(QVariant, QStringLiteral("mapstyle.change")), Q_ARG(QVariant, false),
        Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QStringLiteral("nautical"))));
    QCOMPARE(ui.map->mapStyle(), QStringLiteral("topo"));
    ui.profiles.setMapQuickActionShowsDialog("mapstyle.change", false);
    QVERIFY(runStyleAction());
    QTRY_COMPARE(ui.map->mapStyle(), QStringLiteral("topo"));
    QCOMPARE(ui.profiles.mapQuickActionChoices("mapstyle.change"), savedStyles);
    ui.settings.sync();
    QCOMPARE(ui.settings.status(), QSettings::NoError);
    const auto copiedSettings = directory.filePath("quick-layer-reopened.ini");
    QVERIFY(QFile::copy(directory.filePath("quick-layer.ini"), copiedSettings));
    QSettings reopenedStyles(copiedSettings, QSettings::IniFormat);
    ApplicationProfiles restoredStyles(reopenedStyles);
    QCOMPARE(restoredStyles.mapQuickActionChoices("mapstyle.change"), savedStyles);
    // Unlike Nautical, a saved Skimap remains eligible after its plugin is disabled.
    const QStringList skiStyles{"nautical", "skimap", "topo"};
    QVERIFY(ui.plugins.setEnabled(QStringLiteral("skimaps.plugin"), true));
    ui.profiles.setMapQuickActionChoices("mapstyle.change", skiStyles);
    QVERIFY(ui.plugins.setEnabled(QStringLiteral("skimaps.plugin"), false));
    ui.profiles.setMapQuickActionShowsDialog("mapstyle.change", true);
    QVERIFY(runStyleAction());
    QTRY_VERIFY(chooser->property("opened").toBool());
    QVERIFY(!ui.item("mapQuickActionChoose-nautical"));
    QTRY_VERIFY(ui.item("mapQuickActionChoose-skimap") && ui.item("mapQuickActionChoose-skimap")->isVisible());
    tapChoice(ui.item("mapQuickActionChoose-skimap"));
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(!chooser->property("visible").toBool());
    QTRY_COMPARE(ui.map->mapStyle(), QStringLiteral("skimap"));
    QCOMPARE(ui.profiles.mapQuickActionChoices("mapstyle.change"), skiStyles);
    ui.profiles.setMapQuickActionShowsDialog("mapstyle.change", false);
    QVERIFY(ui.map->setMapAppearance(QStringLiteral("topo"), ui.map->mapMagnifier(), ui.map->mapTextScale()));
    QVERIFY(runStyleAction());
    QTRY_COMPARE(ui.map->mapStyle(), QStringLiteral("skimap"));
    QCOMPARE(ui.profiles.mapQuickActionChoices("mapstyle.change"), skiStyles);
    ui.profiles.setMapQuickActionChoices("mapstyle.change", {"default", "topo"});
    ui.profiles.setMapQuickActionShowsDialog("mapstyle.change", true);

    // A removed custom style must not prevent choosing the remaining valid styles.
    const QStringList mixedStyles{"removed-custom-style", "default", "topo"};
    ui.profiles.setMapQuickActionChoices("mapstyle.change", mixedStyles);
    QVERIFY(runStyleAction());
    QTRY_VERIFY(chooser->property("opened").toBool());
    QVERIFY(!ui.item("mapQuickActionChoose-removed-custom-style"));
    QTRY_VERIFY(ui.item("mapQuickActionChoose-default") && ui.item("mapQuickActionChoose-default")->isVisible());
    QTRY_VERIFY(ui.item("mapQuickActionChoose-topo") && ui.item("mapQuickActionChoose-topo")->isVisible());
    QTRY_VERIFY(popupItem->contains(popupItem->mapFromScene(sceneCenter(ui.item("mapQuickActionChoose-default")))));
    saveScreenshot(ui.window, QStringLiteral("phone-quick-style-mixed.png"));
    tapChoice(ui.item("mapQuickActionChoose-default"));
    QVERIFY(!QTest::currentTestFailed());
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
    ui.openQuickActions();
    if (QTest::currentTestFailed())
        return;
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
        const auto beforeSwipeY = flick->property("contentY").toReal();
        auto sequence = QTest::touchEvent(ui.window, ui.touch);
        sequence.press(0, start, ui.window).commit();
        for (int step = 1; step <= 12; ++step) {
            QTest::qWait(20);
            sequence.move(0, start + (end - start) * step / 12, ui.window).commit();
        }
        sequence.release(0, end, ui.window).commit();
        QTRY_VERIFY(flick->property("contentY").toReal() > beforeSwipeY
                    && !flick->property("moving").toBool());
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
    QTRY_VERIFY(skiChoice && skiChoice->isVisible() && skiChoice->isEnabled()
                && visibleInClips(skiChoice) && skiChoice->property("checked").toBool());
    saveScreenshot(ui.window, QStringLiteral("phone-ski-quick-action-retained.png"));
    const auto heightWithSki = flick->property("contentHeight").toReal();
    ui.tap(skiChoice);
    QTRY_VERIFY(!ui.profiles.mapQuickActionChoices("mapstyle.change").contains("skimap"));
    QTRY_VERIFY(!ui.item("quickActionOption-mapstyle.change-skimap"));
    // Removing the ski rows shifts the overlay controls before the next tap.
    QTRY_VERIFY(flick->property("contentHeight").toReal() < heightWithSki);
    const auto survey = [&ui] { return ui.item("quickActionOption-mapoverlay.change-online:Survey"); };
    QTRY_VERIFY(survey());
    revealControl(survey());
    QTRY_VERIFY(!flick->property("moving").toBool() && ui.touchTargetReady(survey())
                && visibleInClips(survey()) && survey()->property("checked").toBool());
    const auto surveyYWithSelectedRow = survey()->y();
    QSignalSpy clicked(survey(), SIGNAL(clicked()));
    QVERIFY(clicked.isValid());
    ui.tap(survey());
    QCOMPARE(clicked.count(), 1);
    QTRY_VERIFY(!ui.profiles.mapQuickActionChoices("mapoverlay.change").contains("online:Survey"));
    ApplicationProfiles reloaded(ui.settings);
    QCOMPARE(reloaded.mapQuickActionChoices("mapoverlay.change"), (QStringList{"none"}));
    QVERIFY(reloaded.mapQuickActionShowsDialog("mapstyle.change"));
    // Removing the selected Survey row above the checkbox changes its layout.
    // Wait until that removal has moved the checkbox before aiming the next tap.
    QTRY_VERIFY(!ui.item("quickActionOptionUp-mapoverlay.change-online:Survey"));
    QTRY_VERIFY(survey() && survey()->y() < surveyYWithSelectedRow);
    QTRY_VERIFY(ui.touchTargetReady(survey()) && visibleInClips(survey())
                && !survey()->property("checked").toBool());
    QSignalSpy rechecked(survey(), SIGNAL(clicked()));
    QVERIFY(rechecked.isValid());
    ui.tap(survey());
    QCOMPARE(rechecked.count(), 1);
    QCOMPARE(ui.profiles.mapQuickActionChoices("mapoverlay.change"), (QStringList{"none", "online:Survey"}));

    const auto disabled = [&ui](const char *name) {
        auto *button = ui.item(name);
        return button && button->isVisible() && !button->isEnabled();
    };
    QTRY_VERIFY(disabled("quickActionOptionUp-mapoverlay.change-none"));
    QTRY_VERIFY(disabled("quickActionOptionDown-mapoverlay.change-online:Survey"));
    QString error;
    QVERIFY2(ui.tapControl("quickActionOptionUp-mapoverlay.change-online:Survey", &error), qPrintable(error));
    QTRY_COMPARE(ui.profiles.mapQuickActionChoices("mapoverlay.change"), (QStringList{"online:Survey", "none"}));
    QTRY_VERIFY(disabled("quickActionOptionUp-mapoverlay.change-online:Survey"));
    QTRY_VERIFY(disabled("quickActionOptionDown-mapoverlay.change-none"));
    QVERIFY2(ui.tapControl("quickActionOptionDown-mapoverlay.change-online:Survey", &error), qPrintable(error));
    QTRY_COMPARE(ui.profiles.mapQuickActionChoices("mapoverlay.change"), (QStringList{"none", "online:Survey"}));
}

void MapActionTest::quickActionDeviceAndSimulationSettingsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MapActionFixture ui(directory);
    QVERIFY(ui.profiles.addQuickAction("location.simulation"));
    ui.setup(false);
    if (QTest::currentTestFailed())
        return;
    QCOMPARE(ui.profiles.inputDeviceProfile(), QStringLiteral("keyboard"));
    QCOMPARE(ui.profiles.keyboardActions().value("Left").toString(), QStringLiteral("scrollLeft"));
    QCOMPARE(ui.profiles.gpxSimulationQuickAction(),
             (QVariantMap{{"selected", false}, {"file", QString()}, {"current", false},
                          {"speedup", 1.0}, {"cutoff", 0}}));
    ui.openQuickActions();
    if (QTest::currentTestFailed())
        return;
    QString error;
    QVERIFY2(ui.selectComboValue(ui.item("inputDeviceProfile"), "parrot", &error), qPrintable(error));
    QTRY_COMPARE(ui.profiles.inputDeviceProfile(), QStringLiteral("parrot"));
    auto *device = ui.item("inputDeviceProfile");
    QVERIFY(device);
    QCOMPARE(device->property("currentValue").toString(), QStringLiteral("parrot"));
    QCOMPARE(ui.profiles.keyboardActions().value("Left").toString(), QStringLiteral("zoomOut"));
    QVERIFY2(ui.selectComboValue(ui.item("keyboardAction-Left"), "search", &error), qPrintable(error));
    QTRY_COMPARE(ui.profiles.keyboardActions().value("Left").toString(), QStringLiteral("search"));
    auto *leftAction = ui.item("keyboardAction-Left");
    QVERIFY(leftAction);
    QCOMPARE(leftAction->property("currentValue").toString(), QStringLiteral("search"));
    QCOMPARE(ui.profiles.gpxSimulationQuickAction().value("selected").toBool(), false);
    QVERIFY2(ui.tapControl("quickActionSimulationSelected", &error), qPrintable(error));
    QTRY_COMPARE(ui.profiles.gpxSimulationQuickAction().value("selected").toBool(), true);
    QCOMPARE(ui.profiles.gpxSimulationQuickAction().value("current").toBool(), false);
    QVERIFY2(ui.tapControl("quickActionSimulationCurrentRecording", &error), qPrintable(error));
    QTRY_COMPARE(ui.profiles.gpxSimulationQuickAction().value("current").toBool(), true);
    QCOMPARE(ui.profiles.gpxSimulationQuickAction().value("selected").toBool(), true);
    QCOMPARE(ui.profiles.gpxSimulationQuickAction().value("file").toString(), QString());
    QCOMPARE(ui.profiles.gpxSimulationQuickAction().value("speedup").toDouble(), 1.0);
    auto *speed = ui.item("quickActionSimulationSpeed");
    QVERIFY(speed);
    QCOMPARE(speed->property("value").toInt(), 2);
    QVERIFY2(ui.incrementSpinBox("quickActionSimulationSpeed", &error), qPrintable(error));
    QTRY_COMPARE(ui.profiles.gpxSimulationQuickAction().value("speedup").toDouble(), 1.5);
    speed = ui.item("quickActionSimulationSpeed");
    QVERIFY(speed);
    QCOMPARE(speed->property("value").toInt(), 3);
    QCOMPARE(ui.profiles.gpxSimulationQuickAction().value("cutoff").toInt(), 0);
    auto *cutoff = ui.item("quickActionSimulationCutoff");
    QVERIFY(cutoff);
    QCOMPARE(cutoff->property("value").toInt(), 0);
    QVERIFY2(ui.incrementSpinBox("quickActionSimulationCutoff", &error), qPrintable(error));
    QTRY_COMPARE(ui.profiles.gpxSimulationQuickAction().value("cutoff").toInt(), 10);
    cutoff = ui.item("quickActionSimulationCutoff");
    QVERIFY(cutoff);
    QCOMPARE(cutoff->property("value").toInt(), 10);
}
