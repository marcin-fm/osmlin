#pragma once

#include "map/render-support/FrameRateMonitor.h"
#include <QQuickFramebufferObject>
#include <QtQmlIntegration>

class MapViewRenderer;

// Owns camera-distance and frame-rate observations on the map item.
class MapViewportTelemetry : public QQuickFramebufferObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool measureFrameRate READ measureFrameRate WRITE setMeasureFrameRate NOTIFY measureFrameRateChanged FINAL)
    Q_PROPERTY(double framesPerSecond READ framesPerSecond NOTIFY framesPerSecondChanged FINAL)
    Q_PROPERTY(bool measureCameraDistances READ measureCameraDistances WRITE setMeasureCameraDistances NOTIFY measureCameraDistancesChanged FINAL)
    Q_PROPERTY(double cameraDistance READ cameraDistance NOTIFY cameraDistancesChanged FINAL)
    Q_PROPERTY(double targetDistance READ targetDistance NOTIFY cameraDistancesChanged FINAL)
    Q_PROPERTY(double metersPerPixel READ metersPerPixel NOTIFY mapScaleChanged FINAL)
public:
    explicit MapViewportTelemetry(QQuickItem *parent = nullptr);
    bool measureFrameRate() const { return m_frameRateMonitor.enabled(); }
    void setMeasureFrameRate(bool enabled);
    double framesPerSecond() const { return m_frameRateMonitor.rate(); }
    bool measureCameraDistances() const { return m_measureCameraDistances; }
    void setMeasureCameraDistances(bool enabled);
    double cameraDistance() const { return m_cameraDistance; }
    double targetDistance() const { return m_targetDistance; }
    double metersPerPixel() const { return m_metersPerPixel; }
signals:
    void measureFrameRateChanged();
    void framesPerSecondChanged();
    void measureCameraDistancesChanged();
    void cameraDistancesChanged();
    void mapScaleChanged();
protected:
    friend class MapViewRenderer;
    void reportCameraDistances(double cameraDistance, double targetDistance);
    FrameRateMonitor m_frameRateMonitor;
    bool m_measureCameraDistances = false;
    unsigned m_cameraDistanceRevision = 0;
    double m_cameraDistance = 0;
    double m_targetDistance = 0;
    double m_metersPerPixel = 0;
};
