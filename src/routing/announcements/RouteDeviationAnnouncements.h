#pragma once

#include <QtGlobal>

class RouteDeviationAnnouncements
{
public:
    enum Event { None, OffRoute, BackOnRoute };

    Event update(double distance, double threshold, qint64 timestamp);
    void reset() { m_repeatAfter = 0; }

private:
    friend class MapViewTest;
    friend class SpokenManeuverTest;
    qint64 m_announcedAt = 0;
    qint64 m_repeatAfter = 0;
};
