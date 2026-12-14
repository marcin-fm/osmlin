#include "MapViewTest.h"
#include "routing/RoutePlanner.h"

#include <QDateTime>
#include <QGeoCoordinate>
#include <QGeoPositionInfo>
#include <QSignalSpy>
#include <QtTest>

void MapViewTest::managesGpsLossWarningLifecycle()
{
    // Simulate the single-shot expiry without waiting 18 real seconds.
    RoutePlanner gps;
    gps.m_route.points = {{0, 0}, {0.01, 0}};
    gps.m_state = RoutePlanner::Ready;
    gps.startGuidance();
    QSignalSpy gpsSpeech(&gps, &RoutePlanner::speak);
    QGeoPositionInfo gpsFix({0, 0.001}, QDateTime::currentDateTimeUtc());
    gps.updatePosition(gpsFix);
    gpsSpeech.clear();
    QVERIFY(gps.m_gpsLostTimer.isActive());
    QCOMPARE(gps.m_gpsLostTimer.interval(), 18'000);
    auto newerInaccurate = gpsFix;
    newerInaccurate.setTimestamp(gpsFix.timestamp().addMSecs(1000));
    newerInaccurate.setCoordinate(QGeoCoordinate(0, 0.009));
    newerInaccurate.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 50.0);
    const auto routingFix = gps.m_latestFix;
    const auto routeEdge = gps.m_routeEdge;
    gps.updatePosition(newerInaccurate);
    QCOMPARE(gps.m_latestFix, routingFix);
    QCOMPARE(gps.m_routeEdge, routeEdge);
    QVERIFY(QMetaObject::invokeMethod(&gps.m_gpsLostTimer, "timeout", Qt::DirectConnection));
    QVERIFY(!gps.m_gpsLost);
    QVERIFY(gpsSpeech.isEmpty());
    gps.updatePosition(gpsFix);
    QVERIFY(QMetaObject::invokeMethod(&gps.m_gpsLostTimer, "timeout", Qt::DirectConnection));
    QCOMPARE(gpsSpeech.takeFirst().first().toString(), QStringLiteral("GPS signal lost."));
    gps.m_gpsLostTimer.stop();
    auto inaccurateFix = gpsFix;
    inaccurateFix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 50.0);
    gps.updatePosition(inaccurateFix);
    QVERIFY(gpsSpeech.isEmpty());
    QVERIFY(gps.m_gpsLost);
    QVERIFY(!gps.m_gpsLostTimer.isActive());
    inaccurateFix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 49.9);
    gps.updatePosition(inaccurateFix);
    QCOMPARE(gpsSpeech.takeFirst().first().toString(), QStringLiteral("GPS signal recovered."));
    QVERIFY(gps.m_gpsLostTimer.isActive());
    QVERIFY(QMetaObject::invokeMethod(&gps.m_gpsLostTimer, "timeout", Qt::DirectConnection));
    QCOMPARE(gpsSpeech.takeFirst().first().toString(), QStringLiteral("GPS signal lost."));
    gps.updatePosition(gpsFix);
    QCOMPARE(gpsSpeech.takeFirst().first().toString(), QStringLiteral("GPS signal recovered."));

    // Clear the loss state without announcing recovery when no route remains.
    QVERIFY(QMetaObject::invokeMethod(&gps.m_gpsLostTimer, "timeout", Qt::DirectConnection));
    QCOMPARE(gpsSpeech.takeFirst().first().toString(), QStringLiteral("GPS signal lost."));
    gps.m_latestMeasuredProgress.remaining = 0;
    gps.updatePosition(gpsFix);
    QVERIFY(!gps.m_gpsLost);
    QVERIFY(gpsSpeech.isEmpty());
    QVERIFY(gps.m_gpsLostTimer.isActive());

    gps.setVoiceMuted(true);
    gpsSpeech.clear();
    QVERIFY(QMetaObject::invokeMethod(&gps.m_gpsLostTimer, "timeout", Qt::DirectConnection));
    gps.updatePosition(gpsFix);
    QVERIFY(gpsSpeech.isEmpty());
    gps.setSimulatedNavigation(true);
    QVERIFY(!gps.m_gpsLostTimer.isActive());
    auto simulatedInaccurate = gpsFix;
    simulatedInaccurate.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 50.0);
    gps.updatePosition(simulatedInaccurate);
    QCOMPARE(gps.m_latestFix, simulatedInaccurate);
    QVERIFY(!gps.m_gpsLostTimer.isActive());
    gps.setSimulatedNavigation(false);
    gps.updatePosition(gpsFix);
    QVERIFY(gps.m_gpsLostTimer.isActive());
    gps.pauseGuidance();
    QVERIFY(!gps.m_gpsLostTimer.isActive());
    QVERIFY(!gps.m_gpsObservedTime.isValid());
    gps.updatePosition(newerInaccurate);
    QCOMPARE(gps.m_latestFix, gpsFix);
    gps.startGuidance();
    QVERIFY(gps.m_gpsLostTimer.isActive());
    gps.resetGpsObservation();
    QVERIFY(!gps.m_gpsLostTimer.isActive());
    QVERIFY(!gps.m_gpsScheduledTime.isValid());
    gps.updatePosition(gpsFix);
    gps.stopGuidance();
    QVERIFY(!gps.m_gpsLostTimer.isActive());
    QVERIFY(!gps.m_gpsObservedTime.isValid());

    RoutePlanner recordedGps;
    recordedGps.m_route.points = {{0, 0}, {0.01, 0}};
    recordedGps.m_state = RoutePlanner::Ready;
    const auto recordedGpsProvider = QStringLiteral("recorded:en_0.voice.zip");
    recordedGps.setAvailableVoiceEngines({recordedGpsProvider});
    recordedGps.setVoiceProvider(recordedGpsProvider);
    recordedGps.startGuidance();
    recordedGps.updatePosition(gpsFix);
    QSignalSpy gpsCommands(&recordedGps, &RoutePlanner::speakCommands);
    QSignalSpy recordedGpsText(&recordedGps, &RoutePlanner::speak);
    QVERIFY(QMetaObject::invokeMethod(&recordedGps.m_gpsLostTimer, "timeout", Qt::DirectConnection));
    QCOMPARE(gpsCommands.size(), 1);
    QCOMPARE(gpsCommands.takeFirst().at(1).toList().first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("location_lost"));
    recordedGps.updatePosition(gpsFix);
    QCOMPARE(gpsCommands.size(), 1);
    QCOMPARE(gpsCommands.takeFirst().at(1).toList().first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("location_recovered"));
    QVERIFY(recordedGpsText.isEmpty());
    recordedGps.setSpeakGpsStatus(false);
    QVERIFY(QMetaObject::invokeMethod(&recordedGps.m_gpsLostTimer, "timeout", Qt::DirectConnection));
    recordedGps.updatePosition(gpsFix);
    QVERIFY(gpsCommands.isEmpty());
    QVERIFY(recordedGpsText.isEmpty());
}
