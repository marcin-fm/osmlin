#include <OsmAndCore/QtExtensions.h>

#include "settings/ApplicationProfiles.h"
#include "tracks/LiveMonitoring.h"
#include <QAccessible>
#include "location/MapLocation.h"
#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "tracks/TrackRecorder.h"

#include <QHostAddress>
#include <QInputMethodEvent>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QUrlQuery>
#include <QtTest>

using namespace MapViewTestSupport;

namespace {

class MonitoringServer : public QTcpServer
{
public:
    MonitoringServer()
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (auto *socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, this, [this, socket, header = QByteArray{}]() mutable {
                    header += socket->readAll();
                    if (!header.contains("\r\n\r\n"))
                        return;
                    requests.append(QUrl::fromEncoded(header.split('\n').value(0).split(' ').value(1)));
                    socket->write(response);
                    socket->disconnectFromHost();
                });
            }
        });
    }

    QString urlTemplate() const
    {
        return QStringLiteral("http://127.0.0.1:%1/{0}?lon={1}&time={2}&accuracy={3}&altitude={4}"
                              "&speed={5}&bearing={6}&arrival={7}&stop={8}&distance={9}"
                              "&stop_distance={10}&battery={11}").arg(serverPort());
    }

    QByteArray response = "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
    QList<QUrl> requests;
};

QGeoPositionInfo locationAt(int seconds, double longitude = 24.15)
{
    QGeoPositionInfo fix(QGeoCoordinate(56.92, longitude, 35),
                         QDateTime::fromMSecsSinceEpoch(1000LL * seconds, QTimeZone::UTC));
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 20);
    fix.setAttribute(QGeoPositionInfo::GroundSpeed, 2.5);
    fix.setAttribute(QGeoPositionInfo::Direction, 90);
    return fix;
}

} // namespace

void MapViewTest::sendsLiveMonitoringSamples()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    qint64 now = 20000;
    LiveMonitoring monitoring(settings, profiles, [&now] { return now; });
    MonitoringServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));

    QVERIFY(!monitoring.enabled());
    const auto templateUrl = server.urlTemplate();
    QVERIFY(!monitoring.setOptions(true, QStringLiteral("https://{0}.example.org/"), 5, 900));
    QVERIFY(!monitoring.setOptions(true, templateUrl + QStringLiteral("&unknown={12}"), 5, 900));
    QVERIFY(!monitoring.setOptions(true, templateUrl, -1, 900));
    QVERIFY(monitoring.setOptions(true, templateUrl, 5, 900));
    monitoring.reportFix(locationAt(10), 50, {});
    QCOMPARE(server.requests.size(), 0);
    monitoring.setRecording(true);
    const LiveMonitoring::Navigation route{180000, 100000, 1234, 555, 77, true};
    now = 5000;
    monitoring.reportFix(locationAt(10), 50, route);
    now = 20000;
    monitoring.reportFix(locationAt(11), 50, route);
    QTRY_COMPARE(server.requests.size(), 1);
    QCOMPARE(server.requests.first().path(), QStringLiteral("/56.92"));
    const QUrlQuery query(server.requests.first());
    for (const auto &[key, value] : QList<std::pair<QString, QString>>{
             {"lon", "24.15"}, {"time", "20000"}, {"accuracy", "20"}, {"altitude", "35"},
             {"speed", "2.5"}, {"bearing", "90"}, {"arrival", "200000"}, {"stop", "120000"},
             {"distance", "1234"}, {"stop_distance", "555"}, {"battery", "77"}})
        QCOMPARE(query.queryItemValue(key), value);

    now = 23000;
    monitoring.reportFix(locationAt(23, 24.16), 50, {});
    now = 25000;
    monitoring.reportFix(locationAt(25, 24.16), 50, {});
    now = 25001;
    monitoring.reportFix(locationAt(25), 50, {});
    now = 26000;
    monitoring.reportFix(locationAt(26, 24.16), 50, {});
    QTRY_COMPARE(server.requests.size(), 2);
    QCOMPARE(QUrlQuery(server.requests.last()).queryItemValue(QStringLiteral("time")), QStringLiteral("26000"));
    now = 20000;
    monitoring.reportFix(locationAt(100, 24.17), 50, route);
    now = 31000;
    monitoring.reportFix(locationAt(100, 24.17), 50, route);
    QCOMPARE(server.requests.size(), 2);
    now = 31001;
    monitoring.reportFix(locationAt(1, 24.17), 50, route);
    QTRY_COMPARE(server.requests.size(), 3);
    const QUrlQuery rollbackQuery(server.requests.last());
    QCOMPARE(rollbackQuery.queryItemValue(QStringLiteral("time")), QStringLiteral("31001"));
    QCOMPARE(rollbackQuery.queryItemValue(QStringLiteral("arrival")), QStringLiteral("211001"));
    QCOMPARE(rollbackQuery.queryItemValue(QStringLiteral("stop")), QStringLiteral("131001"));
    now = 37000;
    monitoring.reportFix(locationAt(1, 24.18), 50, {0, 0, 1, 1, 77, true});
    QTRY_COMPARE(server.requests.size(), 4);
    QCOMPARE(QUrlQuery(server.requests.last()).queryItemValue(QStringLiteral("arrival")), QStringLiteral("37000"));
    now = 43001;
    QGeoPositionInfo equatorFix(QGeoCoordinate(0, 0), locationAt(32).timestamp());
    LiveMonitoring::Navigation marker;
    marker.remainingDistance = LiveMonitoring::distanceToMarker(equatorFix.coordinate(), QGeoCoordinate(0, 1));
    monitoring.reportFix(equatorFix, 0, marker);
    QTRY_COMPARE(server.requests.size(), 5);
    const QUrlQuery markerQuery(server.requests.last());
    QCOMPARE(markerQuery.queryItemValue(QStringLiteral("distance")), QStringLiteral("111226"));
    QCOMPARE(markerQuery.queryItemValue(QStringLiteral("stop_distance")), QStringLiteral("0"));
    QCOMPARE(LiveMonitoring::distanceToMarker(equatorFix.coordinate(), {}), 0);
    QCOMPARE(LiveMonitoring::distanceToMarker(equatorFix.coordinate(), equatorFix.coordinate()), 0);

    const auto originalProfile = profiles.active();
    const auto anotherProfile = originalProfile == QStringLiteral("car")
        ? QStringLiteral("bicycle") : QStringLiteral("car");
    QVERIFY(profiles.setAvailable(anotherProfile, true));
    profiles.setActive(anotherProfile);
    QCOMPARE(profiles.active(), anotherProfile);
    QVERIFY(!monitoring.enabled());
    profiles.setActive(originalProfile);
    QVERIFY(monitoring.enabled());
    QCOMPARE(monitoring.urlTemplate(), templateUrl);

    QVERIFY(monitoring.setOptions(true, templateUrl, 0, 900));
    QCOMPARE(monitoring.interval(), 0);
    profiles.setActive(anotherProfile);
    profiles.setActive(originalProfile);
    QCOMPARE(monitoring.interval(), 0);
    QVERIFY(monitoring.enabled());
    now = 46000;
    monitoring.reportFix(locationAt(100), 0, {});
    QTRY_COMPARE(server.requests.size(), 6);
    monitoring.reportFix(locationAt(101), 0, {});
    QTest::qWait(100);
    QCOMPARE(server.requests.size(), 6);
    now = 46001;
    monitoring.reportFix(locationAt(101), 0, {});
    QTRY_COMPARE(server.requests.size(), 7);
    QCOMPARE(QUrlQuery(server.requests.last()).queryItemValue(QStringLiteral("time")), QStringLiteral("46001"));
}

void MapViewTest::retriesLiveMonitoringSamples()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    qint64 now = 10000;
    LiveMonitoring monitoring(settings, profiles, [&now] { return now; });
    MonitoringServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    MapLocation location(new TestPositionSource);
    TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("recording.sqlite")),
                           &settings, &profiles);
    recorder.start();
    QCOMPARE(recorder.state(), TrackRecorder::Recording);
    const auto reportFix = [&](const QGeoPositionInfo &fix) {
        if (monitoring.acceptsFix(fix, recorder))
            monitoring.reportFix(fix, recorder.minimumDistance(), {});
    };
    server.response = "HTTP/1.1 302 Found\r\nLocation: /redirected\r\nConnection: close\r\n\r\n";
    QVERIFY(monitoring.setOptions(true, server.urlTemplate(), 5, 900));
    monitoring.setRecording(true);
    reportFix(locationAt(10));
    QTRY_VERIFY(!monitoring.error().isEmpty());
    QCOMPARE(server.requests.size(), 1);
    server.response = "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
    now = 16000;
    auto rejectedFix = locationAt(20, 24.16);
    rejectedFix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1000);
    QVERIFY(!recorder.passesQualityFilters(rejectedFix));
    reportFix(rejectedFix);
    QTRY_VERIFY(monitoring.error().isEmpty());
    QCOMPARE(server.requests.size(), 2);
    QCOMPARE(server.requests.first(), server.requests.last());

    QVERIFY(monitoring.setOptions(true, server.urlTemplate(), 5, 1));
    server.response = "HTTP/1.1 503 Service Unavailable\r\nConnection: close\r\n\r\n";
    now = 15001;
    monitoring.reportFix(locationAt(15), 0, {});
    QTRY_VERIFY(!monitoring.error().isEmpty());
    QCOMPARE(server.requests.size(), 3);
    QTest::qWait(1100);
    server.response = "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
    now = 20002;
    monitoring.reportFix(locationAt(20), 0, {});
    QTRY_VERIFY(monitoring.error().isEmpty());
    QCOMPARE(server.requests.size(), 4);
    QCOMPARE(QUrlQuery(server.requests.last()).queryItemValue(QStringLiteral("time")), QStringLiteral("20002"));

    server.response = "HTTP/1.1 503 Service Unavailable\r\nConnection: close\r\n\r\n";
    now = 25003;
    monitoring.reportFix(locationAt(25), 0, {});
    QTRY_VERIFY(!monitoring.error().isEmpty());
    monitoring.setRecording(false);
    now = 30000;
    monitoring.reportFix(locationAt(30), 0, {});
    QCOMPARE(server.requests.size(), 5);
    monitoring.setRecording(true);
    server.response = "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
    now = 35000;
    monitoring.reportFix(locationAt(35), 0, {});
    QTRY_VERIFY(monitoring.error().isEmpty());
    QCOMPARE(server.requests.size(), 6);
    QCOMPARE(QUrlQuery(server.requests.last()).queryItemValue(QStringLiteral("time")), QStringLiteral("35000"));
}

void MapViewTest::configuresLiveMonitoringWithTouch()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    LiveMonitoring monitoring(settings, profiles);
    Tracks tracks(directory.filePath(QStringLiteral("tracks")));
    MapLocation location(new TestPositionSource);
    TrackRecorder recorder(tracks, location, directory.filePath(QStringLiteral("recording.sqlite")),
                           &settings, &profiles);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("width"), 390}, {QStringLiteral("height"), 720},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("recorder"), QVariant::fromValue(&recorder)},
                                 {QStringLiteral("liveMonitoring"), QVariant::fromValue(&monitoring)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window);
    QVERIFY(QTest::qWaitForWindowExposed(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("recordAction"));
    QVERIFY(action);
    QVERIFY(QMetaObject::invokeMethod(action, "trigger"));
    auto *touch = QTest::createTouchDevice();
    const auto tap = [window, touch](const QString &name) {
        auto *item = sceneItem(window->contentItem(), name);
        QVERIFY(item && item->isVisible());
        const auto position = sceneCenter(item);
        QVERIFY(window->contentItem()->contains(position));
        QTest::touchEvent(window, touch).press(0, position, window);
        QTest::touchEvent(window, touch).release(0, position, window);
    };
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("liveMonitoringOptions")));
    window->grabWindow();
    tap(QStringLiteral("liveMonitoringOptions"));
    QTRY_VERIFY(sceneItem(window->contentItem(), QStringLiteral("liveMonitoringUrl")));
    for (const auto &[name, expected] : {
             std::pair{"liveMonitoringInterval", "Send interval (seconds)"},
             std::pair{"liveMonitoringMaximumAge", "Discard unsent locations after (seconds)"}}) {
        auto *control = sceneItem(window->contentItem(), QString::fromLatin1(name));
        QVERIFY(control);
        auto *accessible = QAccessible::queryAccessibleInterface(control);
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name), QString::fromLatin1(expected));
        QCOMPARE(accessible->role(), QAccessible::SpinBox);
    }
    window->grabWindow();
    tap(QStringLiteral("enableLiveMonitoring"));
    tap(QStringLiteral("applyLiveMonitoring"));
    QTRY_VERIFY(!monitoring.error().isEmpty());
    auto *error = sceneItem(window->contentItem(), QStringLiteral("liveMonitoringError"));
    QTRY_VERIFY(error && error->isVisible());
    auto *accessibleError = QAccessible::queryAccessibleInterface(error);
    QVERIFY(accessibleError);
    QCOMPARE(accessibleError->role(), QAccessible::AlertMessage);
    QCOMPARE(accessibleError->text(QAccessible::Name), monitoring.error());
    QVERIFY(!monitoring.enabled());
    const auto endpoint = QStringLiteral("https://example.org/track?lat={0}&lon={1}");
    tap(QStringLiteral("liveMonitoringUrl"));
    auto *url = sceneItem(window->contentItem(), QStringLiteral("liveMonitoringUrl"));
    QTRY_VERIFY(url->hasActiveFocus());
    QInputMethodEvent input;
    input.setCommitString(endpoint);
    QCoreApplication::sendEvent(url, &input);
    QCOMPARE(url->property("text").toString(), endpoint);
    auto *intervalControl = sceneItem(window->contentItem(), QStringLiteral("liveMonitoringInterval"));
    QVERIFY(intervalControl);
    QCOMPARE(intervalControl->property("from").toInt(), 0);
    intervalControl->forceActiveFocus();
    QCOMPARE(intervalControl->property("value").toInt(), 5);
    for (int step = 0; step < 5; ++step)
        QTest::keyClick(window, Qt::Key_Down);
    QTRY_COMPARE(intervalControl->property("value").toInt(), 0);
    saveScreenshot(window, QStringLiteral("phone-live-monitoring.png"));
    tap(QStringLiteral("applyLiveMonitoring"));
    QTRY_VERIFY(monitoring.enabled());
    QCOMPARE(monitoring.urlTemplate(), endpoint);
    QCOMPARE(monitoring.interval(), 0);
    QCOMPARE(recorder.state(), TrackRecorder::Idle);
}
