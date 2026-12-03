#pragma once

#include <QIODevice>
#include <QLowEnergyCharacteristic>
#include <QLowEnergyController>
#include <QLowEnergyDescriptor>

class QBluetoothDeviceInfo;
class QLowEnergyService;

class Obd2GattTransport final : public QIODevice
{
    Q_OBJECT

public:
    explicit Obd2GattTransport(const QBluetoothDeviceInfo &device, QObject *parent = nullptr);

    void connectToDevice();
    QBluetoothUuid serviceUuid() const;
    void close() override;
    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override { return m_received.size() + QIODevice::bytesAvailable(); }

signals:
    void connected();
    void failed(const QString &error);

private:
    friend class MapViewTest;
    static QByteArray subscriptionValue(QLowEnergyCharacteristic::PropertyTypes properties);
    static bool canWrite(QLowEnergyCharacteristic::PropertyTypes properties);
    qint64 readData(char *data, qint64 maxSize) override;
    qint64 writeData(const char *data, qint64 size) override;
    void discoverNextService();
    void subscribe();

    QLowEnergyController *m_controller;
    QList<QBluetoothUuid> m_advertisedServices;
    QList<QBluetoothUuid> m_candidates;
    QLowEnergyService *m_service = nullptr;
    QLowEnergyCharacteristic m_notify;
    QLowEnergyCharacteristic m_write;
    QLowEnergyDescriptor m_subscription;
    QByteArray m_subscriptionValue;
    QByteArray m_received;
};
