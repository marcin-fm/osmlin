#include "routing/gps/GpsObservation.h"

#include <QGeoCoordinate>
#include <QtTest>
#include <memory>

class GpsObservationTest : public QObject
{
    Q_OBJECT
private slots:
    void newerInaccurateFixSuppressesExpiry();
    void recoveryCallbackReentersBeforeOuterScheduling();
    void resetCancelsScheduledLoss();
    void lossCallbackSurvivesOwnerDestruction();
};

void GpsObservationTest::newerInaccurateFixSuppressesExpiry()
{
    GpsObservation observation;
    QStringList events;
    observation.connectLossClock(this, [] { return true; }, [&] { events << QStringLiteral("lost"); });
    const auto now = QDateTime::currentDateTimeUtc();
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), now);
    observation.observe(fix, false);
    observation.schedule(fix, [] {});
    QCOMPARE(observation.lossCheckInterval(), 18'000);
    auto newer = fix;
    newer.setTimestamp(now.addSecs(1));
    newer.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 50.0);
    observation.observe(newer, false);
    observation.lossCheckExpired();
    QVERIFY(events.isEmpty());
    QVERIFY(!observation.lost());
    QVERIFY(observation.hasNewerObservation());
}

void GpsObservationTest::recoveryCallbackReentersBeforeOuterScheduling()
{
    GpsObservation observation;
    QStringList events;
    observation.connectLossClock(this, [] { return true; }, [&] {
        events << (observation.lost() ? QStringLiteral("lost") : QStringLiteral("not-lost"));
    });
    const auto now = QDateTime::currentDateTimeUtc();
    const QGeoPositionInfo first(QGeoCoordinate(0, 0), now);
    const QGeoPositionInfo outer(first.coordinate(), now.addSecs(1));
    const QGeoPositionInfo nested(first.coordinate(), now.addSecs(2));
    observation.observe(first, false);
    observation.schedule(first, [] {});
    observation.lossCheckExpired();
    observation.observe(outer, false);
    observation.schedule(outer, [&] {
        events << (observation.lossCheckScheduled() ? QStringLiteral("active") : QStringLiteral("stopped"));
        observation.observe(nested, false);
        observation.schedule(nested, [] {});
        events << (observation.lossCheckScheduled() ? QStringLiteral("nested-active") : QStringLiteral("nested-stopped"));
    });
    QCOMPARE(events, (QStringList{QStringLiteral("lost"), QStringLiteral("stopped"), QStringLiteral("nested-active")}));
    QCOMPARE(observation.observedTime(), nested.timestamp());
    QCOMPARE(observation.scheduledTime(), outer.timestamp());
    observation.lossCheckExpired();
    QCOMPARE(events.size(), 3);
    QVERIFY(!observation.lost());
}

void GpsObservationTest::resetCancelsScheduledLoss()
{
    GpsObservation observation;
    int losses = 0;
    observation.connectLossClock(this, [] { return true; }, [&] { ++losses; });
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    observation.observe(fix, false);
    observation.schedule(fix, [] {});
    QVERIFY(observation.lossCheckScheduled());
    observation.reset();
    QVERIFY(!observation.lossCheckScheduled());
    QVERIFY(!observation.observedTime().isValid());
    QVERIFY(!observation.scheduledTime().isValid());
    QCOMPARE(losses, 0);
}

void GpsObservationTest::lossCallbackSurvivesOwnerDestruction()
{
    auto observation = std::make_unique<GpsObservation>();
    auto token = std::make_shared<int>(42);
    std::weak_ptr<int> weakToken = token;
    bool survived = false;
    observation->connectLossClock(this, [] { return true; }, [&, token] {
        observation.reset();
        survived = !weakToken.expired() && *token == 42;
    });
    token.reset();
    const QGeoPositionInfo fix(QGeoCoordinate(0, 0), QDateTime::currentDateTimeUtc());
    observation->observe(fix, false);
    observation->schedule(fix, [] {});
    observation->lossCheckExpired();
    QVERIFY(survived);
    QVERIFY(weakToken.expired());
}

QTEST_GUILESS_MAIN(GpsObservationTest)
#include "GpsObservationTest.moc"
