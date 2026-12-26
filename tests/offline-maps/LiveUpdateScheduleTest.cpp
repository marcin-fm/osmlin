#include "offline-maps/LiveUpdateSchedule.h"

#include <QTest>
#include <QTimeZone>

class LiveUpdateScheduleTest : public QObject
{
    Q_OBJECT

private slots:
    void normalizesPreferences();
    void preservesLocalTimeAcrossDaylightSaving();
    void weeklyInitialAlarmAndRetry();
    void weeklyRepeatsKeepElapsedAnchor();
    void dailyRepeatsKeepElapsedAnchor();
    void retriesTwiceWithoutMovingRegularAlarm();
    void hourlyFailureWaitsForRegularAlarm();
    void hourlyRepeatsKeepElapsedAnchor();
    void selectsDueAttemptAndWifiDeferral();
};

using namespace LiveUpdateSchedule;

void LiveUpdateScheduleTest::normalizesPreferences()
{
    const auto invalid = readPreferences(99, -1, true);
    QCOMPARE(invalid.frequency, Off);
    QCOMPARE(invalid.timeOfDay, Night);
    QVERIFY(invalid.wifiOnly);
    const auto valid = readPreferences(Daily, Morning, false);
    QCOMPARE(valid.frequency, Daily);
    QCOMPARE(valid.timeOfDay, Morning);
    QVERIFY(!valid.wifiOnly);
}

void LiveUpdateScheduleTest::preservesLocalTimeAcrossDaylightSaving()
{
    const QTimeZone zone("Europe/Warsaw");
    QVERIFY(zone.isValid());
    const QDateTime now(QDate(2026, 3, 28), QTime(8, 0), zone);
    const auto daily = nextRegularCheck(now, {Daily, Morning, false});
    QCOMPARE(daily, QDateTime(QDate(2026, 3, 29), QTime(8, 0), zone));
    QCOMPARE(now.secsTo(daily), 23 * 60 * 60);
    QCOMPARE(nextRegularCheck(now, {Weekly, Night, false}),
             QDateTime(QDate(2026, 4, 4), QTime(21, 0), zone));
}

void LiveUpdateScheduleTest::weeklyRepeatsKeepElapsedAnchor()
{
    const QTimeZone zone("Europe/Warsaw");
    QVERIFY(zone.isValid());
    const Preferences weekly{Weekly, Morning, false};
    const QDateTime first(QDate(2026, 3, 28), QTime(8, 34, 56, 123), zone);
    const auto due = afterAttempt(first, weekly, {first, {}, 0, true}, true);
    QCOMPARE(due.next, first.addSecs(7 * 24 * 3600));
    QCOMPARE(due.next.time(), QTime(9, 34, 56, 123));
    const auto clockMovedBack = afterAttempt(first.addSecs(-60), weekly, {first, {}, 0, true}, true);
    QCOMPARE(clockMovedBack.next, first);
    QVERIFY(clockMovedBack.fixedWeekly);
    const auto delayed = first.addSecs(17 * 24 * 3600);
    const auto resumed = afterAttempt(delayed, weekly, {first, {}, 0, true}, true);
    QCOMPARE(resumed.next, first.addSecs(21 * 24 * 3600));
    const auto failed = afterAttempt(delayed, weekly, {first, {}, 0, true}, false);
    QCOMPARE(failed.next, resumed.next);
    QCOMPARE(failed.retry, delayed.addSecs(3600));
    const auto manual = afterAttempt(delayed.addSecs(60), weekly, failed, true);
    QCOMPARE(manual.next, resumed.next);
    QVERIFY(!manual.retry.isValid());
    const auto legacy = afterAttempt(delayed, weekly, {{}, {}, 0}, true);
    QCOMPARE(legacy.next, nextRegularCheck(delayed, weekly));
    QVERIFY(legacy.fixedWeekly);
}

void LiveUpdateScheduleTest::weeklyInitialAlarmAndRetry()
{
    const QTimeZone zone("Europe/Warsaw");
    QVERIFY(zone.isValid());
    const QDateTime now(QDate(2026, 3, 28), QTime(12, 34, 56, 123), zone);
    const Preferences weekly{Weekly, Morning, true};
    const QDateTime first(QDate(2026, 3, 29), QTime(8, 34, 56, 123), zone);
    const auto initial = initialCheck(now, weekly, true);
    QCOMPARE(initial.next, first);
    QCOMPARE(nextAttempt(initial), now);
    const auto blocked = afterAttempt(now, weekly, initial, false);
    QCOMPARE(blocked.next, first);
    QCOMPARE(blocked.retries, 1);
    QCOMPARE(nextAttempt(blocked), now.addSecs(3600));
    const auto success = afterAttempt(blocked.retry, weekly, blocked, true);
    QCOMPARE(nextAttempt(success), first);
    QCOMPARE(success.retries, 0);
    const auto regular = afterAttempt(first, weekly, success, true);
    QCOMPARE(regular.next, QDateTime(QDate(2026, 4, 5), QTime(8, 34, 56, 123), zone));
    const auto overdue = afterAttempt(first.addSecs(1), weekly, blocked, false);
    QCOMPARE(overdue.next, regular.next);
    QCOMPARE(overdue.retries, 1);
    QCOMPARE(overdue.retry, first.addSecs(3601));
    const auto switched = initialCheck(now, {Weekly, Night, false}, false);
    QCOMPARE(switched.next, QDateTime(QDate(2026, 3, 29), QTime(21, 34, 56, 123), zone));
    QVERIFY(!switched.retry.isValid());
    QCOMPARE(initialCheck(now, {Daily, Morning, false}, false).next,
             QDateTime(QDate(2026, 3, 29), QTime(8, 34, 56, 123), zone));
    QVERIFY(!initialCheck(now, {Off}, false).next.isValid());
}

void LiveUpdateScheduleTest::dailyRepeatsKeepElapsedAnchor()
{
    const QTimeZone zone("Europe/Warsaw");
    const Preferences daily{Daily, Morning, true};
    const QDateTime now(QDate(2026, 3, 27), QTime(12, 34, 56, 123), zone);
    const auto initial = initialCheck(now, daily, true);
    const QDateTime first(QDate(2026, 3, 28), QTime(8, 34, 56, 123), zone);
    QCOMPARE(initial.next, first);
    QCOMPARE(nextAttempt(initial), now);
    const auto blocked = afterAttempt(now, daily, initial, false);
    QCOMPARE(blocked.next, first);
    QCOMPARE(blocked.retry, now.addSecs(3600));
    QVERIFY(blocked.fixedDaily);
    const auto resumed = afterAttempt(first.addSecs(2 * 86400 + 60), daily, blocked, true);
    QCOMPARE(resumed.next, first.addSecs(3 * 86400));
    QCOMPARE(resumed.next.time(), QTime(9, 34, 56, 123));
    QVERIFY(!resumed.retry.isValid());
    const auto atBoundary = afterAttempt(first.addSecs(86400), daily, blocked, false);
    QCOMPARE(atBoundary.next, first.addSecs(2 * 86400));
    QCOMPARE(atBoundary.retry, first.addSecs(86400 + 3600));
    QCOMPARE(atBoundary.retries, 1);
    const auto clockMovedBack = afterAttempt(first.addSecs(-60), daily, blocked, true);
    QCOMPARE(clockMovedBack.next, first);
    QVERIFY(clockMovedBack.fixedDaily);
    const QDateTime autumn(QDate(2026, 10, 24), QTime(8, 34, 56, 123), zone);
    const auto afterAutumn = afterAttempt(autumn, daily, {autumn, {}, 0, false, true}, true);
    QCOMPARE(afterAutumn.next, autumn.addSecs(86400));
    QCOMPARE(afterAutumn.next.time(), QTime(7, 34, 56, 123));
    const auto legacy = afterAttempt(first, daily, {first, {}, 0}, true);
    QCOMPARE(legacy.next, nextRegularCheck(first, daily));
    QVERIFY(legacy.fixedDaily);
}

void LiveUpdateScheduleTest::retriesTwiceWithoutMovingRegularAlarm()
{
    const QDateTime now(QDate(2026, 12, 1), QTime(21, 0), QTimeZone::UTC);
    const Preferences preferences{Daily, Night, false};
    const auto first = afterAttempt(now, preferences, {}, false);
    const auto tomorrow = now.addDays(1);
    QCOMPARE(first.next, tomorrow);
    QCOMPARE(nextAttempt(first), now.addSecs(3600));
    QCOMPARE(first.retries, 1);
    const auto second = afterAttempt(first.retry, preferences, first, false);
    QCOMPARE(second.next, tomorrow);
    QCOMPARE(nextAttempt(second), now.addSecs(7200));
    QCOMPARE(second.retries, 2);
    const auto exhausted = afterAttempt(second.retry, preferences, second, false);
    QCOMPARE(nextAttempt(exhausted), tomorrow);
    QVERIFY(!exhausted.retry.isValid());
    const auto recovered = afterAttempt(first.retry, preferences, first, true);
    QCOMPARE(nextAttempt(recovered), tomorrow);
    QCOMPARE(recovered.retries, 0);

    // A restart can leave an exhausted retry count until the next regular check.
    auto missedRegularCheck = second;
    missedRegularCheck.retry = {};
    const auto newCycle = afterAttempt(tomorrow, preferences, missedRegularCheck, false);
    QCOMPARE(newCycle.retries, 1);
    QCOMPARE(newCycle.next, tomorrow.addDays(1));
    QCOMPARE(nextAttempt(newCycle), tomorrow.addSecs(3600));
}

void LiveUpdateScheduleTest::hourlyFailureWaitsForRegularAlarm()
{
    const auto now = QDateTime::currentDateTime();
    const auto hourly = afterAttempt(now, {Hourly}, {}, false);
    QCOMPARE(nextAttempt(hourly), now.addSecs(3600));
    QVERIFY(!hourly.retry.isValid());
    QVERIFY(!nextAttempt(afterAttempt(now, {Off}, hourly, false)).isValid());
}

void LiveUpdateScheduleTest::hourlyRepeatsKeepElapsedAnchor()
{
    const QDateTime now(QDate(2026, 12, 1), QTime(10, 23, 45, 123), QTimeZone::UTC);
    const Preferences hourly{Hourly, Morning, false};
    const auto initial = initialCheck(now, hourly, true);
    const auto first = now.addSecs(1);
    QCOMPARE(initial.next, first);
    QCOMPARE(nextAttempt(initial), now);
    QCOMPARE(nextAttempt(initialCheck(now, hourly, false)), first);

    const auto manual = afterAttempt(now, hourly, initial, true);
    QCOMPARE(manual.next, first);
    QVERIFY(!manual.retry.isValid());
    const auto clockMovedBack = afterAttempt(now.addSecs(-3600), hourly, manual, false);
    QCOMPARE(clockMovedBack.next, first);
    QVERIFY(!clockMovedBack.retry.isValid());
    QCOMPARE(afterAttempt(first, hourly, manual, true).next, first.addSecs(3600));
    const auto delayedBoundary = afterAttempt(first.addSecs(2 * 3600), hourly, manual, false);
    QCOMPARE(delayedBoundary.next, first.addSecs(3 * 3600));
    QVERIFY(!delayedBoundary.retry.isValid());

    const auto delayed = first.addSecs(2 * 3600 + 35);
    const auto failed = afterAttempt(delayed, hourly, manual, false);
    QCOMPARE(failed.next, first.addSecs(3 * 3600));
    QVERIFY(!failed.retry.isValid());
    QCOMPARE(afterAttempt(failed.next, hourly, failed, true).next, first.addSecs(4 * 3600));

    const QTimeZone zone("Europe/Warsaw");
    QVERIFY(zone.isValid());
    const QDateTime beforeDst(QDate(2026, 3, 29), QTime(1, 30), zone);
    const auto dst = afterAttempt(beforeDst, hourly, {beforeDst, {}, 0}, true);
    QCOMPARE(dst.next, beforeDst.addSecs(3600));
    QCOMPARE(dst.next.time(), QTime(3, 30));
}

void LiveUpdateScheduleTest::selectsDueAttemptAndWifiDeferral()
{
    const QDateTime now(QDate(2026, 12, 1), QTime(12, 0), QTimeZone::UTC);
    const Preferences daily{Daily, Morning, true};
    QCOMPARE(attemptFor(now, {Off}, {}), Attempt::NotDue);
    QCOMPARE(attemptFor(now, daily, {now.addSecs(1), {}, 0}), Attempt::NotDue);
    QCOMPARE(attemptFor(now, daily, {now.addSecs(-1), {}, 0}), Attempt::RequiresWifi);
    QCOMPARE(attemptFor(now, daily, {{}, now.addSecs(-1), 1}), Attempt::RequiresWifi);
    QCOMPARE(attemptFor(now, daily, {{}, now.addSecs(1), 1}), Attempt::NotDue);
    QCOMPARE(attemptFor(now, daily, {now, {}, 0}), Attempt::RequiresWifi);
    QCOMPARE(attemptFor(now, {Hourly, Morning, false}, {{}, {}, 0}), Attempt::Start);
}

QTEST_APPLESS_MAIN(LiveUpdateScheduleTest)
#include "LiveUpdateScheduleTest.moc"
