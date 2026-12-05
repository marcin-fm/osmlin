#pragma once

#include <QBluetoothDeviceInfo>
#include <QByteArrayView>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QtQmlIntegration>

#include <optional>

class ApplicationProfiles;
class QBluetoothDeviceDiscoveryAgent;
class QLowEnergyController;
class QLowEnergyService;
class QSettings;

class HeartRateSensor : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged FINAL)
    Q_PROPERTY(State state READ state NOTIFY stateChanged FINAL)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged FINAL)
    Q_PROPERTY(QString savedName READ savedName NOTIFY savedDeviceChanged FINAL)
    Q_PROPERTY(QString savedAddress READ savedAddress NOTIFY savedDeviceChanged FINAL)
    Q_PROPERTY(int beatsPerMinute READ beatsPerMinute NOTIFY readingChanged FINAL)
    Q_PROPERTY(bool saveWithTrack READ saveWithTrack WRITE setSaveWithTrack NOTIFY trackPreferenceChanged FINAL)
    Q_PROPERTY(bool saveSpeedWithTrack READ saveSpeedWithTrack WRITE setSaveSpeedWithTrack NOTIFY trackPreferenceChanged FINAL)
    Q_PROPERTY(bool saveCadenceWithTrack READ saveCadenceWithTrack WRITE setSaveCadenceWithTrack NOTIFY trackPreferenceChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)

public:
    enum State { Idle, Scanning, Connecting, Connected };
    Q_ENUM(State)

    HeartRateSensor(QSettings &settings, const ApplicationProfiles &profiles);

    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);
    State state() const { return m_state; }
    QVariantList devices() const;
    QString savedName() const { return m_savedDevice.name(); }
    QString savedAddress() const;
    int beatsPerMinute() const { return m_reading; }
    bool saveWithTrack() const { return m_saveWithTrack; }
    void setSaveWithTrack(bool save);
    bool saveSpeedWithTrack() const;
    void setSaveSpeedWithTrack(bool save);
    bool saveCadenceWithTrack() const;
    void setSaveCadenceWithTrack(bool save);
    QString error() const { return m_error; }
    std::optional<int> recordingHeartRate() const;
    static std::optional<int> decodeMeasurement(QByteArrayView packet);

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
    void readingChanged();
    void trackPreferenceChanged();
    void errorChanged();

private:
    friend class MapViewTest;
    QString trackPreferenceKey() const;
    void restoreTrackPreference();
    void finishScan();
    void addDevice(const QBluetoothDeviceInfo &device);
    void startConnection(const QBluetoothDeviceInfo &device);
    void openHeartRateService();
    void failConnection(const QString &error);
    void setReading(int beatsPerMinute);
    void setState(State state);
    void setError(const QString &error);

    QSettings &m_settings;
    const ApplicationProfiles &m_profiles;
    QBluetoothDeviceDiscoveryAgent *m_scanner = nullptr;
    QLowEnergyController *m_controller = nullptr;
    QLowEnergyService *m_service = nullptr;
    QHash<QString, QBluetoothDeviceInfo> m_devices;
    QBluetoothDeviceInfo m_savedDevice;
    QTimer m_connectionTimer;
    QTimer m_readingTimer;
    QElapsedTimer m_sampleAge;
    QString m_error;
    State m_state = Idle;
    int m_reading = 0;
    bool m_enabled = false;
    bool m_saveWithTrack = true;
};
