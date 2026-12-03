#pragma once

#include <limits>
#include <optional>
#include <QtTypes>

class NavigationZoom
{
public:
    struct Scale {
        double coefficient;
        double minimumDistance;
    };

    static constexpr Scale farthest{1, 400};
    static constexpr Scale far{1.4, 200};
    static constexpr Scale close{2, 50};

    struct Maneuver {
        qsizetype index;
        double distance;
    };

    std::optional<double> lookAhead(double speed, Scale scale, std::optional<Maneuver> maneuver);
    void reset();
    void clearManeuver() { m_focusedManeuver.reset(); }

private:
    double m_previousSpeed = std::numeric_limits<double>::quiet_NaN();
    double m_currentSpeed = std::numeric_limits<double>::quiet_NaN();
    std::optional<qsizetype> m_focusedManeuver;
};
