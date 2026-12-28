#include <OsmAndCore/QtExtensions.h>

#include "settings/ApplicationProfiles.h"
#include "map/MapView.h"
#include "LocationTest.h"
#include "location/SatelliteStatus.h"
#include "mapview/CheckedTouch.h"
#include "mapview/MainWindow.h"
#include "mapview/TestSupport.h"

#include <QGeoSatelliteInfoSource>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

namespace {

class FixtureSatelliteSource : public QGeoSatelliteInfoSource
{
public:
    FixtureSatelliteSource() : QGeoSatelliteInfoSource(nullptr) {}

    int minimumUpdateInterval() const override { return 100; }
    Error error() const override { return NoError; }
    void startUpdates() override { running = true; }
    void stopUpdates() override { running = false; }
    void requestUpdate(int) override {}

    bool running = false;
};

} // namespace

static void enableSatelliteWidget(QQuickWindow *window)
{
    using namespace MapViewTestSupport;
    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    const auto tap = [&, touch = QTest::createTouchDevice()](const char *name) {
        const auto ready = [&] {
            auto *control = item(name);
            return control && control->isVisible() && control->isEnabled();
        };
        if (!QTest::qWaitFor(ready) || window->grabWindow().isNull() || !ready())
            return false;
        revealControl(item(name));
        return ready() && CheckedTouch::tapControl(window, touch, item(name));
    };
    auto *action = window->findChild<QObject *>(QStringLiteral("profilesAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    QVERIFY(layersReady(window));
    QVERIFY(tap("configureMapWidgets"));
    QVERIFY(layersReady(window));
    QTRY_VERIFY(item("widgetsPage"));
    auto *scroll = qobject_cast<QQuickItem *>(
        item("widgetsPage")->property("flickable").value<QObject *>());
    QVERIFY(scroll);
    auto *content = scroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(content);
    auto *toggle = item("showWidget-gps_info");
    QVERIFY(toggle);
    QVERIFY(!window->grabWindow().isNull());
    const auto origin = scroll->property("originY").toReal();
    const auto overflow = qMax(0.0, scroll->property("contentHeight").toReal() - scroll->height());
    const auto targetY = toggle->mapToItem(content, QPointF(0, toggle->height() / 2)).y();
    QVERIFY(scroll->setProperty("contentY", qBound(origin, targetY - scroll->height() / 2, origin + overflow)));
    QTRY_VERIFY(scroll->contains(scroll->mapFromScene(sceneCenter(toggle))));
    QVERIFY(tap("showWidget-gps_info"));
    QTRY_VERIFY(item("showWidget-gps_info") && item("showWidget-gps_info")->property("checked").toBool());
    QVERIFY(QMetaObject::invokeMethod(item("widgetsPage"), "closeRequested"));
    QVERIFY(layersReady(window));
    QVERIFY(QMetaObject::invokeMethod(item("profilesPage"), "closeRequested"));
    QVERIFY(layersReady(window));
}

void LocationTest::showsSatelliteStatusWithTouch()
{
    using namespace MapViewTestSupport;
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("satellites.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    auto *source = new FixtureSatelliteSource;
    SatelliteStatus status(source);
    QQmlApplicationEngine engine;
    auto *window = loadMainWindow(engine, {{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                           {QStringLiteral("profiles"), QVariant::fromValue(&profiles)},
                                           {QStringLiteral("satelliteStatus"), QVariant::fromValue(&status)}},
                                  MainWindowReady::Exposed);
    QVERIFY(window);
    auto *map = window->findChild<MapView *>();
    QVERIFY(map);
    map->restoreMaps({QUrl::fromLocalFile(QStringLiteral(OSMLIN_TEST_MAP))}, {24.159547, 56.92607}, 16);
    QTRY_VERIFY(map->mapAvailable());
    QVERIFY(!source->running);

    const auto item = [window](const char *name) {
        return sceneItem(window->contentItem(), QString::fromLatin1(name));
    };
    enableSatelliteWidget(window);
    if (QTest::currentTestFailed())
        return;
    QTRY_VERIFY(source->running);
    QCOMPARE(status.used(), -1);
    QCOMPARE(status.inView(), -1);
    emit source->satellitesInViewUpdated(QList<QGeoSatelliteInfo>(7));
    emit source->satellitesInUseUpdated(QList<QGeoSatelliteInfo>(3));
    QCOMPARE(status.used(), 3);
    QCOMPARE(status.inView(), 7);
    QTRY_VERIFY(item("mapWidget-gps_info") && item("mapWidget-gps_info")->isVisible());
    QTRY_VERIFY(item("mapWidget-gps_info")->property("text").toString().endsWith(QStringLiteral("3/7")));
    saveScreenshot(window, QStringLiteral("phone-gps-widget.png"));
    emit source->errorOccurred(QGeoSatelliteInfoSource::AccessError);
    QCOMPARE(status.used(), -1);
    QCOMPARE(status.inView(), -1);
    QTRY_VERIFY(item("mapWidget-gps_info")->property("text").toString().endsWith(QStringLiteral("?/?")));
    emit source->errorOccurred(QGeoSatelliteInfoSource::NoError);
    QCOMPARE(status.used(), -1);
    QCOMPARE(status.inView(), -1);
    emit source->satellitesInUseUpdated(QList<QGeoSatelliteInfo>(2));
    QCOMPARE(status.used(), 2);
    QCOMPARE(status.inView(), -1);
    emit source->satellitesInViewUpdated(QList<QGeoSatelliteInfo>(5));
    QCOMPARE(status.used(), 2);
    QCOMPARE(status.inView(), 5);
    QTRY_VERIFY(item("mapWidget-gps_info")->property("text").toString().endsWith(QStringLiteral("2/5")));
    emit source->satellitesInUseUpdated({});
    emit source->satellitesInViewUpdated({});
    QCOMPARE(status.used(), 0);
    QCOMPARE(status.inView(), 0);
    QTRY_VERIFY(item("mapWidget-gps_info")->property("text").toString().endsWith(QStringLiteral("0/0")));
    emit source->errorOccurred(QGeoSatelliteInfoSource::ClosedError);
    QCOMPARE(status.used(), -1);
    QCOMPARE(status.inView(), -1);
    status.setEnabled(false);
    QVERIFY(!source->running);
    QCOMPARE(status.used(), -1);
    QCOMPARE(status.inView(), -1);
    emit source->satellitesInUseUpdated(QList<QGeoSatelliteInfo>(4));
    emit source->satellitesInViewUpdated(QList<QGeoSatelliteInfo>(8));
    QCOMPARE(status.used(), -1);
    QCOMPARE(status.inView(), -1);
    status.setEnabled(true);
    QVERIFY(source->running);
    emit source->satellitesInUseUpdated(QList<QGeoSatelliteInfo>(1));
    emit source->satellitesInViewUpdated(QList<QGeoSatelliteInfo>(4));
    QCOMPARE(status.used(), 1);
    QCOMPARE(status.inView(), 4);
    const auto previousProfile = profiles.active();
    QVERIFY(profiles.setAvailable(QStringLiteral("car"), true));
    profiles.setActive(previousProfile == QStringLiteral("car") ? QStringLiteral("default") : QStringLiteral("car"));
    QTRY_VERIFY(!source->running);
    emit source->satellitesInUseUpdated(QList<QGeoSatelliteInfo>(3));
    QCOMPARE(status.used(), -1);
}
