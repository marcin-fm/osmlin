#pragma once

#include <QDateTime>

namespace LiveUpdateSchedule {

enum Frequency { Off, Hourly, Daily, Weekly };
enum TimeOfDay { Morning, Night };

struct Preferences {
    Frequency frequency = Off;
    TimeOfDay timeOfDay = Night;
    bool wifiOnly = false;
};

struct Check {
    QDateTime next;
    QDateTime retry;
    int retries = 0;
    bool fixedWeekly = false;
    bool fixedDaily = false;
};

enum class Attempt { NotDue, RequiresWifi, Start };

Preferences readPreferences(int frequency, int timeOfDay, bool wifiOnly);
QDateTime nextRegularCheck(const QDateTime &now, const Preferences &preferences);
Check initialCheck(const QDateTime &now, const Preferences &preferences, bool immediate);
Check afterAttempt(const QDateTime &now, const Preferences &preferences, const Check &previous, bool successful);
QDateTime nextAttempt(const Check &check);
Attempt attemptFor(const QDateTime &now, const Preferences &preferences, const Check &check);

}
