#pragma once

#include <QGeoPositionInfo>
#include <cmath>

namespace LocationRadius {
// The option indices match Android MarkerDisplayOption and its exported names.
enum Option { Off, Resting, Navigation, Both };

inline bool visible(int option, bool moving, bool snapped, double accuracy)
{
    return !snapped && std::isfinite(accuracy) && accuracy > 0
        && (option == Both || (moving ? option == Navigation : option == Resting));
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
