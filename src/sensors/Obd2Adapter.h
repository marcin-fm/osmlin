#pragma once

#include "Obd2Session.h"

#include <QBluetoothAddress>
#include <QBluetoothDeviceInfo>
#include <QHash>
#include <QVariantList>
#include <QtQmlIntegration>

class QBluetoothDeviceDiscoveryAgent;
class QBluetoothSocket;
class Obd2GattTransport;
class QSettings;

class Obd2Adapter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged FINAL)
    Q_PROPERTY(State state READ state NOTIFY stateChanged FINAL)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged FINAL)
    Q_PROPERTY(QString savedName READ savedName NOTIFY savedDeviceChanged FINAL)
    Q_PROPERTY(QString savedAddress READ savedAddress NOTIFY savedDeviceChanged FINAL)
    Q_PROPERTY(Transport savedTransport READ savedTransport NOTIFY savedDeviceChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
    Q_PROPERTY(int speedKmh READ speedKmh NOTIFY readingsChanged FINAL)
    Q_PROPERTY(int engineRpm READ engineRpm NOTIFY readingsChanged FINAL)
    Q_PROPERTY(QVariantMap metrics READ metrics NOTIFY readingsChanged FINAL)
    Q_PROPERTY(bool autoReconnect READ autoReconnect WRITE setAutoReconnect NOTIFY autoReconnectChanged FINAL)

public:
    enum State { Idle, Scanning, Connecting, Connected };
    Q_ENUM(State)
    enum Transport { Classic, BluetoothLe };
    Q_ENUM(Transport)

    explicit Obd2Adapter(QSettings &settings);
    ~Obd2Adapter() override;
    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);
    State state() const { return m_state; }
    QVariantList devices() const;
    QString savedName() const { return m_savedName; }
    QString savedAddress() const { return m_savedAddress.isNull() ? QString() : m_savedAddress.toString(); }
    Transport savedTransport() const { return m_savedTransport; }
    QString error() const { return m_error; }
    int speedKmh() const { return m_session.speedKmh(); }
    int engineRpm() const { return m_session.engineRpm(); }
    QVariantMap metrics() const;
    bool autoReconnect() const { return m_autoReconnect; }
    void setAutoReconnect(bool enabled);

    Q_INVOKABLE void scan(Transport transport = Classic);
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
    void errorChanged();
    void readingsChanged();
    void autoReconnectChanged();

private:
    friend class MapViewTest;
    void startConnection(QBluetoothDeviceInfo device, Transport transport);
    void rememberDevice(const QBluetoothDeviceInfo &device, Transport transport);
    void fail(const QString &error);
    void setState(State state);
    void setError(const QString &error);

    QSettings &m_settings;
    Obd2Session m_session;
    QBluetoothDeviceDiscoveryAgent *m_scanner = nullptr;
    QBluetoothSocket *m_socket = nullptr;
    Obd2GattTransport *m_gatt = nullptr;
    QHash<QString, QBluetoothDeviceInfo> m_devices;
    QBluetoothAddress m_savedAddress;
    QString m_savedName;
    QBluetoothUuid m_savedService;
    Transport m_savedTransport = Classic;
    Transport m_scanTransport = Classic;
    QTimer m_connectionTimer;
    QTimer m_scanTimer;
    QTimer m_retryTimer;
    QString m_error;
    State m_state = Idle;
    bool m_enabled = false;
    bool m_autoReconnect = false;
    bool m_retryArmed = false;
};
