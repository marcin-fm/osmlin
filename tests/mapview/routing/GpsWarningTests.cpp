#include "MapViewTest.h"
#include "speech/SpokenManeuverTest.h"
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
    gps.m_result.m_route.points = {{0, 0}, {0.01, 0}};
    gps.m_state = RoutePlanner::Ready;
    gps.startGuidance();
    QSignalSpy gpsSpeech(&gps, &RoutePlanner::speak);
    QGeoPositionInfo gpsFix({0, 0.001}, QDateTime::currentDateTimeUtc());
    gps.updatePosition(gpsFix);
    gpsSpeech.clear();
    QVERIFY(gps.m_gpsObservation.lossCheckScheduled());
    QCOMPARE(gps.m_gpsObservation.lossCheckInterval(), 18'000);
    auto newerInaccurate = gpsFix;
    newerInaccurate.setTimestamp(gpsFix.timestamp().addMSecs(1000));
    newerInaccurate.setCoordinate(QGeoCoordinate(0, 0.009));
    newerInaccurate.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 50.0);
    const auto routingFix = gps.m_progressSession.latestFix();
    const auto routeEdge = gps.m_presentation.edge();
    gps.updatePosition(newerInaccurate);
    QCOMPARE(gps.m_progressSession.latestFix(), routingFix);
    QCOMPARE(gps.m_presentation.edge(), routeEdge);
    QVERIFY(QMetaObject::invokeMethod(&gps.m_gpsObservation.m_timer, "timeout", Qt::DirectConnection));
    QVERIFY(!gps.m_gpsObservation.lost());
    QVERIFY(gpsSpeech.isEmpty());
    gps.updatePosition(gpsFix);
    QVERIFY(QMetaObject::invokeMethod(&gps.m_gpsObservation.m_timer, "timeout", Qt::DirectConnection));
    QCOMPARE(gpsSpeech.takeFirst().first().toString(), QStringLiteral("GPS signal lost."));

    auto inaccurateFix = gpsFix;
    inaccurateFix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 50.0);
    gps.updatePosition(inaccurateFix);
    QVERIFY(gpsSpeech.isEmpty());
    QVERIFY(gps.m_gpsObservation.lost());
    QVERIFY(!gps.m_gpsObservation.lossCheckScheduled());
    inaccurateFix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 49.9);
    gps.updatePosition(inaccurateFix);
    QCOMPARE(gpsSpeech.takeFirst().first().toString(), QStringLiteral("GPS signal recovered."));
    QVERIFY(gps.m_gpsObservation.lossCheckScheduled());
    gps.m_gpsObservation.lossCheckExpired();
    QCOMPARE(gpsSpeech.takeFirst().first().toString(), QStringLiteral("GPS signal lost."));
    gps.updatePosition(gpsFix);
    QCOMPARE(gpsSpeech.takeFirst().first().toString(), QStringLiteral("GPS signal recovered."));

    // Clear the loss state without announcing recovery when no route remains.
    gps.m_gpsObservation.lossCheckExpired();
    QCOMPARE(gpsSpeech.takeFirst().first().toString(), QStringLiteral("GPS signal lost."));
    gps.m_progressSession.measured().remaining = 0;
    gps.updatePosition(gpsFix);
    QVERIFY(!gps.m_gpsObservation.lost());
    QVERIFY(gpsSpeech.isEmpty());
    QVERIFY(gps.m_gpsObservation.lossCheckScheduled());

    gps.setVoiceMuted(true);
    gpsSpeech.clear();
    gps.m_gpsObservation.lossCheckExpired();
    gps.updatePosition(gpsFix);
    QVERIFY(gpsSpeech.isEmpty());
    gps.setSimulatedNavigation(true);
    QVERIFY(!gps.m_gpsObservation.lossCheckScheduled());
    auto simulatedInaccurate = gpsFix;
    simulatedInaccurate.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 50.0);
    gps.updatePosition(simulatedInaccurate);
    QCOMPARE(gps.m_progressSession.latestFix(), simulatedInaccurate);
    QVERIFY(!gps.m_gpsObservation.lossCheckScheduled());
    gps.setSimulatedNavigation(false);
    gps.updatePosition(gpsFix);
    QVERIFY(gps.m_gpsObservation.lossCheckScheduled());
    gps.pauseGuidance();
    QVERIFY(!gps.m_gpsObservation.lossCheckScheduled());
    QVERIFY(!gps.m_gpsObservation.observedTime().isValid());
    gps.updatePosition(newerInaccurate);
    QCOMPARE(gps.m_progressSession.latestFix(), gpsFix);
    gps.startGuidance();
    QVERIFY(gps.m_gpsObservation.lossCheckScheduled());
    gps.resetGpsObservation();
    QVERIFY(!gps.m_gpsObservation.lossCheckScheduled());
    QVERIFY(!gps.m_gpsObservation.scheduledTime().isValid());
    gps.updatePosition(gpsFix);
    gps.stopGuidance();
    QVERIFY(!gps.m_gpsObservation.lossCheckScheduled());
    QVERIFY(!gps.m_gpsObservation.observedTime().isValid());

    // A loss observer can synchronously supply a recovery fix before the
    // original loss callback evaluates and delivers its announcement.
    {
        RoutePlanner planner;
        planner.m_result.m_route.points = {{0, 0}, {0.01, 0}};
        planner.m_state = RoutePlanner::Ready;
        planner.startGuidance();
        planner.updatePosition(gpsFix);
        QStringList events;
        connect(&planner, &RoutePlanner::gpsLocationLost, &planner, [&] {
            events << QStringLiteral("loss-signal");
            planner.updatePosition(gpsFix);
        });
        connect(&planner, &RoutePlanner::speak, &planner, [&](const QString &text) { events << text; });
        QVERIFY(QMetaObject::invokeMethod(&planner.m_gpsObservation.m_timer, "timeout", Qt::DirectConnection));
        QCOMPARE(events, (QStringList{QStringLiteral("loss-signal"), QStringLiteral("GPS signal recovered."),
                                     QStringLiteral("GPS signal lost.")}));
        QVERIFY(!planner.m_gpsObservation.lost());
        QVERIFY(planner.m_gpsObservation.lossCheckScheduled());
    }
}

void SpokenManeuverTest::recordedGpsStatus()
{
    const QGeoPositionInfo gpsFix({0, 0.001}, QDateTime::currentDateTimeUtc());
    RoutePlanner recordedGps;
    recordedGps.m_result.m_route.points = {{0, 0}, {0.01, 0}};
    recordedGps.m_state = RoutePlanner::Ready;
    const auto recordedGpsProvider = QStringLiteral("recorded:en_0.voice.zip");
    recordedGps.setAvailableVoiceEngines({recordedGpsProvider});
    recordedGps.setVoiceProvider(recordedGpsProvider);
    recordedGps.startGuidance();
    recordedGps.updatePosition(gpsFix);
    QSignalSpy gpsCommands(&recordedGps, &RoutePlanner::speakCommands);
    QSignalSpy recordedGpsText(&recordedGps, &RoutePlanner::speak);
    recordedGps.m_gpsObservation.lossCheckExpired();
    QCOMPARE(gpsCommands.size(), 1);
    QCOMPARE(gpsCommands.takeFirst().at(1).toList().first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("location_lost"));
    recordedGps.updatePosition(gpsFix);
    QCOMPARE(gpsCommands.size(), 1);
    QCOMPARE(gpsCommands.takeFirst().at(1).toList().first().toMap().value(QStringLiteral("name")).toString(),
             QStringLiteral("location_recovered"));
    QVERIFY(recordedGpsText.isEmpty());
    recordedGps.setSpeakGpsStatus(false);
    recordedGps.m_gpsObservation.lossCheckExpired();
    recordedGps.updatePosition(gpsFix);
    QVERIFY(gpsCommands.isEmpty());
    QVERIFY(recordedGpsText.isEmpty());
}

void SpokenManeuverTest::disablesSpeechDuringLoss()
{
    const QGeoPositionInfo gpsFix({0, 0.001}, QDateTime::currentDateTimeUtc());
    // A loss observer can change voice settings before the loss announcement
    // checks them. Loss state is already visible inside that observer.
    RoutePlanner planner;
    planner.m_result.m_route.points = {{0, 0}, {0.01, 0}};
    planner.m_state = RoutePlanner::Ready;
    planner.startGuidance();
    planner.updatePosition(gpsFix);
    QStringList events;
    connect(&planner, &RoutePlanner::gpsLocationLost, &planner, [&] {
        events << (planner.m_gpsObservation.lost() ? QStringLiteral("lost-state") : QStringLiteral("not-lost"));
        planner.setSpeakGpsStatus(false);
    });
    connect(&planner, &RoutePlanner::speak, &planner, [&](const QString &text) { events << text; });
    planner.m_gpsObservation.lossCheckExpired();
    QCOMPARE(events, QStringList{QStringLiteral("lost-state")});
    QVERIFY(planner.m_gpsObservation.lost());
    QVERIFY(!planner.speakGpsStatus());
}

void SpokenManeuverTest::newerFixDuringRecovery()
{
    const QGeoPositionInfo gpsFix({0, 0.001}, QDateTime::currentDateTimeUtc());
    // Recovery speech precedes timer restart. A nested newer fix owns the
    // schedule, so the superseded outer fix must not overwrite its timestamp.
    RoutePlanner planner;
    planner.m_result.m_route.points = {{0, 0}, {0.01, 0}};
    planner.m_state = RoutePlanner::Ready;
    planner.startGuidance();
    planner.updatePosition(gpsFix);
    planner.m_gpsObservation.lossCheckExpired();

    const auto outer = QGeoPositionInfo(gpsFix.coordinate(), gpsFix.timestamp().addSecs(1));
    const auto nested = QGeoPositionInfo(gpsFix.coordinate(), gpsFix.timestamp().addSecs(2));
    QStringList events;
    connect(&planner, &RoutePlanner::speak, &planner, [&](const QString &text) {
        if (text != QStringLiteral("GPS signal recovered."))
            return;
        events << (planner.m_gpsObservation.lost() ? QStringLiteral("still-lost") : QStringLiteral("recovered"));
        events << (planner.m_gpsObservation.lossCheckScheduled() ? QStringLiteral("timer-active") : QStringLiteral("timer-stopped"));
        planner.updatePosition(nested);
        events << (planner.m_gpsObservation.lossCheckScheduled() ? QStringLiteral("nested-started") : QStringLiteral("nested-stopped"));
    });
    planner.updatePosition(outer);
    QCOMPARE(events, (QStringList{QStringLiteral("recovered"), QStringLiteral("timer-stopped"),
                                 QStringLiteral("nested-started")}));
    QVERIFY(planner.m_gpsObservation.lossCheckScheduled());
    QCOMPARE(planner.m_gpsObservation.observedTime(), nested.timestamp());
    QCOMPARE(planner.m_gpsObservation.scheduledTime(), nested.timestamp());
    QSignalSpy loss(&planner, &RoutePlanner::gpsLocationLost);
    planner.m_gpsObservation.lossCheckExpired();
    QCOMPARE(loss.size(), 1);
    QVERIFY(planner.m_gpsObservation.lost());
}
