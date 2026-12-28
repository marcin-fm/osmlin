#pragma once

#include "CyclingMeasurement.h"

#include <QBluetoothDeviceInfo>
#include <QHash>
#include <QLowEnergyCharacteristic>
#include <QObject>
#include <QTimer>
#include <QtQmlIntegration>

class QBluetoothDeviceDiscoveryAgent;
class QLowEnergyController;
class QLowEnergyService;
class QSettings;

class CyclingSensor : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(bool runningService READ runningService CONSTANT FINAL)
    Q_PROPERTY(bool powerService READ powerService CONSTANT FINAL)
    Q_PROPERTY(bool temperatureService READ temperatureService CONSTANT FINAL)
    Q_PROPERTY(bool hasTemperature READ hasTemperature NOTIFY readingChanged FINAL)
    Q_PROPERTY(double temperature READ temperature NOTIFY readingChanged FINAL)
    Q_PROPERTY(int power READ power NOTIFY readingChanged FINAL)
    Q_PROPERTY(bool hasPower READ hasPower NOTIFY readingChanged FINAL)
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged FINAL)
    Q_PROPERTY(State state READ state NOTIFY stateChanged FINAL)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged FINAL)
    Q_PROPERTY(QString savedName READ savedName NOTIFY savedDeviceChanged FINAL)
    Q_PROPERTY(QString savedAddress READ savedAddress NOTIFY savedDeviceChanged FINAL)
    Q_PROPERTY(double wheelCircumference READ wheelCircumference WRITE setWheelCircumference NOTIFY wheelCircumferenceChanged FINAL)
    Q_PROPERTY(double speed READ speed NOTIFY readingChanged FINAL)
    Q_PROPERTY(double cadence READ cadence NOTIFY readingChanged FINAL)
    Q_PROPERTY(double distance READ distance NOTIFY readingChanged FINAL)
    Q_PROPERTY(bool hasDistance READ hasDistance NOTIFY readingChanged FINAL)
    Q_PROPERTY(double stride READ stride NOTIFY readingChanged FINAL)
    Q_PROPERTY(bool running READ running NOTIFY readingChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
public:
    enum Service { Cycling, Running, Power, Temperature };
    enum State { Idle, Scanning, Connecting, Connected };
    Q_ENUM(State)
    struct RunningMeasurement {
        double speed;
        double cadence;
        std::optional<double> stride;
        std::optional<double> distance;
        bool running;
    };
    explicit CyclingSensor(QSettings &settings, Service service = Cycling);
    static std::optional<RunningMeasurement> decodeRunningMeasurement(QByteArrayView bytes);
    bool runningService() const { return m_serviceType == Running; }
    bool powerService() const { return m_serviceType == Power; }
    bool temperatureService() const { return m_serviceType == Temperature; }
    bool hasTemperature() const { return m_temperature.has_value(); }
    double temperature() const { return m_temperature.value_or(0); }
    int power() const { return m_power.value_or(0); }
    bool hasPower() const { return m_power.has_value(); }
    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);
    State state() const { return m_state; }
    QVariantList devices() const;
    QString savedName() const { return m_saved.name(); }
    QString savedAddress() const;
    double wheelCircumference() const { return m_circumference; }
    void setWheelCircumference(double value);
    double speed() const { return m_speed; }
    double cadence() const { return m_cadence; }
    double distance() const { return m_distance; }
    double stride() const { return m_stride; }
    bool running() const { return m_running; }
    bool hasDistance() const { return runningService() ? m_distance >= 0 : m_lastWheel.has_value(); }
    QString error() const { return m_error; }
    Q_INVOKABLE void scan();
    Q_INVOKABLE void stopScan();
    Q_INVOKABLE void connectToDevice(const QString &address);
    Q_INVOKABLE void reconnect();
    Q_INVOKABLE void disconnectDevice();
    Q_INVOKABLE void forgetDevice();
signals:
    void enabledChanged();
    void stateChanged();
    void devicesChanged();
    void savedDeviceChanged();
    void wheelCircumferenceChanged();
    void readingChanged();
    void errorChanged();
private:
    friend class MapViewTest;
    friend class ThermometerTest;
    void startConnection(const QBluetoothDeviceInfo &device);
    void addDiscoveredDevice(const QBluetoothDeviceInfo &device);
    void openService();
    QByteArray subscriptionValue(QLowEnergyCharacteristic::PropertyTypes properties) const;
    bool subscriptionConfirmed(bool expectedDescriptor, const QByteArray &value) const;
    void updateMeasurement(const QByteArray &bytes);
    void restoreWheelCircumference();
    void fail(const QString &error);
    void setState(State state);
    QSettings &m_settings;
    const Service m_serviceType;
    const QString m_deviceKey;
    QBluetoothDeviceDiscoveryAgent *m_scanner = nullptr;
    QLowEnergyController *m_controller = nullptr;
    QLowEnergyService *m_service = nullptr;
    QHash<QString, QBluetoothDeviceInfo> m_devices;
    QBluetoothDeviceInfo m_saved;
    QTimer m_timeout;
    QTimer m_wheelIdle;
    QTimer m_crankIdle;
    CyclingMeasurement m_decoder;
    std::optional<CyclingMeasurement::Event> m_lastWheel;
    std::optional<CyclingMeasurement::Event> m_lastCrank;
    QString m_error;
    State m_state = Idle;
    double m_circumference = 2.086;
    double m_speed = -1;
    double m_cadence = -1;
    double m_distance = 0;
    double m_stride = -1;
    bool m_enabled = false;
    bool m_running = false;
    std::optional<int> m_power;
    std::optional<double> m_temperature;
};
