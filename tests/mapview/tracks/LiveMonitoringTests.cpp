#include <OsmAndCore/QtExtensions.h>

#include "TrackRecordingFilterTest.h"
#include "settings/ApplicationProfiles.h"
#include "tracks/recording/LiveMonitoring.h"
#include <QAccessible>
#include "location/MapLocation.h"
#include "MapViewTest.h"
#include "mapview/TestSupport.h"
#include "mapview/CheckedTouch.h"
#include "mapview/location/TestPositionSource.h"
#include "tracks/recording/TrackRecorder.h"

#include <QHostAddress>
#include <QInputMethodEvent>
#include <QQmlApplicationEngine>
#include <QPointer>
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
                    if (holdResponse) {
                        heldSocket = socket;
                        return;
                    }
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
    bool holdResponse = false;
    QPointer<QTcpSocket> heldSocket;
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

void MapViewTest::admitsFirstLiveMonitoringSampleAfterInterval()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    qint64 now = 4999;
    qint64 elapsed = 0;
    LiveMonitoring monitoring(settings, profiles, [&now] { return now; }, [&elapsed] { return elapsed; });
    MonitoringServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QVERIFY(monitoring.setOptions(true, server.urlTemplate(), 5, 900));
    monitoring.setRecording(true);

    // Each fix is valid and there is no previous admitted point.
    monitoring.reportFix(locationAt(10, 24.15), 50, {});
    QTest::qWait(150);
    QCOMPARE(server.requests.size(), 0);
    now = 5000;
    monitoring.reportFix(locationAt(11, 24.16), 50, {});
    QTest::qWait(150);
    QCOMPARE(server.requests.size(), 0);
    now = 5001;
    monitoring.reportFix(locationAt(12, 24.17), 50, {});
    QTRY_COMPARE(server.requests.size(), 1);
    const QUrlQuery query(server.requests.first());
    QCOMPARE(query.queryItemValue(QStringLiteral("time")), QStringLiteral("5001"));
    QCOMPARE(query.queryItemValue(QStringLiteral("lon")), QStringLiteral("24.17"));
    QTest::qWait(150);
    QCOMPARE(server.requests.size(), 1);
}

void MapViewTest::expiresLiveMonitoringSamplesAtBoundary()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    qint64 now = 20000;
    qint64 elapsed = 0;
    LiveMonitoring monitoring(settings, profiles, [&now] { return now; }, [&elapsed] { return elapsed; });
    MonitoringServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QVERIFY(monitoring.setOptions(true, server.urlTemplate(), 5, 1));
    monitoring.setRecording(true);
    server.response = "HTTP/1.1 503 Service Unavailable\r\nConnection: close\r\n\r\n";
    monitoring.reportFix(locationAt(10), 0, {});
    QTRY_COMPARE(server.requests.size(), 1);
    QTRY_VERIFY(!monitoring.error().isEmpty());

    elapsed = 1000;
    server.response = "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
    monitoring.reportFix(locationAt(11, 24.16), 0, {});
    QTRY_COMPARE(server.requests.size(), 2);
    QTRY_VERIFY(monitoring.error().isEmpty());
    QCOMPARE(server.requests.at(1), server.requests.at(0));

    elapsed = 6000;
    now = 26000;
    server.response = "HTTP/1.1 503 Service Unavailable\r\nConnection: close\r\n\r\n";
    monitoring.reportFix(locationAt(12, 24.17), 0, {});
    QTRY_COMPARE(server.requests.size(), 3);
    QTRY_VERIFY(!monitoring.error().isEmpty());
    elapsed = 7001;
    server.response = "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
    monitoring.reportFix(locationAt(13, 24.18), 0, {});
    QTest::qWait(200);
    QCOMPARE(server.requests.size(), 3);
    elapsed = 11002;
    now = 32000;
    monitoring.reportFix(locationAt(14, 24.19), 0, {});
    QTRY_COMPARE(server.requests.size(), 4);
    QCOMPARE(QUrlQuery(server.requests.last()).queryItemValue(QStringLiteral("lon")), QStringLiteral("24.19"));
    QTRY_VERIFY(monitoring.error().isEmpty());
}

void TrackRecordingFilterTest::samplesAcrossWallClockJumps()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    qint64 now = 20000;
    qint64 elapsed = 0;
    LiveMonitoring monitoring(settings, profiles, [&now] { return now; }, [&elapsed] { return elapsed; });
    MonitoringServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));

    QVERIFY(monitoring.setOptions(true, server.urlTemplate(), 5, 900));
    monitoring.setRecording(true);
    LiveMonitoring::Navigation route;
    route.batteryLevel = 77;
    route.setRoute(180, 99.9996, 1234, 554.6);
    monitoring.reportFix(locationAt(11), 50, route);
    QTRY_COMPARE(server.requests.size(), 1);
    now = 3023000; // A forward wall-clock jump must not bypass the interval.
    elapsed = 3000;
    monitoring.reportFix(locationAt(23, 24.16), 50, {});
    now = 25000;
    elapsed = 5000;
    monitoring.reportFix(locationAt(25, 24.16), 50, {});
    now = 25001;
    elapsed = 5001;
    monitoring.reportFix(locationAt(25), 50, {});
    now = 26000;
    elapsed = 6000;
    monitoring.reportFix(locationAt(26, 24.16), 50, {});
    QTRY_COMPARE(server.requests.size(), 2);
    QCOMPARE(QUrlQuery(server.requests.last()).queryItemValue(QStringLiteral("time")), QStringLiteral("26000"));
    now = 1000; // A rollback must not suppress a sample past the elapsed interval.
    elapsed = 11000;
    monitoring.reportFix(locationAt(100, 24.19), 50, route);
    QCOMPARE(server.requests.size(), 2);
    elapsed = 11001;
    monitoring.reportFix(locationAt(1, 24.17), 50, route);
    QTRY_COMPARE(server.requests.size(), 3);
    const QUrlQuery rollbackQuery(server.requests.last());
    QCOMPARE(rollbackQuery.queryItemValue(QStringLiteral("lon")), QStringLiteral("24.17"));
    QCOMPARE(rollbackQuery.queryItemValue(QStringLiteral("time")), QStringLiteral("1000"));
    QCOMPARE(rollbackQuery.queryItemValue(QStringLiteral("arrival")), QStringLiteral("181000"));
    QCOMPARE(rollbackQuery.queryItemValue(QStringLiteral("stop")), QStringLiteral("101000"));
}

void MapViewTest::sendsLiveMonitoringSamples()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    qint64 now = 20000;
    qint64 elapsed = 0;
    LiveMonitoring monitoring(settings, profiles, [&now] { return now; }, [&elapsed] { return elapsed; });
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
    LiveMonitoring::Navigation route;
    route.batteryLevel = 77;
    route.setRoute(179.9996, 0, 1233.6, -1);
    QVERIFY(route.hasRoute);
    QCOMPARE(route.arrivalDuration, 180000);
    QCOMPARE(route.nextStopDuration, route.arrivalDuration);
    QCOMPARE(route.remainingDistance, 1234);
    QCOMPARE(route.nextStopDistance, route.remainingDistance);
    route.setRoute(180, 99.9996, 1234, 554.6);
    QCOMPARE(route.nextStopDuration, 100000);
    QCOMPARE(route.nextStopDistance, 555);
    QCOMPARE(route.batteryLevel, 77);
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

    now = 37000;
    elapsed = 17000;
    monitoring.reportFix(locationAt(1, 24.18), 50, {0, 0, 1, 1, 77, true});
    QTRY_COMPARE(server.requests.size(), 2);
    QCOMPARE(QUrlQuery(server.requests.last()).queryItemValue(QStringLiteral("arrival")), QStringLiteral("37000"));
    now = 43001;
    elapsed = 23001;
    const QGeoPositionInfo equatorFix(QGeoCoordinate(0, 0), locationAt(32).timestamp());
    LiveMonitoring::Navigation marker;
    marker.remainingDistance = LiveMonitoring::distanceToMarker(equatorFix.coordinate(), QGeoCoordinate(0, 1));
    monitoring.reportFix(equatorFix, 0, marker);
    QTRY_COMPARE(server.requests.size(), 3);
    const QUrlQuery markerQuery(server.requests.last());
    QCOMPARE(markerQuery.queryItemValue(QStringLiteral("distance")), QStringLiteral("111226"));
    QCOMPARE(markerQuery.queryItemValue(QStringLiteral("arrival")), QStringLiteral("0"));
    QCOMPARE(markerQuery.queryItemValue(QStringLiteral("stop")), QStringLiteral("0"));
    QCOMPARE(markerQuery.queryItemValue(QStringLiteral("stop_distance")), QStringLiteral("0"));
    QCOMPARE(LiveMonitoring::distanceToMarker(equatorFix.coordinate(), {}), 0);
    QCOMPARE(LiveMonitoring::distanceToMarker(equatorFix.coordinate(), equatorFix.coordinate()), 0);
    QGeoPositionInfo precise(QGeoCoordinate(-12.34567894, 0.00000014, 35),
                             QDateTime::fromMSecsSinceEpoch(32000, QTimeZone::UTC));
    now = 49002;
    elapsed = 29002;
    monitoring.reportFix(precise, 0, route);
    QTRY_COMPARE(server.requests.size(), 4);
    QCOMPARE(server.requests.last().path(), QStringLiteral("/-12.3456789"));
    QCOMPARE(QUrlQuery(server.requests.last()).queryItemValue(QStringLiteral("lon")), QStringLiteral("0.0000001"));

    QGeoPositionInfo whole(QGeoCoordinate(1, -2, 35),
                           QDateTime::fromMSecsSinceEpoch(40000, QTimeZone::UTC));
    now = 55003;
    elapsed = 35003;
    monitoring.reportFix(whole, 0, route);
    QTRY_COMPARE(server.requests.size(), 5);
    QCOMPARE(server.requests.last().path(), QStringLiteral("/1.00"));
    QCOMPARE(QUrlQuery(server.requests.last()).queryItemValue(QStringLiteral("lon")), QStringLiteral("-2.00"));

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
    now = 58000;
    monitoring.reportFix(locationAt(100), 0, {});
    QTRY_COMPARE(server.requests.size(), 6);
    monitoring.reportFix(locationAt(101), 0, {});
    QTest::qWait(100);
    QCOMPARE(server.requests.size(), 6);
    now = 58001;
    ++elapsed;
    monitoring.reportFix(locationAt(101), 0, {});
    QTRY_COMPARE(server.requests.size(), 7);
    QCOMPARE(QUrlQuery(server.requests.last()).queryItemValue(QStringLiteral("time")), QStringLiteral("58001"));
}

void MapViewTest::retriesLiveMonitoringSamples()
{
    const QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QSettings settings(directory.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles profiles(settings);
    qint64 now = 10000;
    qint64 elapsed = 0;
    LiveMonitoring monitoring(settings, profiles, [&now] { return now; }, [&elapsed] { return elapsed; });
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
    server.holdResponse = true;
    server.response = "HTTP/1.1 302 Found\r\nLocation: /redirected\r\nConnection: close\r\n\r\n";
    QVERIFY(monitoring.setOptions(true, server.urlTemplate(), 5, 900));
    monitoring.setRecording(true);
    reportFix(locationAt(10, 24.15));
    QTRY_VERIFY(server.heldSocket);
    QCOMPARE(server.requests.size(), 1);
    now = 16000;
    elapsed = 6000;
    reportFix(locationAt(16, 24.16));
    QCOMPARE(server.requests.size(), 1);
    server.holdResponse = false;
    server.heldSocket->write(server.response);
    server.heldSocket->disconnectFromHost();
    QTRY_VERIFY(!monitoring.error().isEmpty());
    server.response = "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
    now = 22000;
    elapsed = 12000;
    auto rejectedFix = locationAt(22, 24.18);
    rejectedFix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1000);
    QVERIFY(!recorder.passesQualityFilters(rejectedFix));
    reportFix(rejectedFix);
    QTRY_VERIFY(monitoring.error().isEmpty());
    QTRY_COMPARE(server.requests.size(), 3);
    QCOMPARE(server.requests.at(0), server.requests.at(1));
    QCOMPARE(QUrlQuery(server.requests.at(1)).queryItemValue(QStringLiteral("time")), QStringLiteral("10000"));
    QCOMPARE(QUrlQuery(server.requests.at(2)).queryItemValue(QStringLiteral("time")), QStringLiteral("16000"));
    // Let an incorrectly enqueued rejected fix follow the successful retry.
    QTest::qWait(200);
    QCOMPARE(server.requests.size(), 3);

    QVERIFY(monitoring.setOptions(true, server.urlTemplate(), 5, 1));
    server.response = "HTTP/1.1 503 Service Unavailable\r\nConnection: close\r\n\r\n";
    now = 25001;
    elapsed = 15001;
    reportFix(locationAt(25));
    QTRY_VERIFY(!monitoring.error().isEmpty());
    QCOMPARE(server.requests.size(), 4);
    server.response = "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
    // A long suspend expires the failed sample and the sampling interval,
    // even if the wall clock rolls back before the next fix.
    now = 24000;
    elapsed += 8 * 60 * 60 * 1000;
    reportFix(locationAt(30));
    QTRY_VERIFY(monitoring.error().isEmpty());
    QCOMPARE(server.requests.size(), 5);
    QCOMPARE(QUrlQuery(server.requests.last()).queryItemValue(QStringLiteral("time")), QStringLiteral("24000"));

    server.response = "HTTP/1.1 503 Service Unavailable\r\nConnection: close\r\n\r\n";
    now = 35003;
    elapsed += 5001;
    reportFix(locationAt(35));
    QTRY_VERIFY(!monitoring.error().isEmpty());
    monitoring.setRecording(false);
    now = 40000;
    reportFix(locationAt(40));
    QCOMPARE(server.requests.size(), 6);
    monitoring.setRecording(true);
    server.response = "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
    now = 45000;
    reportFix(locationAt(45));
    QTRY_VERIFY(monitoring.error().isEmpty());
    QCOMPARE(server.requests.size(), 7);
    QCOMPARE(QUrlQuery(server.requests.last()).queryItemValue(QStringLiteral("time")), QStringLiteral("45000"));
}

namespace {
enum Transition { StopRecording, DisableMonitoring, ChangeEndpoint, ChangeProfile };

void verifyDiscardedSamples(Transition transition)
{
    // A transition must discard queued coordinates and abort the outstanding request,
    // rather than sending old samples to a new endpoint or profile.
    QTemporaryDir isolated;
    QVERIFY(isolated.isValid());
    QSettings isolatedSettings(isolated.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    ApplicationProfiles isolatedProfiles(isolatedSettings);
    qint64 elapsed = 0;
    LiveMonitoring live(isolatedSettings, isolatedProfiles, {}, [&elapsed] { return elapsed; });
    MonitoringServer oldServer;
    MonitoringServer newServer;
    QVERIFY(oldServer.listen(QHostAddress::LocalHost));
    QVERIFY(newServer.listen(QHostAddress::LocalHost));
    const auto original = isolatedProfiles.active();
    const auto other = original == QStringLiteral("car") ? QStringLiteral("bicycle") : QStringLiteral("car");
    if (transition == ChangeProfile) {
        QVERIFY(isolatedProfiles.setAvailable(other, true));
        isolatedProfiles.setActive(other);
        QVERIFY(live.setOptions(true, newServer.urlTemplate(), 5, 900));
        isolatedProfiles.setActive(original);
    }
    oldServer.holdResponse = true;
    QVERIFY(live.setOptions(true, oldServer.urlTemplate(), 5, 900));
    live.setRecording(true);
    live.reportFix(locationAt(100), 0, {});
    QTRY_COMPARE(oldServer.requests.size(), 1);
    QVERIFY(oldServer.heldSocket);
    elapsed = 6000;
    live.reportFix(locationAt(106, 24.16), 0, {});

    switch (transition) {
    case StopRecording:
        live.setRecording(false);
        live.setRecording(true);
        break;
    case DisableMonitoring:
        QVERIFY(live.setOptions(false, oldServer.urlTemplate(), 5, 900));
        QVERIFY(live.setOptions(true, oldServer.urlTemplate(), 5, 900));
        break;
    case ChangeEndpoint:
        QVERIFY(live.setOptions(true, newServer.urlTemplate(), 5, 900));
        break;
    case ChangeProfile:
        isolatedProfiles.setActive(other);
        break;
    }
    QTRY_VERIFY(!oldServer.heldSocket || oldServer.heldSocket->state() == QAbstractSocket::UnconnectedState);
    oldServer.holdResponse = false;
    live.reportFix(locationAt(112, 24.17), 0, {});
    const bool sameEndpoint = transition == StopRecording || transition == DisableMonitoring;
    auto &destination = sameEndpoint ? oldServer : newServer;
    QTRY_COMPARE(destination.requests.size(), sameEndpoint ? 2 : 1);
    QCOMPARE(QUrlQuery(destination.requests.last()).queryItemValue(QStringLiteral("lon")), QStringLiteral("24.17"));
    // Give any incorrectly retained queued request an opportunity to follow
    // the successful fresh response before checking both destinations.
    QTest::qWait(200);
    QCOMPARE(oldServer.requests.size(), sameEndpoint ? 2 : 1);
    QCOMPARE(newServer.requests.size(), sameEndpoint ? 0 : 1);
}
}

void MapViewTest::discardsLiveMonitoringSamplesOnTransition()
{
    verifyDiscardedSamples(StopRecording);
}

void TrackRecordingFilterTest::discardsSamplesWhenMonitoringDisabled()
{
    verifyDiscardedSamples(DisableMonitoring);
}

void TrackRecordingFilterTest::discardsSamplesWhenEndpointChanges()
{
    verifyDiscardedSamples(ChangeEndpoint);
}

void TrackRecordingFilterTest::discardsSamplesWhenProfileChanges()
{
    verifyDiscardedSamples(ChangeProfile);
}

static void checkMonitoringControls(QQuickWindow *window)
{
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
}

static void setImmediateMonitoring(QQuickWindow *window)
{
    auto *intervalControl = sceneItem(window->contentItem(), QStringLiteral("liveMonitoringInterval"));
    QVERIFY(intervalControl);
    QCOMPARE(intervalControl->property("from").toInt(), 0);
    intervalControl->forceActiveFocus();
    QCOMPARE(intervalControl->property("value").toInt(), 5);
    for (int step = 0; step < 5; ++step)
        QTest::keyClick(window, Qt::Key_Down);
    QTRY_COMPARE(intervalControl->property("value").toInt(), 0);
}

void MapViewTest::scrollsLiveMonitoringWithoutSharing()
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
    engine.setInitialProperties({{QStringLiteral("width"), 640}, {QStringLiteral("height"), 240},
                                 {QStringLiteral("location"), QVariant::fromValue(&location)},
                                 {QStringLiteral("recorder"), QVariant::fromValue(&recorder)},
                                 {QStringLiteral("liveMonitoring"), QVariant::fromValue(&monitoring)}});
    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Osmlin/Main.qml")));
    QCOMPARE(engine.rootObjects().size(), 1);
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    QVERIFY(window && QTest::qWaitForWindowExposed(window));
    auto *action = window->findChild<QObject *>(QStringLiteral("recordAction"));
    QVERIFY(action && QMetaObject::invokeMethod(action, "trigger"));
    auto *touch = QTest::createTouchDevice();
    const auto item = [window](const char *name) { return sceneItem(window->contentItem(), QString::fromLatin1(name)); };
    QTRY_VERIFY(item("liveMonitoringOptions"));
    QVERIFY(CheckedTouch::tapControl(window, touch, item("liveMonitoringOptions")));
    QTRY_VERIFY(item("liveMonitoringScroll") && item("liveMonitoringMaximumAge"));
    auto *dialog = window->findChild<QObject *>(QStringLiteral("liveMonitoringDialog"));
    QVERIFY(dialog);
    auto *scroll = item("liveMonitoringScroll");
    auto *flick = scroll->property("contentItem").value<QQuickItem *>();
    QVERIFY(flick);
    QTRY_VERIFY(flick->property("contentHeight").toReal() > flick->height());
    QPointF center;
    auto *apply = item("applyLiveMonitoring");
    QVERIFY(CheckedTouch::centerVisibleThroughClips(apply, center));
    QVERIFY(window->contentItem()->contains(apply->mapToScene({apply->width(), apply->height()})));
    for (int attempt = 0; attempt < 8 && !flick->property("atYEnd").toBool(); ++attempt) {
        const auto start = flick->mapToScene({flick->width() * 0.9, flick->height() * 0.8}).toPoint();
        const auto end = flick->mapToScene({flick->width() * 0.9, flick->height() * 0.2}).toPoint();
        QTest::touchEvent(window, touch).press(0, start, window);
        for (int step = 1; step <= 10; ++step) {
            QTest::qWait(20);
            QTest::touchEvent(window, touch).move(0, start + (end - start) * step / 10, window);
        }
        QTest::touchEvent(window, touch).release(0, end, window);
        QTRY_VERIFY(!flick->property("moving").toBool());
    }
    QVERIFY(flick->property("atYEnd").toBool());
    QVERIFY(CheckedTouch::centerVisibleThroughClips(item("liveMonitoringInterval"), center));
    QVERIFY(CheckedTouch::centerVisibleThroughClips(item("liveMonitoringMaximumAge"), center));
    saveScreenshot(window, QStringLiteral("short-live-monitoring.png"));
    QVERIFY(!monitoring.enabled());
    QCOMPARE(recorder.state(), TrackRecorder::Idle);
    window->resize(360, 640);
    QTRY_VERIFY(CheckedTouch::centerVisibleThroughClips(apply, center));
    QTRY_VERIFY(dialog->property("x").toReal() >= 0);
    QTRY_VERIFY(dialog->property("x").toReal() + dialog->property("width").toReal() <= window->width());
    QTRY_VERIFY(scroll->mapToScene({scroll->width(), 0}).x() <= window->width());
    QTRY_VERIFY(apply->mapToScene({apply->width(), 0}).x() <= window->width());
    auto *popupItem = dialog->property("contentItem").value<QQuickItem *>()->parentItem();
    QVERIFY(popupItem);
    QTRY_VERIFY(popupItem->mapToScene({0, 0}).x() >= 0);
    QTRY_VERIFY(popupItem->mapToScene({popupItem->width(), 0}).x() <= window->width());
    QVERIFY(window->contentItem()->contains(apply->mapToScene({apply->width(), apply->height()})));
    QVERIFY(!monitoring.enabled());
    QCOMPARE(recorder.state(), TrackRecorder::Idle);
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
    checkMonitoringControls(window);
    if (QTest::currentTestFailed())
        return;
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
    setImmediateMonitoring(window);
    if (QTest::currentTestFailed())
        return;
    saveScreenshot(window, QStringLiteral("phone-live-monitoring.png"));
    tap(QStringLiteral("applyLiveMonitoring"));
    QTRY_VERIFY(monitoring.enabled());
    QCOMPARE(monitoring.urlTemplate(), endpoint);
    QCOMPARE(monitoring.interval(), 0);
    QCOMPARE(recorder.state(), TrackRecorder::Idle);
}
