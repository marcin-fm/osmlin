#include "MapViewportTelemetry.h"

MapViewportTelemetry::MapViewportTelemetry(QQuickItem *parent)
    : QQuickFramebufferObject(parent)
{
    connect(&m_frameRateMonitor, &FrameRateMonitor::rateChanged,
            this, &MapViewportTelemetry::framesPerSecondChanged);
}

void MapViewportTelemetry::setMeasureFrameRate(bool enabled)
{
    if (measureFrameRate() == enabled)
        return;
    m_frameRateMonitor.setEnabled(enabled);
    update();
    emit measureFrameRateChanged();
}

void MapViewportTelemetry::setMeasureCameraDistances(bool enabled)
{
    if (m_measureCameraDistances == enabled)
        return;
    m_measureCameraDistances = enabled;
    ++m_cameraDistanceRevision;
    if (!enabled)
        reportCameraDistances(0, 0);
    update();
    emit measureCameraDistancesChanged();
}

void MapViewportTelemetry::reportCameraDistances(double cameraDistance, double targetDistance)
{
    if (m_cameraDistance == cameraDistance && m_targetDistance == targetDistance)
        return;
    m_cameraDistance = cameraDistance;
    m_targetDistance = targetDistance;
    emit cameraDistancesChanged();
}

