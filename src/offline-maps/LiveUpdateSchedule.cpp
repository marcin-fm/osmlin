#include "LiveUpdateSchedule.h"

#include <QTimeZone>

namespace LiveUpdateSchedule {

namespace {
constexpr int hourSeconds = 60 * 60;
constexpr int additionalRetries = 2;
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

Check afterAttempt(const QDateTime &now, const Preferences &preferences, const Check &previous, bool successful)
{
    Check result;
    if (preferences.frequency == Off)
        return result;

    // A retry or a manual check before the next alarm does not move that alarm.
    const bool beforeRegularCheck = previous.next > now;
    result.next = beforeRegularCheck ? previous.next : nextRegularCheck(now, preferences);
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

}
