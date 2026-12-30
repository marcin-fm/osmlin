#include "location/MapLocation.h"
#include "location/LinuxPositionSource.h"
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <QGeoPositionInfoSource>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QtTest>
#include <cstdio>

class PrivateGeoClueTest : public QObject {
    Q_OBJECT
private slots:
    void staleThenRecent();
    void nativeSession();
    void portalSession();
    void portalLifecycle();
    void portalResume();
};

void PrivateGeoClueTest::staleThenRecent()
{
    const auto session = QDBusConnection::sessionBus();
    const auto system = QDBusConnection::systemBus();
    QVERIFY(session.isConnected());
    QVERIFY(system.isConnected());
    QDBusInterface sb("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", session);
    QDBusInterface yb("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", system);
    QDBusReply<QString> sid = sb.call("GetId"), yid = yb.call("GetId");
    QVERIFY(sid.isValid() && yid.isValid() && !sid.value().isEmpty());
    QCOMPARE(sid.value(), yid.value());
    QDBusInterface mock("org.freedesktop.GeoClue2", "/org/freedesktop/GeoClue2/Client/1",
                        "org.osmlin.TestControl", session);
    const QString token = qEnvironmentVariable("OSMLIN_MOCK_TOKEN");
    QVERIFY(!token.isEmpty());
    const auto initial = mock.call("Status", token);
    QCOMPARE(initial.type(), QDBusMessage::ReplyMessage);
    auto *source = QGeoPositionInfoSource::createSource("geoclue2", this);
    QVERIFY(source);
    QCOMPARE(source->sourceName(), QStringLiteral("geoclue2"));
    QVERIFY(!source->lastKnownPosition().isValid());
    QSignalSpy raw(source, &QGeoPositionInfoSource::positionUpdated);
    MapLocation location(source);
    QSignalSpy updates(&location, &MapLocation::devicePositionUpdated);
    QSignalSpy centers(&location, &MapLocation::centerRequested);
    location.recenter();
    bool started = false;
    QTRY_VERIFY_WITH_TIMEOUT(([&] {
        const auto reply = mock.call("Status", token);
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().size() != 4)
            return false;
        const auto args = reply.arguments();
        started = args[0].toBool();
        return started && args[1].toString() == QStringLiteral("osmlin-mock-test")
            && args[2].toUInt() == 8u && args[3].toBool();
    })(), 10000);
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const quint64 stale = now - 3600, recent = now - 30;
    QCOMPARE(mock.call("Emit", token, stale, quint64(123000), 1.0, 1.0, 5000.0).type(), QDBusMessage::ReplyMessage);
    QTRY_COMPARE_WITH_TIMEOUT(raw.size(), 1, 10000);
    auto observed = qvariant_cast<QGeoPositionInfo>(raw.at(0).at(0));
    QCOMPARE(observed.timestamp().toMSecsSinceEpoch(), qint64(stale * 1000 + 123));
    QCOMPARE(observed.attribute(QGeoPositionInfo::HorizontalAccuracy), 5000.0);
    QVERIFY(!location.fix().isValid());
    QCOMPARE(updates.size(), 0);
    QCOMPARE(centers.size(), 0);
    QCOMPARE(mock.call("Emit", token, recent, quint64(456000), 2.0, 2.0, 20.0).type(), QDBusMessage::ReplyMessage);
    QTRY_COMPARE_WITH_TIMEOUT(raw.size(), 2, 10000);
    observed = qvariant_cast<QGeoPositionInfo>(raw.at(1).at(0));
    QCOMPARE(observed.timestamp().toMSecsSinceEpoch(), qint64(recent * 1000 + 456));
    QCOMPARE(observed.attribute(QGeoPositionInfo::HorizontalAccuracy), 20.0);
    QVERIFY(location.fix().isValid());
    QCOMPARE(location.fix().timestamp(), observed.timestamp());
    QCOMPARE(updates.size(), 1);
    QCOMPARE(centers.size(), 1);
    QCOMPARE(qvariant_cast<QGeoCoordinate>(centers.at(0).at(0)), QGeoCoordinate(2, 2));
    QCOMPARE(centers.at(0).at(1).toFloat(), 15.0f);
}

void PrivateGeoClueTest::nativeSession()
{
    QDBusInterface mock("org.freedesktop.GeoClue2", "/org/freedesktop/GeoClue2/Client/1",
                        "org.osmlin.TestControl", QDBusConnection::sessionBus());
    const auto token = qEnvironmentVariable("OSMLIN_MOCK_TOKEN");
    const auto control = [&](QString action) { return mock.call("Control", action).arguments().value(0).toUInt(); };
    QCOMPARE(control("coarse"), 0u);
    auto *source = new LinuxPositionSource(false);
    MapLocation location(source);
    QSignalSpy stopped(&location, &MapLocation::updatesStopped);
    location.recenter();
    QTRY_COMPARE(stopped.size(), 1);
    QCOMPARE(source->error(), QGeoPositionInfoSource::AccessError);
    QTRY_COMPARE(control("deleted"), 1u);
    location.recenter();
    QTRY_VERIFY(mock.call("Status", token).arguments().value(0).toBool());
    const auto status = mock.call("Status", token).arguments();
    QCOMPARE(status.value(1).toString(), QStringLiteral("osmlin-mock-test"));
    QCOMPARE(status.value(2).toUInt(), 8u);
    const quint64 now = QDateTime::currentSecsSinceEpoch();
    mock.call("Emit", token, now, quint64(1000), 2.0, 3.0, 5000.0);
    QTRY_VERIFY(location.fix().isValid());
    QCOMPARE(location.fix().attribute(QGeoPositionInfo::HorizontalAccuracy), 5000.0);
    QVERIFY(!location.fix().hasAttribute(QGeoPositionInfo::Direction));
    QVERIFY(!location.fix().hasAttribute(QGeoPositionInfo::GroundSpeed));
    QVERIFY(qIsNaN(location.fix().coordinate().altitude()));
    mock.call("Emit", token, now, quint64(987654), 2.0, 3.0, 4.0);
    QTRY_COMPARE(location.fix().attribute(QGeoPositionInfo::HorizontalAccuracy), 4.0);
    QCOMPARE(location.fix().timestamp().time().msec(), 987);
    control("revoke");
    QTRY_COMPARE(stopped.size(), 2);
    QVERIFY(!location.fix().isValid());
    QTRY_COMPARE(control("deleted"), 2u);
    location.startUpdates();
    location.prepareForSleep(true);
    QTRY_COMPARE(control("deleted"), 3u);
}

void PrivateGeoClueTest::portalSession()
{
    QDBusInterface mock("org.freedesktop.GeoClue2", "/org/freedesktop/GeoClue2/Client/1",
                        "org.osmlin.TestControl", QDBusConnection::sessionBus());
    auto *source = new LinuxPositionSource(true);
    MapLocation location(source);
    QSignalSpy stopped(&location, &MapLocation::updatesStopped);
    QSignalSpy raw(source, &QGeoPositionInfoSource::positionUpdated);
    location.recenter();
    QTRY_COMPARE(stopped.size(), 1);
    QCOMPARE(source->error(), QGeoPositionInfoSource::AccessError);
    QVERIFY(raw.isEmpty());
    location.recenter();
    QTRY_VERIFY(location.fix().isValid());
    QCOMPARE(location.fix().coordinate(), QGeoCoordinate(3, 4, -5));
    QCOMPARE(location.fix().attribute(QGeoPositionInfo::HorizontalAccuracy), 3500.0);
    QCOMPARE(location.fix().attribute(QGeoPositionInfo::GroundSpeed), 0.0);
    QCOMPARE(location.fix().attribute(QGeoPositionInfo::Direction), 0.0);
    QCOMPARE(location.fix().timestamp().time().msec(), 125);
    location.prepareForSleep(true);
    QTRY_COMPARE(mock.call("Control", QStringLiteral("portal")).arguments().value(0).toUInt(), 2u);
    QCOMPARE(raw.size(), 1);
}

void PrivateGeoClueTest::portalLifecycle()
{
    QDBusInterface mock("org.freedesktop.GeoClue2", "/org/freedesktop/GeoClue2/Client/1",
                        "org.osmlin.TestControl", QDBusConnection::sessionBus());
    const auto control = [&](QString action) { return mock.call("Control", action).arguments().value(0).toUInt(); };
    control("reset");
    auto *source = new LinuxPositionSource(true);
    MapLocation location(source);
    QSignalSpy stopped(&location, &MapLocation::updatesStopped);
    QSignalSpy raw(source, &QGeoPositionInfoSource::positionUpdated);
    location.recenter();
    QTRY_COMPARE(raw.size(), 1);
    control("close");
    QTRY_COMPARE(stopped.size(), 1);
    QVERIFY(!location.fix().isValid());
    QCOMPARE(source->error(), QGeoPositionInfoSource::ClosedError);
    location.recenter();
    QTRY_COMPARE(raw.size(), 2);
    auto *bus = QDBusConnection::sessionBus().interface();
    const QString portal = QStringLiteral("org.freedesktop.portal.Desktop");
    const auto previous = bus->serviceOwner(portal).value();
    QVERIFY(!previous.isEmpty());
    control("release");
    QTRY_COMPARE(stopped.size(), 2);
    QVERIFY(!location.fix().isValid());
    control("acquire");
    const auto current = bus->serviceOwner(portal).value();
    QVERIFY(!current.isEmpty() && current != previous);
    location.recenter();
    QTRY_COMPARE(raw.size(), 3);
    QVERIFY(location.fix().isValid());
}

void PrivateGeoClueTest::portalResume()
{
    QDBusInterface mock("org.freedesktop.GeoClue2", "/org/freedesktop/GeoClue2/Client/1",
                        "org.osmlin.TestControl", QDBusConnection::sessionBus());
    const auto control = [&](QString action) { return mock.call("Control", action).arguments().value(0).toUInt(); };
    control("reset");
    control("hold");
    qint64 suspended = 0;
    auto *source = new LinuxPositionSource(true, [&] { return suspended; });
    MapLocation location(source);
    connect(source, &LinuxPositionSource::resumed, &location, [&] {
        location.prepareForSleep(true);
        location.prepareForSleep(false);
    });
    QSignalSpy sleep(&location, &MapLocation::suspending);
    QSignalSpy raw(source, &QGeoPositionInfoSource::positionUpdated);
    QSignalSpy recorded(&location, &MapLocation::recordingFix);
    QSignalSpy stopped(&location, &MapLocation::updatesStopped);
    location.recenter();
    QTRY_COMPARE(control("pending"), 1u);
    QVERIFY(raw.isEmpty());
    suspended += 5000;
    QTRY_COMPARE_WITH_TIMEOUT(sleep.size(), 1, 5000);
    QTRY_COMPARE(control("cancelled"), 1u);
    QTRY_COMPARE(control("portal"), 1u);
    QTRY_COMPARE(raw.size(), 1);
    control("old");
    control("update");
    QTRY_COMPARE(location.fix().coordinate().latitude(), 7.0);
    QCOMPARE(raw.size(), 2);
    QCOMPARE(recorded.size(), 2);
    QVERIFY(stopped.isEmpty());
    // A queued update can reach us before the next timer tick.
    suspended += 10000;
    control("update");
    QTRY_COMPARE(sleep.size(), 2);
    QTRY_COMPARE(location.fix().coordinate().latitude(), 3.0);
    QCOMPARE(raw.size(), 3);
    QCOMPARE(recorded.size(), 3);
    QCOMPARE(control("cancelled"), 1u);
    QVERIFY(stopped.isEmpty());
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setDesktopFileName("osmlin-mock-test");
    // Fail before position plugin discovery unless the system address is the
    // session address and the private service recognizes this run's token.
    const auto sessionAddress = qgetenv("DBUS_SESSION_BUS_ADDRESS");
    if (sessionAddress.isEmpty() || sessionAddress != qgetenv("DBUS_SYSTEM_BUS_ADDRESS"))
        return 2;
    const auto session = QDBusConnection::sessionBus();
    const auto system = QDBusConnection::systemBus();
    QDBusInterface sb("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", session);
    QDBusInterface yb("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", system);
    QDBusReply<QString> sid = sb.call("GetId"), yid = yb.call("GetId");
    QDBusInterface mock("org.freedesktop.GeoClue2", "/org/freedesktop/GeoClue2/Client/1",
                        "org.osmlin.TestControl", session);
    const auto token = qEnvironmentVariable("OSMLIN_MOCK_TOKEN");
    if (!sid.isValid() || !yid.isValid() || sid.value().isEmpty() || sid.value() != yid.value()
        || token.isEmpty() || mock.call("Status", token).type() != QDBusMessage::ReplyMessage)
        return 3;
    fprintf(stderr, "Verified private session/system bus identity and mock token\n");
    // QTest sets QT_QTESTLIB_RUNNING; GeoClue marks itself non-testable and
    // Qt filters it on first discovery. Discover before qExec sets that flag.
    qunsetenv("QT_QTESTLIB_RUNNING");
    QGeoPositionInfoSource::availableSources();
    PrivateGeoClueTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "PrivateGeoClueTest.moc"
