#include "Obd2GattTransport.h"

#include <QBluetoothDeviceInfo>
#include <QLowEnergyService>

#include <algorithm>
#include <cstring>

Obd2GattTransport::Obd2GattTransport(const QBluetoothDeviceInfo &device, QObject *parent)
    : QIODevice(parent),
      m_controller(QLowEnergyController::createCentral(device, this)),
      m_advertisedServices(device.serviceUuids())
{
    connect(m_controller, &QLowEnergyController::connected, m_controller, &QLowEnergyController::discoverServices);
    connect(m_controller, &QLowEnergyController::discoveryFinished, this, [this] {
        const auto services = m_controller->services();
        for (const auto &uuid : m_advertisedServices) {
            if (services.contains(uuid) && !m_candidates.contains(uuid))
                m_candidates.append(uuid);
        }
        for (const auto &uuid : services) {
            // ELM327 adapters expose a vendor service; skip Bluetooth SIG profiles.
            bool isShort = false;
            const auto shortUuid = uuid.toUInt16(&isShort);
            if ((uuid.minimumSize() == 16 || (isShort && shortUuid >= 0xff00)) && !m_candidates.contains(uuid))
                m_candidates.append(uuid);
        }
        discoverNextService();
    });
    connect(m_controller, &QLowEnergyController::errorOccurred, this, [this] {
        emit failed(m_controller->errorString());
    });
    connect(m_controller, &QLowEnergyController::disconnected, this, [this] {
        emit failed(tr("The OBD adapter disconnected."));
    });
}

void Obd2GattTransport::connectToDevice()
{
    m_controller->connectToDevice();
}

QBluetoothUuid Obd2GattTransport::serviceUuid() const
{
    return m_service ? m_service->serviceUuid() : QBluetoothUuid{};
}

void Obd2GattTransport::close()
{
    m_controller->disconnect(this);
    if (m_service)
        m_service->disconnect(this);
    QIODevice::close();
    m_controller->disconnectFromDevice();
}

void Obd2GattTransport::discoverNextService()
{
    if (m_service) {
        m_service->disconnect(this);
        m_service->deleteLater();
        m_service = nullptr;
    }
    m_notify = {};
    m_write = {};
    m_subscription = {};
    m_subscriptionValue.clear();

    while (!m_candidates.isEmpty() && !m_service)
        m_service = m_controller->createServiceObject(m_candidates.takeFirst(), this);
    if (!m_service) {
        emit failed(tr("The Bluetooth LE adapter does not provide an OBD command channel."));
        return;
    }

    connect(m_service, &QLowEnergyService::stateChanged, this, [this](QLowEnergyService::ServiceState state) {
        if (state == QLowEnergyService::RemoteServiceDiscovered)
            subscribe();
    });
    connect(m_service, &QLowEnergyService::errorOccurred, this, [this] {
        if (isOpen())
            emit failed(tr("The Bluetooth LE adapter could not exchange OBD commands."));
        else
            discoverNextService();
    });
    if (m_service->state() == QLowEnergyService::RemoteServiceDiscovered)
        subscribe();
    else
        m_service->discoverDetails(QLowEnergyService::SkipValueDiscovery);
}

QByteArray Obd2GattTransport::subscriptionValue(QLowEnergyCharacteristic::PropertyTypes properties)
{
    if (properties.testFlag(QLowEnergyCharacteristic::Notify))
        return QLowEnergyCharacteristic::CCCDEnableNotification;
    if (properties.testFlag(QLowEnergyCharacteristic::Indicate))
        return QLowEnergyCharacteristic::CCCDEnableIndication;
    return {};
}

bool Obd2GattTransport::canWrite(QLowEnergyCharacteristic::PropertyTypes properties)
{
    return properties.testFlag(QLowEnergyCharacteristic::Write)
        || properties.testFlag(QLowEnergyCharacteristic::WriteNoResponse);
}

void Obd2GattTransport::subscribe()
{
    for (const auto &characteristic : m_service->characteristics()) {
        const auto properties = characteristic.properties();
        const auto subscription = subscriptionValue(properties);
        if (!m_notify.isValid() && !subscription.isEmpty()) {
            const auto descriptor = characteristic.clientCharacteristicConfiguration();
            if (descriptor.isValid()) {
                m_notify = characteristic;
                m_subscription = descriptor;
                m_subscriptionValue = subscription;
            }
        }
        if (!m_write.isValid() && canWrite(properties))
            m_write = characteristic;
        if (m_notify.isValid() && m_write.isValid())
            break;
    }
    if (!m_notify.isValid() || !m_write.isValid()) {
        discoverNextService();
        return;
    }

    connect(m_service, &QLowEnergyService::descriptorWritten, this,
            [this](const QLowEnergyDescriptor &descriptor, const QByteArray &value) {
        if (isOpen() || descriptor != m_subscription || value != m_subscriptionValue)
            return;
        open(ReadWrite | Unbuffered);
        emit connected();
    });
    connect(m_service, &QLowEnergyService::characteristicChanged, this,
            [this](const QLowEnergyCharacteristic &characteristic, const QByteArray &value) {
        if (!isOpen() || characteristic != m_notify || value.isEmpty())
            return;
        if (value.size() > 4096 - m_received.size()) {
            emit failed(tr("The Bluetooth LE adapter sent an invalid response."));
            return;
        }
        m_received.append(value);
        emit readyRead();
    });
    m_service->writeDescriptor(m_subscription, m_subscriptionValue);
}

qint64 Obd2GattTransport::readData(char *data, qint64 maxSize)
{
    const auto count = std::min<qint64>(maxSize, m_received.size());
    if (count > 0) {
        std::memcpy(data, m_received.constData(), count);
        m_received.remove(0, count);
    }
    return count;
}

qint64 Obd2GattTransport::writeData(const char *data, qint64 size)
{
    if (!m_service || !m_write.isValid())
        return -1;
    const auto mode = m_write.properties().testFlag(QLowEnergyCharacteristic::Write)
        ? QLowEnergyService::WriteWithResponse : QLowEnergyService::WriteWithoutResponse;
    m_service->writeCharacteristic(m_write, QByteArray(data, size), mode);
    return size;
}
