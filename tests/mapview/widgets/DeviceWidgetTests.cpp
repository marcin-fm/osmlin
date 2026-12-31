#include <OsmAndCore/QtExtensions.h>

#include "settings/ApplicationProfiles.h"
#include "widgets/DeviceBattery.h"
#include "widgets/AverageSpeed.h"
#include "plugins/BundledPlugins.h"
#include "sensors/Obd2Adapter.h"
#include "map/MapSession.h"
#include "map/MapView.h"
#include "location/MapLocation.h"
#include "MapViewTest.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"
#include "mapview/location/TestPositionSource.h"
#include "WidgetDialogGeometry.h"

#include <QAccessible>
#include <QElapsedTimer>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTranslator>
#include <QtTest>

#include <limits>
#include <cmath>

using namespace MapViewTestSupport;

static bool widgetTapReady(QQuickWindow *window, QQuickItem *scroll, QQuickItem *target,
                           QObject *firstPopup, QObject *secondPopup, int width)
{
    QElapsedTimer timer;
    timer.start();
    QRectF previous;
    int stable = 0;
    while (timer.elapsed() < 3000) {
        QPointF center;
        const QRectF bounds = target->mapRectToScene(target->boundingRect());
        const bool ready = window->width() == width && window->height() == 530
                && !scroll->property("moving").toBool() && !scroll->property("dragging").toBool()
                && (!firstPopup || (!firstPopup->property("visible").toBool()
                                    && !firstPopup->property("opened").toBool()))
                && (!secondPopup || (!secondPopup->property("visible").toBool()
                                     && !secondPopup->property("opened").toBool()))
                && CheckedTouch::centerVisibleThroughClips(target, center);
        stable = ready && bounds == previous ? stable + 1 : 0;
        if (stable >= 3)
            return true;
        previous = bounds;
        QTest::qWait(50);
    }
    return false;
}

static void checkWidgetSettingsDialog(const QString &name, const QStringList &buttons)
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("widget-dialog.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 320}, {QStringLiteral("height"), 530},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("configureMapWidgets")));
    auto *widgets = sceneItem(window->contentItem(), QStringLiteral("configureMapWidgets"));
    QVERIFY(QMetaObject::invokeMethod(widgets, "clicked"));
    QTRY_VERIFY(window->findChild<QObject *>(name));
    auto *dialog = window->findChild<QObject *>(name);
    QVERIFY(QMetaObject::invokeMethod(dialog, "open"));
    QTRY_VERIFY(dialog->property("opened").toBool());
    checkWidgetDialogGeometry(window, dialog, buttons);
}

void MapViewTest::averageSpeedDialogFitsWindow()
{
    checkWidgetSettingsDialog(QStringLiteral("averageSpeedSettingsDialog"),
                              {QStringLiteral("OK"), QStringLiteral("Cancel")});
}

void MapViewTest::coordinateFormatDialogFitsWindow()
{
    checkWidgetSettingsDialog(QStringLiteral("widgetCoordinateFormatDialog"),
                              {QStringLiteral("Cancel"), QStringLiteral("Apply")});
}

void MapViewTest::coordinateWidgetLabelTouchTargets()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("widget-label.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 320}, {QStringLiteral("height"), 530},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("configureMapWidgets")));
    QVERIFY(QMetaObject::invokeMethod(sceneItem(window->contentItem(), QStringLiteral("configureMapWidgets")), "clicked"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("showWidget-coordinates_current_location")));
    auto *page = sceneItem(window->contentItem(), QStringLiteral("widgetsPage"));
    QVERIFY(page);
    auto *scroll = qobject_cast<QQuickItem *>(page->property("flickable").value<QObject *>());
    QVERIFY(scroll);
    auto *touch = QTest::createTouchDevice();
    for (const int width : {320, 360}) {
        window->resize(width, 530);
        auto *check = sceneItem(window->contentItem(), QStringLiteral("showWidget-coordinates_current_location"));
        auto *button = sceneItem(window->contentItem(), QStringLiteral("widgetFormat-coordinates_current_location"));
        QVERIFY(check && button);
        auto *content = scroll->property("contentItem").value<QQuickItem *>();
        QVERIFY(content);
        const qreal origin = scroll->property("originY").toReal();
        const qreal maximum = origin + qMax(0.0, scroll->property("contentHeight").toReal() - scroll->height());
        const qreal y = check->mapToItem(content, QPointF(0, check->height() / 2)).y();
        QVERIFY(scroll->setProperty("contentY", qBound(origin, y - scroll->height() / 2, maximum)));
        QTest::qWait(250);
        auto *label = check->findChild<QQuickItem *>(QStringLiteral("widgetCheckboxLabel"));
        QVERIFY(label);
        const QRectF checkBounds = check->mapRectToScene(check->boundingRect());
        const QRectF buttonBounds = button->mapRectToScene(button->boundingRect());
        const QRectF labelBounds = label->mapRectToScene(label->boundingRect());
        QVERIFY(checkBounds.contains(labelBounds));
        QVERIFY(!checkBounds.intersects(buttonBounds));
        const auto point = label->mapToScene(QPointF(label->width() - 3, label->height() / 2)).toPoint();
        QVERIFY(checkBounds.contains(point) && !buttonBounds.contains(point));
        const bool old = check->property("checked").toBool();
        QTest::touchEvent(window, touch).press(0, point, window);
        QTest::touchEvent(window, touch).release(0, point, window);
        QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("showWidget-coordinates_current_location"))
                    && sceneItem(window->contentItem(), QStringLiteral("showWidget-coordinates_current_location"))
                           ->property("checked").toBool() == !old);
        auto *dialog = window->findChild<QObject *>(QStringLiteral("widgetCoordinateFormatDialog"));
        QVERIFY(dialog && !dialog->property("opened").toBool());
        button = sceneItem(window->contentItem(), QStringLiteral("widgetFormat-coordinates_current_location"));
        QVERIFY(button);
        QVERIFY(CheckedTouch::tapControl(window, touch, button));
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());
    }
}

void MapViewTest::widgetSettingsAndPlacementTargets()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("widget-icons.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 320}, {QStringLiteral("height"), 530},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("configureMapWidgets")));
    QVERIFY(QMetaObject::invokeMethod(sceneItem(window->contentItem(), QStringLiteral("configureMapWidgets")), "clicked"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("widgetAverageSpeedSettings-average_speed")));
    auto *page = sceneItem(window->contentItem(), QStringLiteral("widgetsPage"));
    QVERIFY(page);
    auto *scroll = qobject_cast<QQuickItem *>(page->property("flickable").value<QObject *>());
    QVERIFY(scroll);
    auto *touch = QTest::createTouchDevice();
    for (const int width : {320, 360}) {
        window->resize(width, 530);
        QTRY_COMPARE(window->width(), width);
        QTRY_COMPARE(window->height(), 530);
        auto *speed = sceneItem(window->contentItem(), QStringLiteral("widgetAverageSpeedSettings-average_speed"));
        auto *placement = sceneItem(window->contentItem(), QStringLiteral("widgetPlacement-average_speed"));
        QVERIFY(speed && placement);
        auto *content = scroll->property("contentItem").value<QQuickItem *>();
        QVERIFY(content);
        const qreal origin = scroll->property("originY").toReal();
        const qreal maximum = origin + qMax(0.0, scroll->property("contentHeight").toReal() - scroll->height());
        const qreal y = speed->mapToItem(content, QPointF(0, speed->height() / 2)).y();
        QVERIFY(scroll->setProperty("contentY", qBound(origin, y - scroll->height() / 2, maximum)));
        QPointF speedCenter;
        QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(speed, speedCenter));
        QPointF placementCenter;
        QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(placement, placementCenter));
        QVERIFY(!speed->mapRectToScene(speed->boundingRect()).intersects(
                    placement->mapRectToScene(placement->boundingRect())));
        auto *speedAccessible = QAccessible::queryAccessibleInterface(speed);
        auto *placementAccessible = QAccessible::queryAccessibleInterface(placement);
        QVERIFY(speedAccessible && placementAccessible);
        QCOMPARE(speedAccessible->text(QAccessible::Name), QStringLiteral("Average speed settings"));
        QCOMPARE(placementAccessible->text(QAccessible::Name), QStringLiteral("Panel for Average speed"));
        QSignalSpy speedClicked(speed, SIGNAL(clicked()));
        QVERIFY(speedClicked.isValid());
        auto *speedDialog = window->findChild<QObject *>(QStringLiteral("averageSpeedSettingsDialog"));
        auto *panelDialog = window->findChild<QObject *>(QStringLiteral("widgetPlacementDialog"));
        QVERIFY(widgetTapReady(window, scroll, speed, speedDialog, panelDialog, width));
        QVERIFY(CheckedTouch::tapControl(window, touch, speed));
        QTRY_COMPARE(speedClicked.size(), 1);
        speedDialog = window->findChild<QObject *>(QStringLiteral("averageSpeedSettingsDialog"));
        QVERIFY(speedDialog);
        QTRY_VERIFY(speedDialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!speedDialog->property("visible").toBool());
        QSignalSpy placementClicked(placement, SIGNAL(clicked()));
        QVERIFY(placementClicked.isValid());
        QVERIFY(widgetTapReady(window, scroll, placement, speedDialog, panelDialog, width));
        QVERIFY(CheckedTouch::tapControl(window, touch, placement));
        QTRY_COMPARE(placementClicked.size(), 1);
        panelDialog = window->findChild<QObject *>(QStringLiteral("widgetPlacementDialog"));
        QVERIFY(panelDialog);
        QTRY_VERIFY(panelDialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!panelDialog->property("visible").toBool());
    }
}

static void enableIntermediateWidgets(ApplicationProfiles &profiles)
{
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("intermediate_distance"), true));
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("time_to_intermediate"), true));
    QVERIFY(profiles.moveWidget(QStringLiteral("time_to_intermediate"), -1));
}

static void checkIntermediateWidgetOrder(QSettings &settings)
{
    ApplicationProfiles reopened(settings);
    RoutePlanner reopenedPlanner;
    reopenedPlanner.setSettings(settings);
    QVERIFY(!reopenedPlanner.showIntermediateArrivalTime());
    reopenedPlanner.setProfile(QStringLiteral("pedestrian"));
    QVERIFY(reopenedPlanner.showIntermediateArrivalTime());
    reopenedPlanner.setProfile(QStringLiteral("car"));
    QVERIFY(!reopenedPlanner.showIntermediateArrivalTime());
    const auto widgets = reopened.widgets();
    int distanceIndex = -1;
    int timeIndex = -1;
    for (int i = 0; i < widgets.size(); ++i) {
        const auto widget = widgets.at(i).toMap();
        if (widget.value(QStringLiteral("id")) == QStringLiteral("intermediate_distance")) {
            distanceIndex = i;
            QVERIFY(widget.value(QStringLiteral("enabled")).toBool());
        } else if (widget.value(QStringLiteral("id")) == QStringLiteral("time_to_intermediate")) {
            timeIndex = i;
            QVERIFY(widget.value(QStringLiteral("enabled")).toBool());
        }
    }
    QVERIFY(timeIndex >= 0 && distanceIndex > timeIndex);
}

void MapViewTest::showsIntermediateWidgetsWithTouch()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("widgets.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    enableIntermediateWidgets(profiles);
    if (QTest::currentTestFailed())
        return;
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("location"), QVariant::fromValue(&location)},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)}},
                                  MainWindowReady::AlwaysMaximizedExposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    auto *planner = map->routePlanner();
    planner->setSettings(settings);
    planner->m_result.m_route = RouteProvider::Route{
        {{0, 0}, {0.003, 0}, {0.003, 0.003}},
        {{{0, 0}, QStringLiteral("Head east"), 334, 0},
         {{0.003, 0}, QStringLiteral("Turn left"), 334, 1}}};
    planner->m_result.m_route.stopIndices = {1};
    planner->m_result.m_route.edgeTimes = {60, 300};
    planner->m_planning.targets.m_stops = {{0.003, 0}};
    planner->m_planning.targets.m_end = {0.003, 0.003};
    planner->m_planning.targets.m_destinationSet = true;
    planner->m_state = RoutePlanner::Ready;
    emit planner->stateChanged();
    planner->startGuidance();
    auto *distance = sceneItem(window->contentItem(), QStringLiteral("navigationIntermediateDistance"));
    auto *time = sceneItem(window->contentItem(), QStringLiteral("navigationIntermediateTime"));
    QVERIFY(distance && time);
    QVERIFY(!distance->isVisible() && !time->isVisible());
    source->report({0.001, 0}, 1, 10, 90);
    QTRY_VERIFY(distance->isVisible() && time->isVisible());
    QCOMPARE(distance->property("text").toString(), planner->navigation().value(QStringLiteral("intermediateDistance")).toString());
    QVERIFY(planner->m_progressSession.latest().remainingToStop > 210 && planner->m_progressSession.latest().remainingToStop < 230);
    QVERIFY(std::abs(planner->m_progressSession.latest().secondsToStop - 40) < 1);
    QVERIFY(!time->property("text").toString().isEmpty());
    QTRY_VERIFY(time->x() < distance->x());
    saveScreenshot(window, QStringLiteral("portrait-intermediate-widgets.png"));
    auto *touch = QTest::createTouchDevice();
    const auto position = sceneCenter(time);
    QVERIFY(QRect(QPoint(), window->size()).contains(position));
    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    QTRY_VERIFY(!planner->showIntermediateArrivalTime());
    QVERIFY(planner->showArrivalTime());
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("intermediate_distance"), false));
    QTRY_VERIFY(!distance->isVisible());
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("intermediate_distance"), true));
    source->report({0.003, 0.001}, 2, 10, 0);
    QTRY_VERIFY(!distance->isVisible() && !time->isVisible());
    QVERIFY(!planner->navigation().contains(QStringLiteral("intermediateDistance")));
    settings.sync();
    checkIntermediateWidgetOrder(settings);
}

void MapViewTest::decodesDeviceBattery()
{
    AverageSpeed speed;
    QGeoPositionInfo fix(QGeoCoordinate(1, 2), QDateTime::currentDateTimeUtc());
    QVERIFY(std::isnan(speed.average(100000, 15000, false, 0)));
    speed.addFix(fix, 100000); // A fix without speed is not a sample.
    QVERIFY(std::isnan(speed.average(100000, 15000, false, 0)));
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 0);
    speed.addFix(fix, 100000);
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 4);
    speed.addFix(fix, 110000);
    QCOMPARE(speed.average(110000, 15000, false, 1), 2.0);
    QCOMPARE(speed.average(110000, 15000, true, 1), 4.0);
    QVERIFY(std::isnan(speed.average(126000, 15000, false, 1)));
    QVERIFY(std::isnan(speed.average(110000, 15000, false, 1, 110001)));
    QVariantMap status{{"IsPresent", true}, {"Percentage", 85.6}, {"State", 1}};
    QCOMPARE(DeviceBattery::readProperties(status).percentage, 86);
    QVERIFY(DeviceBattery::readProperties(status).charging);
    status["State"] = 4;
    QVERIFY(DeviceBattery::readProperties(status).charging);
    status["State"] = 2;
    QVERIFY(!DeviceBattery::readProperties(status).charging);
    status["Percentage"] = 0;
    QCOMPARE(DeviceBattery::readProperties(status).percentage, 0);
    status["Percentage"] = std::numeric_limits<double>::quiet_NaN();
    QCOMPARE(DeviceBattery::readProperties(status).percentage, -1);
    status["Percentage"] = 101;
    QCOMPARE(DeviceBattery::readProperties(status).percentage, -1);
    status["Percentage"] = 68;
    status["IsPresent"] = false;
    QCOMPARE(DeviceBattery::readProperties(status).percentage, -1);
    auto reading = DeviceBattery::readProperties(status);
    QVERIFY(!reading.charging);
    status["IsPresent"] = true;
    status.remove("Percentage");
    QCOMPARE(DeviceBattery::readProperties(status).percentage, -1);
    status["Percentage"] = QStringLiteral("not-a-number");
    QCOMPARE(DeviceBattery::readProperties(status).percentage, -1);
    status["Percentage"] = 0;
    status.remove("State");
    reading = DeviceBattery::readProperties(status);
    QCOMPARE(reading.percentage, 0);
    QVERIFY(!reading.charging);
    status["State"] = 0;
    QVERIFY(!DeviceBattery::readProperties(status).charging);
    status["State"] = 3;
    QVERIFY(!DeviceBattery::readProperties(status).charging);
    status["State"] = 1;
    QVERIFY(DeviceBattery::readProperties(status).charging);
    status["State"] = 4;
    QVERIFY(DeviceBattery::readProperties(status).charging);
    status["Percentage"] = 99.5;
    QCOMPARE(DeviceBattery::readProperties(status).percentage, 100);
    status["Percentage"] = 0.5;
    QCOMPARE(DeviceBattery::readProperties(status).percentage, 1);
    QCOMPARE(DeviceBattery::readProperties({}).percentage, -1);
}

namespace {
void dragSpeedInterval(QQuickWindow *window, QPointingDevice *touch, QQmlApplicationEngine &engine, int &interval)
{
    const auto item = [window](const QString &name) { return sceneItem(window->contentItem(), name); };
    QTRY_VERIFY(item(QStringLiteral("averageSpeedInterval"))
                && item(QStringLiteral("averageSpeedInterval"))->isVisible());
    window->grabWindow();
    auto *slider = item(QStringLiteral("averageSpeedInterval"));
    QVERIFY(slider);
    auto *accessibleInterval = QAccessible::queryAccessibleInterface(slider);
    QVERIFY(accessibleInterval);
    QCOMPARE(accessibleInterval->role(), QAccessible::Slider);
    const auto previousName = accessibleInterval->text(QAccessible::Name);
    QVERIFY(previousName.contains(QStringLiteral("Time interval")));
    auto *handle = qobject_cast<QQuickItem *>(slider->property("handle").value<QObject *>());
    QVERIFY(handle);
    const auto start = sceneCenter(handle);
    const auto end = slider->mapToScene(QPointF(slider->width() * 0.75, slider->height() / 2)).toPoint();
    QTest::touchEvent(window, touch).press(0, start, window);
    QTest::touchEvent(window, touch).move(0, (start + end) / 2, window);
    QTest::touchEvent(window, touch).move(0, end, window);
    QTest::touchEvent(window, touch).release(0, end, window);
    interval = slider->property("seconds").toInt();
    QVERIFY(interval > 1800);
    QVERIFY(accessibleInterval->text(QAccessible::Name) != previousName);
    QCOMPARE(accessibleInterval->text(QAccessible::Name),
             QStringLiteral("Time interval: %1 minutes").arg(interval / 60));
    {
        class IntervalTranslator final : public QTranslator {
        public:
            QString translate(const char *context, const char *source, const char *, int) const override {
                if (QByteArray(context) != "WidgetsPage")
                    return {};
                if (QByteArray(source) == "Time interval: %1")
                    return QStringLiteral("Intervall: %1");
                if (QByteArray(source) == "%1 seconds")
                    return QStringLiteral("%1 Sekunden");
                if (QByteArray(source) == "%1 minutes")
                    return QStringLiteral("%1 Minuten");
                return {};
            }
            bool isEmpty() const override { return false; }
        } translator;
        QVERIFY(QCoreApplication::installTranslator(&translator));
        const auto removeTranslator = qScopeGuard([&] { QCoreApplication::removeTranslator(&translator); });
        engine.retranslate();
        QTRY_COMPARE(accessibleInterval->text(QAccessible::Name),
                     QStringLiteral("Intervall: %1 Minuten").arg(interval / 60));
        QVERIFY(slider->setProperty("value", 0));
        QTRY_COMPARE(accessibleInterval->text(QAccessible::Name), QStringLiteral("Intervall: 15 Sekunden"));
        QVERIFY(slider->setProperty("value", (interval / 60) + 2));
        QTRY_COMPARE(accessibleInterval->text(QAccessible::Name),
                     QStringLiteral("Intervall: %1 Minuten").arg(interval / 60));
    }
    engine.retranslate();
}

bool inWidgetPanel(QQuickWindow *window, const QString &name, const QString &placement)
{
    auto *control = sceneItem(window->contentItem(), name);
    for (auto *parent = control ? control->parentItem() : nullptr; parent; parent = parent->parentItem()) {
        if (parent->objectName() == QLatin1String("deviceWidgetPanel"))
            return parent->property("placement").toString() == placement;
    }
    return false;
}

void checkMeasurementRequests(QQuickWindow *window, MapView *map, ApplicationProfiles &profiles)
{
    for (const auto &placement : {QStringLiteral("left"), QStringLiteral("top"),
                                  QStringLiteral("bottom"), QStringLiteral("right")}) {
        QVERIFY(profiles.setWidgetVisible(QStringLiteral("fps"), false));
        QVERIFY(profiles.setWidgetVisible(QStringLiteral("dev_camera_distance"), false));
        QTRY_VERIFY(!map->measureFrameRate());
        QTRY_VERIFY(!map->measureCameraDistances());
        QVERIFY(profiles.setWidgetPlacement(QStringLiteral("fps"), placement));
        QVERIFY(profiles.setWidgetPlacement(QStringLiteral("dev_camera_distance"), placement));
        QVERIFY(profiles.setWidgetVisible(QStringLiteral("fps"), true));
        QTRY_VERIFY(map->measureFrameRate());
        QVERIFY(!map->measureCameraDistances());
        QTRY_VERIFY(inWidgetPanel(window, QStringLiteral("mapWidget-fps"), placement));
        QVERIFY(profiles.setWidgetVisible(QStringLiteral("dev_camera_distance"), true));
        QTRY_VERIFY(map->measureCameraDistances());
        QTRY_VERIFY(inWidgetPanel(window, QStringLiteral("mapWidget-dev_camera_distance"), placement));
        QVERIFY(profiles.setWidgetVisible(QStringLiteral("fps"), false));
        QTRY_VERIFY(!map->measureFrameRate());
        QVERIFY(map->measureCameraDistances());
        QVERIFY(profiles.setWidgetVisible(QStringLiteral("fps"), true));
        QTRY_VERIFY(map->measureFrameRate());
    }
}
}

void MapViewTest::showsDeviceWidgetsWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("device.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    BundledPlugins plugins(settings, &profiles);
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.odb"), true));
    Obd2Adapter obd(settings);
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("obd_rpm"), true));
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                           {QStringLiteral("plugins"), QVariant::fromValue(&plugins)},
                                           {QStringLiteral("obd2Adapter"), QVariant::fromValue(&obd)}},
                                  MainWindowReady::AlwaysMaximizedExposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    MapSession session(*map, settings, &profiles);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_VERIFY(hasMapDetail(mapImage(window)));

    const auto item = [window](const QString &name) { return sceneItem(window->contentItem(), name); };
    const auto widgetText = [&](const QString &name) {
        auto *widget = item(name);
        return widget ? widget->property("text").toString() : QString{};
    };
    QTRY_VERIFY(item(QStringLiteral("mapWidget-obd_rpm")) && item(QStringLiteral("mapWidget-obd_rpm"))->isVisible());
    obd.m_session.setReading(Obd2Session::Reading::EngineRpm, 1234);
    QTRY_COMPARE(widgetText(QStringLiteral("mapWidget-obd_rpm")), QStringLiteral("1234 rpm"));
    {
        class RpmTranslator final : public QTranslator {
        public:
            QString translate(const char *context, const char *source, const char *, int) const override {
                return QByteArray(context) == "Main" && QByteArray(source) == "%1 rpm"
                    ? QStringLiteral("%1 tours") : QString{};
            }
            bool isEmpty() const override { return false; }
        } translator;
        QVERIFY(QCoreApplication::installTranslator(&translator));
        engine.retranslate();
        QTRY_COMPARE(widgetText(QStringLiteral("mapWidget-obd_rpm")),
                     QStringLiteral("1234 tours"));
        QVERIFY(QCoreApplication::removeTranslator(&translator));
        engine.retranslate();
    }
    auto *touch = QTest::createTouchDevice();
    const auto tap = [&](const QString &name, QQuickItem *viewport = nullptr) {
        const auto ready = [&] {
            auto *control = item(name);
            return control && control->isVisible() && control->isEnabled()
                && (!viewport || viewport->contains(viewport->mapFromScene(sceneCenter(control))));
        };
        return QTest::qWaitFor(ready, 5000) && CheckedTouch::tapControl(window, touch, item(name));
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    QVERIFY(tap(QStringLiteral("configureMapWidgets")));
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(item(QStringLiteral("widgetsPage")));
    const auto fpsSetting = [&] { return item(QStringLiteral("showWidget-fps")); };
    QTRY_VERIFY(fpsSetting() && !fpsSetting()->isEnabled());
    QVERIFY(!map->measureFrameRate());
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.development"), true));
    QTRY_VERIFY(fpsSetting() && fpsSetting()->isEnabled());
    auto *scroll = qobject_cast<QQuickItem *>(
        item(QStringLiteral("widgetsPage"))->property("flickable").value<QObject *>());
    QVERIFY(scroll);
    const auto tapWidget = [&](const QString &name) {
        if (!QTest::qWaitFor([&] { return item(name) != nullptr; }, 5000))
            return false;
        window->grabWindow();
        auto *content = scroll->property("contentItem").value<QQuickItem *>();
        auto *control = item(name);
        if (!content || !control)
            return false;
        const auto origin = scroll->property("originY").toReal();
        const auto overflow = qMax(0.0, scroll->property("contentHeight").toReal() - scroll->height());
        const auto y = control->mapToItem(content, QPointF(0, control->height() / 2)).y();
        if (!scroll->setProperty("contentY", qBound(origin, y - scroll->height() / 2, origin + overflow)))
            return false;
        return tap(name, scroll);
    };
    for (const auto &id : {QStringLiteral("plain_time"), QStringLiteral("battery"),
                           QStringLiteral("average_speed"), QStringLiteral("max_speed")}) {
        const auto name = QStringLiteral("showWidget-") + id;
        QVERIFY2(tapWidget(name), qPrintable(name));
        QTRY_VERIFY(item(name) && item(name)->property("checked").toBool());
    }
    QVERIFY(tapWidget(QStringLiteral("widgetAverageSpeedSettings-average_speed")));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("averageSpeedSettingsDialog"));
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("opened").toBool());
    int interval = 0;
    dragSpeedInterval(window, touch, engine, interval);
    if (QTest::currentTestFailed())
        return;
    saveScreenshot(window, QStringLiteral("phone-average-speed-settings.png"));
    QTRY_VERIFY(item(QStringLiteral("averageSpeedTakeStops")));
    QVERIFY(tap(QStringLiteral("averageSpeedTakeStops")));
    QVERIFY(QMetaObject::invokeMethod(dialog, "accept"));
    auto averageWidget = [&profiles] {
        for (const auto &value : profiles.widgets())
            if (value.toMap().value(QStringLiteral("id")) == QLatin1String("average_speed"))
                return value.toMap();
        return QVariantMap{};
    };
    QCOMPARE(averageWidget().value(QStringLiteral("interval")).toInt(), interval);
    QVERIFY(!averageWidget().value(QStringLiteral("skipStops")).toBool());
    QVERIFY(tapWidget(QStringLiteral("widgetPlacement-average_speed")));
    auto *placementDialog = window->findChild<QObject *>(QStringLiteral("widgetPlacementDialog"));
    QVERIFY(placementDialog);
    QTRY_VERIFY(placementDialog->property("opened").toBool());
    auto *placementChoice = item(QStringLiteral("widgetPlacementChoice"));
    QVERIFY(placementChoice && placementChoice->setProperty("currentIndex", 0));
    QVERIFY(QMetaObject::invokeMethod(placementDialog, "accept"));
    QCOMPARE(averageWidget().value(QStringLiteral("placement")).toString(), QStringLiteral("left"));
    QVERIFY(!profiles.setWidgetPlacement(QStringLiteral("average_speed"), QStringLiteral("invalid")));
    QVERIFY(!profiles.setWidgetPlacement(QStringLiteral("missing"), QStringLiteral("left")));
    for (const auto &id : {QStringLiteral("fps"), QStringLiteral("dev_zoom_level"),
             QStringLiteral("dev_camera_tilt"), QStringLiteral("dev_camera_distance"),
             QStringLiteral("dev_target_distance"), QStringLiteral("memory")}) {
        const auto name = QStringLiteral("showWidget-") + id;
        QVERIFY2(tapWidget(name), qPrintable(name));
        QTRY_VERIFY(item(name) && item(name)->property("checked").toBool());
    }
    QVERIFY(QMetaObject::invokeMethod(item(QStringLiteral("widgetsPage")), "closeRequested"));
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    QVERIFY(QMetaObject::invokeMethod(item(QStringLiteral("profilesPage")), "closeRequested"));
    waitForLayers(window);
    QVERIFY(!QTest::currentTestFailed());
    QTRY_VERIFY(item(QStringLiteral("mapWidget-plain_time"))
                && item(QStringLiteral("mapWidget-plain_time"))->isVisible());
    QTRY_VERIFY(item(QStringLiteral("mapWidget-average_speed"))
                && item(QStringLiteral("mapWidget-average_speed"))->isVisible());
    QTRY_VERIFY(item(QStringLiteral("mapCompass")) && item(QStringLiteral("mapCompass"))->isVisible());
    auto *compass = item(QStringLiteral("mapCompass"));
    auto *leftWidget = item(QStringLiteral("mapWidget-average_speed"));
    auto *mapPage = item(QStringLiteral("mainMapPage"));
    QVERIFY(mapPage);
    const bool compact = mapPage->property("compactMapChrome").toBool();
    if (compact)
        QTRY_VERIFY(leftWidget->mapToScene(QPointF(0, 0)).y()
                    >= compass->mapToScene(QPointF(0, compass->height())).y());
    auto *placePanel = item(QStringLiteral("placePanel"));
    QVERIFY(placePanel && placePanel->setProperty("opened", true));
    QTRY_VERIFY(placePanel->isVisible());
    QTRY_VERIFY(!leftWidget->isVisible());
    QVERIFY(placePanel->setProperty("opened", false));
    QTRY_VERIFY(leftWidget->isVisible());
    if (compact)
        QTRY_VERIFY(leftWidget->mapToScene(QPointF(0, 0)).y()
                    >= compass->mapToScene(QPointF(0, compass->height())).y());
    QTRY_VERIFY(item(QStringLiteral("mapWidget-plain_time"))->property("text").toString().contains(u':'));
    QTRY_VERIFY(item(QStringLiteral("mapWidget-battery")));
    QTRY_VERIFY(item(QStringLiteral("mapWidget-max_speed")));
    QCOMPARE(item(QStringLiteral("mapWidget-max_speed"))->property("text").toString(),
             QStringLiteral("Maximum speed · —"));
    QCOMPARE(item(QStringLiteral("mapWidget-battery"))->property("text").toString(),
                 QStringLiteral("Battery level · ?"));
    QTRY_VERIFY(item(QStringLiteral("mapWidget-fps")));
    QTRY_VERIFY(map->measureFrameRate());
    QTRY_VERIFY(map->measureCameraDistances());
    // Each demand has only one requesting widget during the placement checks.
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("dev_target_distance"), false));
    checkMeasurementRequests(window, map, profiles);
    if (QTest::currentTestFailed())
        return;
    QVERIFY(placePanel->setProperty("opened", true));
    QTRY_VERIFY(placePanel->isVisible());
    QTRY_VERIFY(!map->measureFrameRate());
    QTRY_VERIFY(!map->measureCameraDistances());
    QVERIFY(placePanel->setProperty("opened", false));
    QTRY_VERIFY(map->measureFrameRate());
    QTRY_VERIFY(map->measureCameraDistances());
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("dev_target_distance"), true));
    QTRY_VERIFY(item(QStringLiteral("mapWidget-dev_zoom_level")));
    const auto zoomLabel = [&] {
        return widgetText(QStringLiteral("mapWidget-dev_zoom_level"));
    };
    QCOMPARE(zoomLabel(), QStringLiteral("Zoom level · %1").arg(QLocale().toString(map->zoom(), 'f', 2)));
    QRectF previousZoom;
    QRectF previousFirst;
    int stableBounds = 0;
    QVERIFY(QTest::qWaitFor([&] {
        auto *zoom = item(QStringLiteral("mapWidget-dev_zoom_level"));
        auto *first = item(QStringLiteral("mapWidget-max_speed"));
        if (!zoom || !first || !zoom->isVisible() || !first->isVisible()
            || zoom->width() <= 0 || zoom->height() <= 0
            || first->width() <= 0 || first->height() <= 0) {
            stableBounds = 0;
            return false;
        }
        const QRectF zoomBounds(zoom->mapToScene(QPointF()), zoom->size());
        const QRectF firstBounds(first->mapToScene(QPointF()), first->size());
        if (zoomBounds.top() < firstBounds.bottom()) {
            stableBounds = 0;
            return false;
        }
        stableBounds = zoomBounds == previousZoom && firstBounds == previousFirst ? stableBounds + 1 : 0;
        previousZoom = zoomBounds;
        previousFirst = firstBounds;
        return stableBounds >= 3;
    }, 5000));
    QVERIFY(tap(QStringLiteral("mapWidget-dev_zoom_level")));
    QTRY_VERIFY(zoomLabel().startsWith(QStringLiteral("Map scale · 1 : ")));
    ApplicationProfiles reopened(settings);
    bool maximumSpeedEnabled = false;
    for (const auto &value : reopened.widgets()) {
        if (value.toMap().value(QStringLiteral("id")) == QLatin1String("max_speed"))
            maximumSpeedEnabled = value.toMap().value(QStringLiteral("enabled")).toBool();
    }
    QVERIFY(maximumSpeedEnabled);
    reopened.setActive(QStringLiteral("car"));
    bool carMaximumSpeedEnabled = false;
    for (const auto &value : reopened.widgets()) {
        if (value.toMap().value(QStringLiteral("id")) == QLatin1String("max_speed"))
            carMaximumSpeedEnabled = value.toMap().value(QStringLiteral("enabled")).toBool();
    }
    QVERIFY(!carMaximumSpeedEnabled);
    reopened.setActive(QStringLiteral("default"));
    auto zoomScale = [](const ApplicationProfiles &source) {
        for (const auto &value : source.widgets())
            if (value.toMap().value(QStringLiteral("id")) == QLatin1String("dev_zoom_level"))
                return value.toMap().value(QStringLiteral("mapScale")).toBool();
        return false;
    };
    QVERIFY(zoomScale(reopened));
    for (const auto &value : reopened.widgets()) {
        if (value.toMap().value(QStringLiteral("id")) == QLatin1String("average_speed"))
            QCOMPARE(value.toMap().value(QStringLiteral("placement")).toString(), QStringLiteral("left"));
    }
    QTRY_VERIFY(map->cameraDistance() > 0);
    QTRY_VERIFY(map->targetDistance() > 0);
    for (const auto &id : {QStringLiteral("dev_camera_distance"), QStringLiteral("dev_target_distance"),
             QStringLiteral("dev_camera_tilt")}) {
        const auto name = QStringLiteral("mapWidget-") + id;
        QTRY_VERIFY(item(name) && item(name)->isVisible());
    }
    const auto cameraDistance = map->cameraDistance();
    map->zoomAt(QPointF(map->width() / 2, map->height() / 2), 1);
    QTRY_VERIFY(map->cameraDistance() < cameraDistance);
    QElapsedTimer motion;
    motion.start();
    while (motion.elapsed() < 1200) {
        map->update();
        QTest::qWait(30);
    }
    QTRY_VERIFY(map->framesPerSecond() > 0);
    const auto memoryName = QStringLiteral("mapWidget-memory");
    const auto memoryLabel = [&] {
        const auto *widget = item(memoryName);
        return widget ? widget->property("text").toString() : QString{};
    };
    QTRY_VERIFY(memoryLabel().contains(QStringLiteral("Resident:"))
                && memoryLabel().endsWith(QStringLiteral("MiB")));
    QVERIFY(tap(memoryName));
    QTRY_VERIFY(memoryLabel().contains(QStringLiteral("Virtual:")));
    // widgetsChanged rebuilds the panel's Repeater; let its ColumnLayout
    // position the replacement delegate before targeting the next touch.
    window->grabWindow();
    QRectF memoryBounds;
    QTRY_VERIFY(([&] {
        QTest::qWait(100);
        const auto *widget = item(memoryName);
        if (!widget) {
            memoryBounds = {};
            return false;
        }
        const auto next = widget->mapRectToScene(widget->boundingRect());
        const bool stable = !next.isEmpty() && window->contentItem()->boundingRect().contains(next)
            && next == memoryBounds;
        memoryBounds = next;
        return stable;
    }()));
    QVERIFY(tap(memoryName));
    QTRY_VERIFY(memoryLabel().contains(QStringLiteral("Peak resident:")));
    QVERIFY(map->measureFrameRate());
    saveScreenshot(window, QStringLiteral("phone-device-widgets.png"));
    const auto profile = profiles.active();
    QVERIFY(profiles.setAvailable(QStringLiteral("car"), true));
    profiles.setActive(QStringLiteral("car"));
    QVERIFY(!zoomScale(profiles));
    QCOMPARE(averageWidget().value(QStringLiteral("placement")).toString(), QStringLiteral("right"));
    QVERIFY(averageWidget().value(QStringLiteral("skipStops")).toBool());
    QTRY_VERIFY(!item(QStringLiteral("mapWidget-plain_time")));
    QVERIFY(!item(QStringLiteral("mapWidget-battery")));
    QVERIFY(!item(memoryName));
    QTRY_VERIFY(!map->measureFrameRate());
    QTRY_VERIFY(!map->measureCameraDistances());
    QCOMPARE(map->cameraDistance(), 0.0);
    QCOMPARE(map->targetDistance(), 0.0);
    profiles.setActive(profile);
    QVERIFY(zoomScale(profiles));
    QCOMPARE(averageWidget().value(QStringLiteral("placement")).toString(), QStringLiteral("left"));
    QVERIFY(!averageWidget().value(QStringLiteral("skipStops")).toBool());
    QTRY_VERIFY(item(QStringLiteral("mapWidget-plain_time")) && item(QStringLiteral("mapWidget-battery")));
    QTRY_VERIFY(map->measureFrameRate());
    QTRY_VERIFY(memoryLabel().contains(QStringLiteral("Peak resident:")));
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.development"), false));
    QTRY_VERIFY(!item(QStringLiteral("mapWidget-fps")));
    QVERIFY(zoomScale(profiles));
    QVERIFY(!map->measureFrameRate());
    QVERIFY(!map->measureCameraDistances());
    QCOMPARE(map->framesPerSecond(), 0.0);
    QVERIFY(plugins.setEnabled(QStringLiteral("osmand.development"), true));
    QTRY_VERIFY(map->measureFrameRate());
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("fps"), false));
    QTRY_VERIFY(!item(QStringLiteral("mapWidget-fps")));
    QTRY_VERIFY(!map->measureFrameRate());
    QCOMPARE(map->framesPerSecond(), 0.0);
    QVERIFY(profiles.setWidgetVisible(QStringLiteral("fps"), true));
    QTRY_VERIFY(map->measureFrameRate());
    QTRY_VERIFY(item(QStringLiteral("mapWidget-fps")));
    map->restoreMaps({}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(!map->mapAvailable());
    QTRY_VERIFY(!item(QStringLiteral("mapWidget-dev_zoom_level"))
                || !item(QStringLiteral("mapWidget-dev_zoom_level"))->isVisible());
    QTRY_VERIFY(!map->measureFrameRate());
    QTRY_COMPARE(map->framesPerSecond(), 0.0);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    QTRY_VERIFY(item(QStringLiteral("mapWidget-dev_zoom_level")));
    QTRY_VERIFY(zoomLabel().startsWith(QStringLiteral("Map scale · 1 : ")));
    profiles.resetWidgets();
    QVERIFY(!zoomScale(profiles));
    QCOMPARE(averageWidget().value(QStringLiteral("placement")).toString(), QStringLiteral("right"));
}
