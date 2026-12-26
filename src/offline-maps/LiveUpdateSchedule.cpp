#include "LiveUpdateSchedule.h"

#include <QTimeZone>

namespace LiveUpdateSchedule {

namespace {
constexpr int hourSeconds = 60 * 60;
constexpr int additionalRetries = 2;
constexpr qint64 hourMilliseconds = hourSeconds * 1000LL;
constexpr qint64 dayMilliseconds = 24 * hourMilliseconds;
constexpr qint64 weekMilliseconds = 7 * dayMilliseconds;
}

Preferences readPreferences(int frequency, int timeOfDay, bool wifiOnly)
{
    return {
        frequency >= Hourly && frequency <= Weekly ? static_cast<Frequency>(frequency) : Off,
        timeOfDay == Morning ? Morning : Night,
        wifiOnly
    };
}

QDateTime nextRegularCheck(const QDateTime &now, const Preferences &preferences)
{
    switch (preferences.frequency) {
    case Off:
        return {};
    case Hourly:
        return now.addSecs(hourSeconds);
    case Daily:
    case Weekly: {
        const auto day = now.date().addDays(preferences.frequency == Daily ? 1 : 7);
        const int hour = preferences.timeOfDay == Morning ? 8 : 21;
        return QDateTime(day, QTime(hour, 0), now.timeZone());
    }
    }
    return {};
}

Check initialCheck(const QDateTime &now, const Preferences &preferences, bool immediate)
{
    if (preferences.frequency == Hourly)
        return {now.addSecs(1), immediate ? now : QDateTime(), 0};
    if (preferences.frequency == Weekly || preferences.frequency == Daily) {
        const int hour = preferences.timeOfDay == Morning ? 8 : 21;
        const QTime time(hour, now.time().minute(), now.time().second(), now.time().msec());
        const QDateTime first(now.date().addDays(1), time, now.timeZone());
        return {first, immediate ? now : QDateTime(), 0,
                preferences.frequency == Weekly, preferences.frequency == Daily};
    }
    return {immediate && preferences.frequency != Off ? now : nextRegularCheck(now, preferences), {}, 0};
}

Check afterAttempt(const QDateTime &now, const Preferences &preferences, const Check &previous, bool successful)
{
    Check result;
    if (preferences.frequency == Off)
        return result;

    // A retry or a manual check before the next alarm does not move that alarm.
    const bool beforeRegularCheck = previous.next > now;
    if (beforeRegularCheck) {
        result.next = previous.next;
        result.fixedWeekly = previous.fixedWeekly;
        result.fixedDaily = previous.fixedDaily;
    } else if (preferences.frequency == Hourly && previous.next.isValid()) {
        const qint64 elapsed = previous.next.msecsTo(now);
        result.next = previous.next.addMSecs((elapsed / hourMilliseconds + 1) * hourMilliseconds);
    } else if (preferences.frequency == Weekly && previous.fixedWeekly && previous.next.isValid()) {
        // Advance the persisted alarm anchor by whole elapsed weeks, not from
        // delivery time: delayed due checks must not drift the repeating alarm.
        const qint64 elapsed = previous.next.msecsTo(now);
        result.next = previous.next.addMSecs((elapsed / weekMilliseconds + 1) * weekMilliseconds);
        result.fixedWeekly = true;
    } else if (preferences.frequency == Daily && previous.fixedDaily && previous.next.isValid()) {
        const qint64 elapsed = previous.next.msecsTo(now);
        result.next = previous.next.addMSecs((elapsed / dayMilliseconds + 1) * dayMilliseconds);
        result.fixedDaily = true;
    } else {
        result.next = nextRegularCheck(now, preferences);
        // Legacy weekly entries have no reliable anchor provenance. Preserve
        // the pending check, then seed a new fixed cadence from legacy behavior.
        result.fixedWeekly = preferences.frequency == Weekly;
        result.fixedDaily = preferences.frequency == Daily;
    }
    const int retries = beforeRegularCheck ? previous.retries : 0;
    if (!successful && preferences.frequency != Hourly && retries < additionalRetries) {
        result.retry = now.addSecs(hourSeconds);
        result.retries = retries + 1;
    }
    return result;
}

QDateTime nextAttempt(const Check &check)
{
    if (check.retry.isValid() && (!check.next.isValid() || check.retry < check.next))
        return check.retry;
    return check.next;
}

Attempt attemptFor(const QDateTime &now, const Preferences &preferences, const Check &check)
{
    if (preferences.frequency == Off)
        return Attempt::NotDue;
    const auto due = nextAttempt(check);
    if (due.isValid() && due > now)
        return Attempt::NotDue;
    return preferences.wifiOnly ? Attempt::RequiresWifi : Attempt::Start;
}

}
