#include "CyclingSensor.h"
#include "BleTemperatureMeasurement.h"

#include "LowEnergyDiscovery.h"
#include <QBluetoothUuid>
#include <QLowEnergyController>
#include <QLowEnergyService>
#include <QSettings>
#include <QtEndian>

#include <cmath>
#include <utility>

namespace {
const QBluetoothUuid cccdUuid(QBluetoothUuid::DescriptorType::ClientCharacteristicConfiguration);
const auto circumferenceKey = QStringLiteral("plugins/osmand.antplus/wheelCircumference");

QBluetoothUuid serviceUuid(CyclingSensor::Service service)
{
    if (service == CyclingSensor::Temperature)
        return QBluetoothUuid(quint16(0x1809));
    if (service == CyclingSensor::Power)
        return QBluetoothUuid(quint16(0x1818));
    return QBluetoothUuid(quint16(service == CyclingSensor::Running ? 0x1814 : 0x1816));
}

QBluetoothUuid measurementUuid(CyclingSensor::Service service)
{
    if (service == CyclingSensor::Temperature)
        return QBluetoothUuid(quint16(0x2a1c));
    if (service == CyclingSensor::Power)
        return QBluetoothUuid(quint16(0x2a63));
    return QBluetoothUuid(quint16(service == CyclingSensor::Running ? 0x2a53 : 0x2a5b));
}
}

CyclingSensor::CyclingSensor(QSettings &settings, Service service)
    : m_settings(settings)
    , m_serviceType(service)
    , m_deviceKey(service == Temperature ? QStringLiteral("plugins/osmand.antplus/temperatureSensor")
                  : service == Power ? QStringLiteral("plugins/osmand.antplus/powerSensor")
                  : service == Running ? QStringLiteral("plugins/osmand.antplus/runningSensor")
                                       : QStringLiteral("plugins/osmand.antplus/cyclingSensor"))
    , m_distance(service == Running ? -1 : 0)
{
    const auto saved = settings.value(m_deviceKey).toMap();
    const QBluetoothAddress address(saved.value(QStringLiteral("address")).toString());
    if (!address.isNull()) {
        m_saved = QBluetoothDeviceInfo(address, saved.value(QStringLiteral("name")).toString(), 0);
        m_saved.setCoreConfigurations(QBluetoothDeviceInfo::LowEnergyCoreConfiguration);
    }
    restoreWheelCircumference();
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(15000);
    connect(&m_timeout, &QTimer::timeout, this, [this] { fail(tr("The sensor did not respond.")); });
    for (auto *timer : {&m_wheelIdle, &m_crankIdle}) {
        timer->setSingleShot(true);
        timer->setInterval(10000);
    }
    connect(&m_wheelIdle, &QTimer::timeout, this, [this] {
        if (powerService()) {
            m_power.reset();
            emit readingChanged();
            return;
        }
        m_speed = runningService() ? -1 : 0;
        if (runningService()) {
            m_cadence = -1;
            m_stride = -1;
            m_distance = -1;
            m_running = false;
        }
        emit readingChanged();
    });
    connect(&m_crankIdle, &QTimer::timeout, this, [this] { m_cadence = 0; emit readingChanged(); });
}

std::optional<CyclingSensor::RunningMeasurement> CyclingSensor::decodeRunningMeasurement(QByteArrayView bytes)
{
    if (bytes.size() < 4)
        return {};
    const auto flags = quint8(bytes[0]);
    const bool hasStride = flags & 1;
    const bool hasDistance = flags & 2;
    if (bytes.size() < 4 + (hasStride ? 2 : 0) + (hasDistance ? 4 : 0))
        return {};
    RunningMeasurement reading{qFromLittleEndian<quint16>(bytes.data() + 1) / 256.0,
                               double(quint8(bytes[3])), {}, {}, bool(flags & 4)};
    if (hasStride)
        reading.stride = qFromLittleEndian<quint16>(bytes.data() + 4) / 100.0;
    if (hasDistance)
        reading.distance = qFromLittleEndian<quint32>(bytes.data() + (hasStride ? 6 : 4)) / 10.0;
    return reading;
}

QString CyclingSensor::savedAddress() const
{
    return m_saved.address().isNull() ? QString() : m_saved.address().toString();
}

void CyclingSensor::setEnabled(bool enabled)
{
    if (m_enabled == enabled) return;
    m_enabled = enabled;
    if (!enabled) {
        disconnectDevice();
        m_devices.clear();
        emit devicesChanged();
    }
    emit enabledChanged();
}

void CyclingSensor::setWheelCircumference(double value)
{
    if (!std::isfinite(value) || value < 0.1 || value > 5 || value == m_circumference) return;
    m_circumference = value;
    const auto address = savedAddress();
    m_settings.setValue(address.isEmpty() ? circumferenceKey : circumferenceKey + QLatin1Char('/') + address, value);
    emit wheelCircumferenceChanged();
}

void CyclingSensor::restoreWheelCircumference()
{
    const auto address = savedAddress();
    const auto key = address.isEmpty() ? circumferenceKey : circumferenceKey + QLatin1Char('/') + address;
    // The old single value is the default for devices without an override.
    const double value = m_settings.value(key, m_settings.value(circumferenceKey, 2.086)).toDouble();
    const double circumference = std::isfinite(value) && value >= 0.1 && value <= 5 ? value : 2.086;
    if (m_circumference != circumference) {
        m_circumference = circumference;
        emit wheelCircumferenceChanged();
    }
}

QVariantList CyclingSensor::devices() const
{
    auto keys = m_devices.keys();
    keys.sort();
    QVariantList result;
    for (const auto &key : keys)
        result.append(QVariantMap{{QStringLiteral("address"), key}, {QStringLiteral("name"), m_devices.value(key).name()}});
    return result;
}

void CyclingSensor::addDiscoveredDevice(const QBluetoothDeviceInfo &device)
{
    // Services may be absent from advertisements and are checked after connecting.
    if (m_state != Scanning || device.address().isNull()
        || !device.coreConfigurations().testFlag(QBluetoothDeviceInfo::LowEnergyCoreConfiguration))
        return;
    m_devices.insert(device.address().toString(), device);
    emit devicesChanged();
}

void CyclingSensor::scan()
{
    if (!m_enabled || m_state != Idle || (m_scanner && m_scanner->pending()))
        return;
    if (!m_scanner) {
        m_scanner = new LowEnergyDiscovery(this);
        connect(m_scanner, &LowEnergyDiscovery::discovered, this, &CyclingSensor::addDiscoveredDevice);
        connect(m_scanner, &LowEnergyDiscovery::finished, this, [this] {
            if (m_state == Scanning)
                setState(Idle);
        });
        connect(m_scanner, &LowEnergyDiscovery::failed, this, [this](const QString &message) {
            if (m_state == Scanning) {
                m_error = message; emit errorChanged();
            }
        });
    }
    const QPointer<CyclingSensor> alive(this);
    m_scanner->prepare();
    const QPointer<QBluetoothDeviceDiscoveryAgent> scan(m_scanner->pending());
    m_error.clear(); emit errorChanged();
    if (!alive || !scan || m_scanner->pending() != scan)
        return;
    m_devices.clear();
    emit devicesChanged();
    if (!alive || !scan || m_scanner->pending() != scan)
        return;
    setState(Scanning);
    if (alive && scan && m_scanner->pending() == scan && m_state == Scanning)
        m_scanner->start();
}

void CyclingSensor::stopScan()
{
    if (m_scanner)
        m_scanner->finish();
}

void CyclingSensor::connectToDevice(const QString &address)
{
    if (m_enabled && m_devices.contains(address)) startConnection(m_devices.value(address));
}

void CyclingSensor::reconnect()
{
    if (m_enabled && !savedAddress().isEmpty()) startConnection(m_saved);
}

void CyclingSensor::startConnection(const QBluetoothDeviceInfo &device)
{
    disconnectDevice();
    m_controller = QLowEnergyController::createCentral(device, this);
    connect(m_controller, &QLowEnergyController::connected, m_controller, &QLowEnergyController::discoverServices);
    connect(m_controller, &QLowEnergyController::discoveryFinished, this, &CyclingSensor::openService);
    connect(m_controller, &QLowEnergyController::errorOccurred, this, [this] { fail(m_controller->errorString()); });
    connect(m_controller, &QLowEnergyController::disconnected, this, [this] { fail(tr("The sensor disconnected.")); });
    setState(Connecting);
    m_timeout.start();
    m_controller->connectToDevice();
}

QByteArray CyclingSensor::subscriptionValue(QLowEnergyCharacteristic::PropertyTypes properties) const
{
    const auto property = temperatureService() ? QLowEnergyCharacteristic::Indicate : QLowEnergyCharacteristic::Notify;
    if (!properties.testFlag(property))
        return {};
    return temperatureService() ? QLowEnergyCharacteristic::CCCDEnableIndication
                                : QLowEnergyCharacteristic::CCCDEnableNotification;
}

bool CyclingSensor::subscriptionConfirmed(bool expectedDescriptor, const QByteArray &value) const
{
    const auto expected = temperatureService() ? QLowEnergyCharacteristic::CCCDEnableIndication
                                               : QLowEnergyCharacteristic::CCCDEnableNotification;
    return m_state == Connecting && expectedDescriptor && value == expected;
}

void CyclingSensor::openService()
{
    m_service = m_controller->createServiceObject(serviceUuid(m_serviceType), m_controller);
    if (!m_service) { fail(tr("This device does not offer the selected sensor service.")); return; }
    connect(m_service, &QLowEnergyService::errorOccurred, this, [this] { fail(tr("Could not read the sensor service.")); });
    connect(m_service, &QLowEnergyService::stateChanged, this, [this](QLowEnergyService::ServiceState state) {
        if (state != QLowEnergyService::RemoteServiceDiscovered) return;
        const auto characteristic = m_service->characteristic(measurementUuid(m_serviceType));
        const auto descriptor = characteristic.descriptor(cccdUuid);
        const auto value = subscriptionValue(characteristic.properties());
        if (!descriptor.isValid() || value.isEmpty()) {
            fail(tr("The sensor does not support measurement updates.")); return;
        }
        m_service->writeDescriptor(descriptor, value);
    });
    connect(m_service, &QLowEnergyService::descriptorWritten, this, [this](const QLowEnergyDescriptor &descriptor, const QByteArray &value) {
        if (!subscriptionConfirmed(descriptor == m_service->characteristic(measurementUuid(m_serviceType)).descriptor(cccdUuid), value))
            return;
        m_timeout.stop();
        const auto address = m_controller->remoteAddress();
        const auto name = m_controller->remoteName();
        m_saved = m_devices.value(address.toString(), QBluetoothDeviceInfo(address, name, 0));
        m_saved.setCoreConfigurations(QBluetoothDeviceInfo::LowEnergyCoreConfiguration);
        restoreWheelCircumference();
        m_settings.setValue(m_deviceKey, QVariantMap{{QStringLiteral("address"), address.toString()}, {QStringLiteral("name"), name}});
        emit savedDeviceChanged();
        setState(Connected);
    });
    connect(m_service, &QLowEnergyService::characteristicChanged, this, [this](const QLowEnergyCharacteristic &characteristic, const QByteArray &bytes) {
        if (characteristic.uuid() == measurementUuid(m_serviceType) && m_state == Connected)
            updateMeasurement(bytes);
    });
    m_service->discoverDetails(QLowEnergyService::SkipValueDiscovery);
}

void CyclingSensor::updateMeasurement(const QByteArray &bytes)
{
    if (temperatureService()) {
        const auto value = decodeBleTemperature(bytes);
        if (value) {
            m_temperature = *value;
            emit readingChanged();
        }
        return;
    }
    if (powerService()) {
        // The signed instantaneous power follows the two-byte flags.
        if (bytes.size() < 4)
            return;
        m_power = qFromLittleEndian<qint16>(bytes.constData() + 2);
        m_wheelIdle.start();
        emit readingChanged();
        return;
    }
    if (runningService()) {
        const auto reading = decodeRunningMeasurement(bytes);
        if (!reading) return;
        m_speed = reading->speed;
        m_cadence = reading->cadence;
        m_running = reading->running;
        if (reading->stride) m_stride = *reading->stride;
        if (reading->distance) m_distance = *reading->distance;
        m_wheelIdle.start();
        emit readingChanged();
        return;
    }

    const auto packet = CyclingMeasurement::decode(bytes);
    if (!packet) return;
    const auto reading = m_decoder.update(*packet, m_circumference);
    if (reading.speedMetresPerSecond) {
        m_speed = *reading.speedMetresPerSecond;
        m_wheelIdle.start();
    } else if (packet->wheel && m_lastWheel && packet->wheel->revolutions != m_lastWheel->revolutions) {
        m_speed = -1;
        m_wheelIdle.stop();
    }
    if (reading.cadenceRpm) {
        m_cadence = *reading.cadenceRpm;
        m_crankIdle.start();
    } else if (packet->crank && m_lastCrank && packet->crank->revolutions != m_lastCrank->revolutions) {
        m_cadence = -1;
        m_crankIdle.stop();
    }
    if (packet->wheel) m_lastWheel = packet->wheel;
    if (packet->crank) m_lastCrank = packet->crank;
    m_distance = reading.distanceMetres;
    emit readingChanged();
}

void CyclingSensor::disconnectDevice()
{
    stopScan();
    m_timeout.stop(); m_wheelIdle.stop(); m_crankIdle.stop();
    if (m_service) { m_service->disconnect(this); m_service = nullptr; }
    if (auto *controller = std::exchange(m_controller, nullptr)) {
        controller->disconnect(this); controller->disconnectFromDevice(); controller->deleteLater();
    }
    m_decoder.reset(); m_lastWheel.reset(); m_lastCrank.reset();
    m_speed = -1; m_cadence = -1; m_stride = -1; m_running = false; m_distance = runningService() ? -1 : 0;
    m_power.reset();
    m_temperature.reset();
    emit readingChanged();
    setState(Idle);
    m_error.clear(); emit errorChanged();
}

void CyclingSensor::forgetDevice()
{
    disconnectDevice(); m_saved = {}; m_settings.remove(m_deviceKey); restoreWheelCircumference(); emit savedDeviceChanged();
}

void CyclingSensor::fail(const QString &error)
{
    disconnectDevice(); m_error = error; emit errorChanged();
}

void CyclingSensor::setState(State state)
{
    if (m_state != state) { m_state = state; emit stateChanged(); }
}
