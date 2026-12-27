#include "RouteDeviationAnnouncements.h"

#include <limits>

RouteDeviationAnnouncements::Event RouteDeviationAnnouncements::update(double distance, double threshold, qint64 timestamp)
{
    if (distance > threshold) {
        if (m_repeatAfter && timestamp < m_announcedAt) {
            m_announcedAt = timestamp;
            return None;
        }
        if (m_repeatAfter && quint64(timestamp) - quint64(m_announcedAt) <= quint64(m_repeatAfter))
            return None;
        if (!m_repeatAfter) {
            m_repeatAfter = 60'000;
        } else {
            // Java's long *= 2.5 converts through double, then saturates on overflow.
            const double next = double(m_repeatAfter) * 2.5;
            const auto max = std::numeric_limits<qint64>::max();
            m_repeatAfter = next >= double(max) ? max : qint64(next);
        }
        m_announcedAt = timestamp;
        return OffRoute;
    }
    if (m_repeatAfter && distance < 0.3 * threshold) {
        m_repeatAfter = 0;
        return BackOnRoute;
    }
    return None;
}
