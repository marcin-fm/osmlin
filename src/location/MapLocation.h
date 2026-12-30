#pragma once

#include <QDateTime>
#include <QGeoPositionInfo>
#include <QObject>
#include <QString>
#include <QList>
#include <QTimer>
#include <QtQmlIntegration>

#include <limits>
#include <functional>

class QGeoPositionInfoSource;

// MapViewTrackingUtilities / MyLocationButton on Linux.
class MapLocation : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(bool following READ following NOTIFY followingChanged FINAL)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged FINAL)
    Q_PROPERTY(bool waiting READ waiting NOTIFY messageChanged FINAL)
    Q_PROPERTY(QGeoCoordinate coordinate READ coordinate NOTIFY fixChanged FINAL)
    Q_PROPERTY(QGeoCoordinate deviceCoordinate READ deviceCoordinate NOTIFY deviceCoordinateChanged FINAL)
    Q_PROPERTY(double displaySpeed READ displaySpeed NOTIFY displaySpeedChanged FINAL)

public:
    explicit MapLocation(QGeoPositionInfoSource *source = nullptr, QObject *parent = nullptr,
                         std::function<QDateTime()> now = QDateTime::currentDateTimeUtc);

    bool following() const;
    QString message() const;
    bool waiting() const { return m_waiting; }
    QGeoPositionInfo fix() const;
    QGeoCoordinate coordinate() const { return m_fix.coordinate(); }
    QGeoCoordinate deviceCoordinate() const { return m_deviceFix.coordinate(); }
    double displaySpeed() const { return m_displaySpeed; }
    Q_INVOKABLE double averageSpeed(qint64 now) const;
    Q_INVOKABLE double magneticBearing(const QGeoCoordinate &origin, const QGeoCoordinate &destination, qint64 now) const;
    Q_INVOKABLE double relativeBearing(const QGeoCoordinate &destination, double compassHeading, qint64 now) const;

    Q_INVOKABLE void recenter();
    Q_INVOKABLE bool startUpdates();
    void unlink();
    enum class SimulationSource { Navigation, Gpx };
    void beginSimulation(SimulationSource source = SimulationSource::Navigation);
    void setSimulatedFix(const QGeoPositionInfo &fix, bool recordGpxFix = true);
    void setEstimatedFix(const QGeoPositionInfo &fix);
    void clearEstimatedFix();
    void clearLostFix();
    void endSimulation();

public slots:
    void prepareForSleep(bool sleeping);

signals:
    void followingChanged();
    void messageChanged();
    void fixChanged();
    void deviceCoordinateChanged();
    void positionForNavigation(const QGeoPositionInfo &fix, bool estimated);
    void displaySpeedChanged();
    void deviceFixChanged(const QGeoPositionInfo &fix);
    void recordingFix(const QGeoPositionInfo &fix);
    void deviceFixProcessed(const QGeoPositionInfo &fix, bool displayed);
    void devicePositionUpdated(const QGeoCoordinate &coordinate);
    void centerRequested(const QGeoCoordinate &coordinate, float minimumZoom);
    void updatesStopped();
    void suspending();

private:
    void invalidateDeviceFix();
    QGeoPositionInfo currentDeviceFix() const;
    Q_SLOT void refreshDeviceFix();
    void scheduleRefresh();
    std::function<QDateTime()> m_now;
    QTimer m_refresh;
    QGeoPositionInfo m_fallback;
    QDateTime m_recoveryTime;
    void connectSource();
    bool acceptFix(const QGeoPositionInfo &fix, const char *origin);
    void displayFix(const QGeoPositionInfo &fix, bool estimated = false, bool updateNavigation = true);
    void setMessage(const QString &message, bool waiting = false);

    QGeoPositionInfoSource *m_source;
    QGeoPositionInfo m_fix;
    quint64 m_displayGeneration = 0;
    int m_displayDepth = 0;
    QGeoPositionInfo m_deviceFix;
    QString m_message;
    bool m_waiting = false;
    double m_displaySpeed = std::numeric_limits<double>::quiet_NaN();
    bool m_following = false;
    bool m_started = false;
    bool m_sleeping = false;
    bool m_restartOnWake = false;
    bool m_waitingForFreshFix = false;
    bool m_returnPending = false;
    bool m_simulating = false;
    quint64 m_simulationGeneration = 0;
    bool m_recordGpxSimulation = false;
    bool m_estimated = false;
    QList<QPair<qint64, double>> m_speedSamples;
};
