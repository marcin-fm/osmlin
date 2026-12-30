#pragma once

#include "map/gestures/TwoFingerGesturePolicy.h"
#include <QCompass>
#include <QElapsedTimer>
#include <QtGlobal>
#include <limits>

// State shared by gesture handling, orientation policy and render synchronization.
struct MapOrientationState
{
    bool gestureActive = false;
    TwoFingerGesturePolicy::Mode twoFingerMode = TwoFingerGesturePolicy::Mode::Pending;
    float gestureElevation = 90;
    float elevation = 90;
    float preferredTilt = 90;
    quint64 orientationRevision = 0;
    float azimuth = 0;
    float manualAzimuth = 0;
    float requestedAzimuth = 0;
    QCompass compass;
    bool relativeBearingEnabled = false;
    double compassHeading = std::numeric_limits<double>::quiet_NaN();
    QElapsedTimer northReset;
};
