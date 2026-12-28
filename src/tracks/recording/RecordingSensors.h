#pragma once

#include "RecordingMetrics.h"
#include "sensors/AntHeartRateSensor.h"
#include "sensors/CyclingSensor.h"
#include "sensors/HeartRateSensor.h"
#include "sensors/MotionSensorSelection.h"

namespace RecordingSensors {

inline std::optional<int> heartRate(const HeartRateSensor &bluetooth, const AntHeartRateSensor &ant)
{
    if (const auto rate = bluetooth.recordingHeartRate())
        return rate;
    return bluetooth.saveWithTrack() ? ant.recordingHeartRate() : std::nullopt;
}

// Resolve on every fix: profiles, permissions and connected devices can
// change while recording. Distance follows the speed preference.
inline RecordingMetrics::CyclingSample motion(const QString &profile, const HeartRateSensor &preferences,
                                              const CyclingSensor &cycling, const CyclingSensor &running)
{
    const auto source = MotionSensorSelection::select(profile, cycling.state() == CyclingSensor::Connected,
                                                       running.state() == CyclingSensor::Connected);
    if (source == MotionSensorSelection::None)
        return {};
    const auto &sensor = source == MotionSensorSelection::Running ? running : cycling;
    RecordingMetrics::CyclingSample sample;
    if (preferences.saveSpeedWithTrack()) {
        sample.speed = sensor.speed();
        if (sensor.hasDistance())
            sample.distance = sensor.distance();
    }
    if (preferences.saveCadenceWithTrack())
        sample.cadence = sensor.cadence();
    return sample;
}

}
