#pragma once

#include <cmath>

namespace PinchActivationPolicy {

struct State
{
    bool zooming = false;
    bool rotating = false;

    void reset()
    {
        zooming = false;
        rotating = false;
    }

    void update(double zoomDelta, double rotation, bool northUp)
    {
        const double zoom = std::abs(zoomDelta);
        zooming = zooming || zoom > 0.15;
        const double rotationThreshold =
            !zooming ? 5 : zoom >= 1.5 ? 40 : zoom >= 0.6 ? 20 : 15;
        if (!northUp)
            rotating = rotating || std::abs(rotation) >= rotationThreshold;
    }
};

} // namespace PinchActivationPolicy
