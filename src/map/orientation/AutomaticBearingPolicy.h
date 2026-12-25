#pragma once

namespace AutomaticBearingPolicy
{
    bool shouldRotate(double bearing, double requestedAzimuth, bool acceptZeroBearing);
}
