#pragma once

#include <QDateTime>
#include <QGeoPositionInfo>
#include <QTimer>
#include <cmath>
#include <limits>

namespace LocationRadius {
// The option indices match Android MarkerDisplayOption and its exported names.
enum Option { Off, Resting, Navigation, Both };

// Accuracy-radius movement classification only uses a recent location. Keep
// the expiry boundary shared by GUI wake-up scheduling and renderer snapshots.
class Freshness {
public:
    static constexpr qint64 WindowMilliseconds = 120000;

    static bool isFresh(const QDateTime &timestamp, const QDateTime &now)
    {
        if (!timestamp.isValid())
            return false;
        const auto age = timestamp.msecsTo(now);
        return age >= 0 && age <= WindowMilliseconds;
    }

    static int millisecondsUntilStale(const QDateTime &timestamp, const QDateTime &now)
    {
        if (!isFresh(timestamp, now))
            return 0;
        return int(WindowMilliseconds + 1 - timestamp.msecsTo(now));
    }

    static void scheduleExpiry(QTimer &timer, const QDateTime &timestamp, const QDateTime &now)
    {
        timer.stop();
        const auto delay = millisecondsUntilStale(timestamp, now);
        if (delay > 0)
            timer.start(delay);
    }
};

inline bool visible(int option, bool moving, bool snapped, double accuracy)
{
    return !snapped && std::isfinite(accuracy) && accuracy > 0
        && (option == Both || (moving ? option == Navigation : option == Resting));
}

inline bool viewAngleVisible(int option, bool moving, bool snapped, bool fresh,
                             bool compassUp, double heading)
{
    return fresh && !snapped && !compassUp && std::isfinite(heading)
        && (option == Both || (moving ? option == Navigation : option == Resting));
}

inline double trueHeading(double magnetic, double declination)
{
    if (!std::isfinite(magnetic) || !std::isfinite(declination))
        return std::numeric_limits<double>::quiet_NaN();
    const double result = std::fmod(magnetic + declination, 360.0);
    return result < 0 ? result + 360.0 : result;
}

class BearingState {
public:
    bool update(const QGeoPositionInfo &fix, bool routing, bool snapped, bool fresh)
    {
        const bool bearing = fix.isValid() && fix.hasAttribute(QGeoPositionInfo::Direction)
            && std::isfinite(fix.attribute(QGeoPositionInfo::Direction));
        const bool valid = (bearing && fix.attribute(QGeoPositionInfo::Direction) != 0)
            || (routing && m_cached);
        const bool speed = !fix.hasAttribute(QGeoPositionInfo::GroundSpeed)
            || fix.attribute(QGeoPositionInfo::GroundSpeed) > 0.1;
        const bool moving = fresh && fix.isValid() && valid && (speed || snapped);
        if (moving != m_moving) {
            m_moving = moving;
            m_cached = false;
        }
        if (fresh && bearing)
            m_cached = true;
        return moving;
    }

    void reset() { m_cached = false; m_moving = false; }

private:
    bool m_cached = false;
    bool m_moving = false;
};
}
