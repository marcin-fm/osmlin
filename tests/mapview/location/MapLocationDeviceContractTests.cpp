#include "TestPositionSource.h"
#include "location/MapLocation.h"

#include <QDateTime>
#include <QGeoPositionInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QtTest>

using namespace MapViewTestSupport;

namespace {
thread_local QStringList *locationDiagnosticMessages = nullptr;

void captureLocationDiagnostic(QtMsgType, const QMessageLogContext &context, const QString &message)
{
    if (locationDiagnosticMessages && QByteArrayView(context.category) == "osmlin.location.diagnostic")
        locationDiagnosticMessages->append(message);
}

class DiagnosticCapture
{
public:
    DiagnosticCapture()
    {
        locationDiagnosticMessages = &messages;
        previousHandler = qInstallMessageHandler(captureLocationDiagnostic);
    }

    ~DiagnosticCapture()
    {
        qInstallMessageHandler(previousHandler);
        locationDiagnosticMessages = previousMessages;
        if (previousValue.isNull())
            qunsetenv("OSMLIN_LOCATION_DIAGNOSTIC");
        else
            qputenv("OSMLIN_LOCATION_DIAGNOSTIC", previousValue);
    }

    QStringList messages;

private:
    Q_DISABLE_COPY(DiagnosticCapture)
    QStringList *previousMessages = locationDiagnosticMessages;
    QByteArray previousValue = qgetenv("OSMLIN_LOCATION_DIAGNOSTIC");
    QtMessageHandler previousHandler;
};
}

class MapLocationDeviceContractTest : public QObject
{
    Q_OBJECT

private slots:
    void locationDiagnosticIsOptInAndCoordinateFree();
    void locationWakeWithoutPreviousFixAcceptsQueuedUpdate();
    void rejectsFutureDatedDeviceFix();
    void rejectsExpiredUpdatesDuringRecovery();
    void preservesRecentPrecisionUntilFallback();
    void expiresPrecisionAndStaleCallbacks();
    void replayCannotCancelPendingFallback();
    void locationRequestsAvailableMethods();
    void nearbyIgnoresRejectedDeviceFixes();
    void accessErrorRetryRestartsLocationUpdates();
};

void MapLocationDeviceContractTest::rejectsExpiredUpdatesDuringRecovery()
{
    for (int mode = 0; mode < 3; ++mode) {
        auto *source = new TestPositionSource;
        MapLocation location(source);
        location.recenter();
        const auto now = QDateTime::currentDateTimeUtc();
        const QGeoPositionInfo first(QGeoCoordinate(1, 1), now.addSecs(-600));
        emit source->positionUpdated(first);
        QCOMPARE(location.fix(), first);
        if (mode == 0) {
            location.prepareForSleep(true);
            location.prepareForSleep(false);
        } else if (mode == 1) {
            location.clearLostFix();
        } else {
            emit source->errorOccurred(QGeoPositionInfoSource::ClosedError);
            location.recenter();
        }
        QSignalSpy navigation(&location, &MapLocation::positionForNavigation);
        QSignalSpy recording(&location, &MapLocation::recordingFix);
        QGeoPositionInfo queued(QGeoCoordinate(2, 2), now.addSecs(-300));
        queued.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 3);
        emit source->positionUpdated(queued);
        QVERIFY(!location.fix().isValid());
        QVERIFY(navigation.isEmpty());
        QCOMPARE(recording.size(), 1);
        QGeoPositionInfo coarse(QGeoCoordinate(3, 3), QDateTime::currentDateTimeUtc());
        coarse.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 5000);
        emit source->positionUpdated(coarse);
        QCOMPARE(location.fix(), coarse);
        QCOMPARE(navigation.size(), 1);
        QCOMPARE(recording.size(), 2);
    }
}

void MapLocationDeviceContractTest::preservesRecentPrecisionUntilFallback()
{
    auto *source = new TestPositionSource;
    MapLocation location(source);
    location.recenter();
    const auto now = QDateTime::currentDateTimeUtc();
    QGeoPositionInfo coarse(QGeoCoordinate(1.001, 1), now.addSecs(-3));
    coarse.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 3500);
    emit source->positionUpdated(coarse);
    QCOMPARE(location.fix(), coarse);
    QGeoPositionInfo fine(QGeoCoordinate(1, 1), now.addSecs(-2));
    fine.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 5);
    emit source->positionUpdated(fine);
    QCOMPARE(location.fix(), fine);
    QSignalSpy navigation(&location, &MapLocation::positionForNavigation);
    QSignalSpy recording(&location, &MapLocation::recordingFix);
    coarse.setTimestamp(now.addSecs(-1));
    emit source->positionUpdated(coarse);
    QCOMPARE(location.fix(), fine);
    QVERIFY(navigation.isEmpty());
    QCOMPARE(recording.size(), 1);
    fine.setTimestamp(now);
    fine.setCoordinate(QGeoCoordinate(1.0001, 1));
    emit source->positionUpdated(fine);
    QCOMPARE(location.fix(), fine);
    coarse.setTimestamp(now.addSecs(1));
    coarse.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 60);
    emit source->positionUpdated(coarse); // Outside the new uncertainty circle.
    QCOMPARE(location.fix(), coarse);
    QCOMPARE(navigation.size(), 2);
}

void MapLocationDeviceContractTest::expiresPrecisionAndStaleCallbacks()
{
    auto *source = new TestPositionSource;
    auto now = QDateTime::currentDateTimeUtc();
    MapLocation location(source, nullptr, [&] { return now; });
    location.recenter();
    QGeoPositionInfo measured(QGeoCoordinate(1, 1), now);
    measured.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 5);
    emit source->positionUpdated(measured);
    QSignalSpy recording(&location, &MapLocation::recordingFix);
    QSignalSpy navigation(&location, &MapLocation::positionForNavigation);
    now = now.addSecs(1);
    QGeoPositionInfo coarse(QGeoCoordinate(1.001, 1), now);
    coarse.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 5000);
    emit source->positionUpdated(coarse);
    QCOMPARE(location.fix(), measured);
    now = now.addSecs(11);
    QVERIFY(QMetaObject::invokeMethod(&location, "refreshDeviceFix"));
    QCOMPARE(location.fix(), coarse);
    QCOMPARE(recording.size(), 1);
    QCOMPARE(navigation.size(), 1);

    measured.setTimestamp(now);
    emit source->positionUpdated(measured);
    now = now.addSecs(25 * 60);
    auto stale = measured;
    stale.setTimestamp(now.addSecs(-21 * 60));
    emit source->positionUpdated(stale);
    QCOMPARE(navigation.size(), 2);
    QCOMPARE(recording.size(), 3);
    QVERIFY(QMetaObject::invokeMethod(&location, "refreshDeviceFix"));
    QVERIFY(!location.fix().isValid());
    location.beginSimulation();
    location.endSimulation();
    QVERIFY(!location.fix().isValid());
    coarse.setTimestamp(now.addSecs(-30));
    emit source->positionUpdated(coarse);
    QCOMPARE(location.fix(), coarse);
    emit source->positionUpdated(stale);
    QCOMPARE(location.fix(), coarse);
    measured.setTimestamp(now);
    emit source->positionUpdated(measured);
    coarse.setTimestamp(now.addMSecs(100));
    emit source->positionUpdated(coarse);
    QCOMPARE(location.fix(), measured);
    location.prepareForSleep(true);
    now = now.addSecs(120);
    location.prepareForSleep(false);
    QVERIFY(QMetaObject::invokeMethod(&location, "refreshDeviceFix"));
    QVERIFY(!location.fix().isValid());
    coarse.setTimestamp(now);
    emit source->positionUpdated(coarse);
    QCOMPARE(location.fix(), coarse);
}

void MapLocationDeviceContractTest::replayCannotCancelPendingFallback()
{
    for (bool upgrade : {false, true}) {
        auto *source = new TestPositionSource;
        const auto start = QDateTime::currentDateTimeUtc();
        auto now = start;
        MapLocation location(source, nullptr, [&] { return now; });
        location.recenter();
        QSignalSpy recording(&location, &MapLocation::recordingFix);
        QSignalSpy navigation(&location, &MapLocation::positionForNavigation);
        QGeoPositionInfo precise(QGeoCoordinate(1, 1), start);
        precise.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 5);
        emit source->positionUpdated(precise);
        now = start.addSecs(1);
        QGeoPositionInfo coarse(QGeoCoordinate(1.001, 1), now);
        coarse.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 3500);
        emit source->positionUpdated(coarse);
        for (int second : {2, 6, 11}) {
            now = start.addSecs(second);
            emit source->positionUpdated(coarse);
            emit source->positionUpdated(precise);
            QCOMPARE(location.fix(), precise);
        }
        if (upgrade) {
            precise.setTimestamp(now);
            precise.setCoordinate(QGeoCoordinate(1.0001, 1));
            emit source->positionUpdated(precise);
        }
        now = start.addSecs(12);
        QVERIFY(QMetaObject::invokeMethod(&location, "refreshDeviceFix"));
        QCOMPARE(location.fix(), upgrade ? precise : coarse);
        QCOMPARE(navigation.size(), 2);
        QCOMPARE(recording.size(), upgrade ? 3 : 2);
    }
}

void MapLocationDeviceContractTest::locationDiagnosticIsOptInAndCoordinateFree()
{
    DiagnosticCapture capture;
    const auto &messages = capture.messages;
    const auto now = QDateTime::currentDateTimeUtc();
    const QGeoPositionInfo stale(QGeoCoordinate(11.234567, 22.345678), now.addSecs(-7200));
    QGeoPositionInfo recent(QGeoCoordinate(33.456789, 44.567891), now.addSecs(-15));
    recent.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 47.36);
    qunsetenv("OSMLIN_LOCATION_DIAGNOSTIC");
    {
        auto *source = new TestPositionSource;
        source->cached = stale;
        MapLocation location(source);
        QVERIFY(location.startUpdates());
        emit source->positionUpdated(recent);
        QCOMPARE(location.fix(), recent);
    }
    QVERIFY(messages.isEmpty());

    qputenv("OSMLIN_LOCATION_DIAGNOSTIC", "1");
    auto *source = new TestPositionSource;
    source->cached = stale;
    MapLocation location(source);
    QVERIFY(location.startUpdates());
    QVERIFY(!location.fix().isValid());
    emit source->positionUpdated(recent);
    QCOMPARE(location.fix(), recent);
    emit source->positionUpdated(stale);
    location.prepareForSleep(true);
    location.prepareForSleep(false);
    emit source->positionUpdated(recent);
    QVERIFY(!location.fix().isValid());

    const QList<QByteArray> expected = {
        R"({"event":"source","supported_satellite":true,"supported_nonsatellite":true,"preferred_satellite":true,"preferred_nonsatellite":true})",
        R"({"event":"fix","origin":"last_known","result":"stale_initial","valid":true,"displayed":false,"age":"hour_or_more","accuracy":"unknown"})",
        R"({"event":"fix","origin":"update","result":"accepted","valid":true,"displayed":true,"age":"under_minute","accuracy":"under_100m"})",
        R"({"event":"display","valid":true,"estimated":false,"simulated":false})",
        R"({"event":"fix","origin":"update","result":"older","valid":true,"displayed":false,"age":"hour_or_more","accuracy":"unknown"})",
        R"({"event":"sleep"})",
        R"({"event":"display","valid":false,"estimated":false,"simulated":false})",
        R"({"event":"wake"})",
        R"({"event":"source","supported_satellite":true,"supported_nonsatellite":true,"preferred_satellite":true,"preferred_nonsatellite":true})",
        R"({"event":"fix","origin":"update","result":"same_after_wake","valid":true,"displayed":false,"age":"under_minute","accuracy":"under_100m"})",
    };
    const auto prefix = QStringLiteral("OSMLIN_LOCATION_DIAG ");
    QCOMPARE(messages.size(), expected.size());
    for (qsizetype i = 0; i < messages.size(); ++i) {
        QVERIFY(messages[i].startsWith(prefix));
        const auto actual = QJsonDocument::fromJson(messages[i].mid(prefix.size()).toUtf8());
        QVERIFY(actual.isObject());
        QCOMPARE(actual.object(), QJsonDocument::fromJson(expected[i]).object());
    }
}

void MapLocationDeviceContractTest::locationWakeWithoutPreviousFixAcceptsQueuedUpdate()
{
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QVERIFY(location.startUpdates());
    location.prepareForSleep(true);
    location.prepareForSleep(false);
    QVERIFY(!location.fix().isValid());

    // GeoClue can queue its cache as an ordinary positionUpdated on start.
    // With no earlier device fix, its payload cannot identify its origin.
    const QGeoPositionInfo update(QGeoCoordinate(1, 1), QDateTime::currentDateTimeUtc());
    QMetaObject::invokeMethod(source, [source, update] { emit source->positionUpdated(update); },
                              Qt::QueuedConnection);
    QTRY_COMPARE(location.fix(), update);
}

void MapLocationDeviceContractTest::rejectsFutureDatedDeviceFix()
{
    const auto now = QDateTime::currentDateTimeUtc();
    const QGeoPositionInfo future(QGeoCoordinate(1, 1), now.addDays(1));
    const QGeoPositionInfo first(QGeoCoordinate(2, 2), now.addSecs(-30));
    const QGeoPositionInfo current(QGeoCoordinate(3, 3), now);
    auto *source = new TestPositionSource;
    source->cached = future;
    MapLocation location(source);
    const QSignalSpy updates(&location, &MapLocation::devicePositionUpdated);
    const QSignalSpy navigation(&location, &MapLocation::positionForNavigation);
    QVERIFY(location.startUpdates());
    QVERIFY(!location.fix().isValid());
    emit source->positionUpdated(future);
    QVERIFY(!location.fix().isValid());
    QVERIFY(updates.isEmpty());
    QVERIFY(navigation.isEmpty());

    emit source->positionUpdated(first);
    QCOMPARE(location.fix(), first);
    emit source->positionUpdated(future);
    QCOMPARE(location.fix(), first);
    QCOMPARE(updates.size(), 1);
    QCOMPARE(navigation.size(), 1);
    emit source->positionUpdated(current);
    QCOMPARE(location.fix(), current);
    emit source->positionUpdated(first);
    QCOMPARE(location.fix(), current);
    QCOMPARE(updates.size(), 2);
    QCOMPARE(navigation.size(), 2);

    location.prepareForSleep(true);
    location.prepareForSleep(false);
    emit source->positionUpdated(future);
    QVERIFY(!location.fix().isValid());
    const QGeoPositionInfo afterWake(QGeoCoordinate(4, 4), now.addSecs(1));
    emit source->positionUpdated(afterWake);
    QCOMPARE(location.fix(), afterWake);
    QCOMPARE(updates.size(), 3);
}

void MapLocationDeviceContractTest::locationRequestsAvailableMethods()
{
    auto *source = new TestPositionSource;
    MapLocation location(source);
    QCOMPARE(source->preferredPositioningMethods(), QGeoPositionInfoSource::NoPositioningMethods);
    QVERIFY(location.startUpdates());
    QCOMPARE(source->methodsAtStart, QGeoPositionInfoSource::AllPositioningMethods);
    location.prepareForSleep(true);
    source->setPreferredPositioningMethods(QGeoPositionInfoSource::NoPositioningMethods);
    location.prepareForSleep(false);
    QCOMPARE(source->starts, 2);
    QCOMPARE(source->methodsAtStart, QGeoPositionInfoSource::AllPositioningMethods);
}

void MapLocationDeviceContractTest::nearbyIgnoresRejectedDeviceFixes()
{
    auto *source = new TestPositionSource;
    MapLocation location(source);
    const QSignalSpy updates(&location, &MapLocation::devicePositionUpdated);
    QVERIFY(location.startUpdates());
    source->report(QPointF(1, 1), 2);
    QCOMPARE(updates.size(), 1);
    source->report(QPointF(2, 2), 1); // Valid but older than the accepted fix.
    QCOMPARE(updates.size(), 1);
    location.prepareForSleep(true);
    source->report(QPointF(3, 3), 3);
    QCOMPARE(updates.size(), 1);
    location.prepareForSleep(false);
    source->report(QPointF(4, 4), 2); // Same timestamp is not fresh after wake.
    QCOMPARE(updates.size(), 1);
    source->epoch = QDateTime::currentDateTimeUtc();
    source->report(QPointF(5, 5), 3);
    QCOMPARE(updates.size(), 2);
    QCOMPARE(qvariant_cast<QGeoCoordinate>(updates.last().at(0)), QGeoCoordinate(5, 5, 35));
}

void MapLocationDeviceContractTest::accessErrorRetryRestartsLocationUpdates()
{
    auto *source = new TestPositionSource;
    MapLocation location(source);
    const QSignalSpy stopped(&location, &MapLocation::updatesStopped);

    location.recenter();
    QVERIFY(location.following());
    QCOMPARE(source->starts, 1);
    QCOMPARE(location.message(), QStringLiteral("Waiting for your location…"));

    emit source->errorOccurred(QGeoPositionInfoSource::AccessError);
    QVERIFY(!location.following());
    QCOMPARE(location.message(),
             QStringLiteral("Location access is unavailable. Check location permissions and services."));
    QCOMPARE(stopped.size(), 1);

    QVERIFY(location.startUpdates());
    QCOMPARE(source->starts, 2);
    QCOMPARE(location.message(), QStringLiteral("Waiting for your location…"));

    QVERIFY(location.startUpdates());
    QCOMPARE(source->starts, 2);
    QCOMPARE(location.message(), QStringLiteral("Waiting for your location…"));

    const QPointF freshPosition(24.18, 56.94);
    source->report(freshPosition, 601);
    QVERIFY(location.fix().isValid());
    QCOMPARE(location.fix().coordinate(), QGeoCoordinate(freshPosition.y(), freshPosition.x(), 35));
    QVERIFY(location.message().isEmpty());
}

QTEST_GUILESS_MAIN(MapLocationDeviceContractTest)
#include "MapLocationDeviceContractTests.moc"
