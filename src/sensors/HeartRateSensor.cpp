#include "HeartRateSensor.h"

#include "settings/ApplicationProfiles.h"

#include <QBluetoothDeviceDiscoveryAgent>
#include <QBluetoothUuid>
#include <QLowEnergyController>
#include <QLowEnergyService>
#include <QSettings>
#include <QtEndian>

#include <algorithm>
#include <utility>

namespace {
const QBluetoothUuid heartRateService(QBluetoothUuid::ServiceClassUuid::HeartRate);
const QBluetoothUuid measurementCharacteristic(QBluetoothUuid::CharacteristicType::HeartRateMeasurement);
const QBluetoothUuid notificationDescriptor(QBluetoothUuid::DescriptorType::ClientCharacteristicConfiguration);
constexpr int readingLifetimeMs = 10000;
const auto deviceKey = QStringLiteral("plugins/osmand.antplus/heartRateSensor");
}

HeartRateSensor::HeartRateSensor(QSettings &settings, const ApplicationProfiles &profiles)
    : m_settings(settings), m_profiles(profiles)
{
    const auto saved = m_settings.value(deviceKey).toMap();
    const QBluetoothAddress address(saved.value(QStringLiteral("address")).toString());
    if (!address.isNull()) {
        m_savedDevice = QBluetoothDeviceInfo(address, saved.value(QStringLiteral("name")).toString(), 0);
        m_savedDevice.setCoreConfigurations(QBluetoothDeviceInfo::LowEnergyCoreConfiguration);
    }

    m_connectionTimer.setSingleShot(true);
    m_connectionTimer.setInterval(15000);
    connect(&m_connectionTimer, &QTimer::timeout, this, [this] {
        failConnection(tr("The heart-rate sensor did not respond."));
    });
    m_readingTimer.setSingleShot(true);
    m_readingTimer.setInterval(readingLifetimeMs);
    connect(&m_readingTimer, &QTimer::timeout, this, [this] { setReading(0); });
    connect(&m_profiles, &ApplicationProfiles::activeChanged, this, &HeartRateSensor::restoreTrackPreference);
    restoreTrackPreference();
}

QString HeartRateSensor::savedAddress() const
{
    const auto address = m_savedDevice.address();
    return address.isNull() ? QString() : address.toString();
}

void HeartRateSensor::setEnabled(bool enabled)
{
    if (m_enabled == enabled)
        return;
    m_enabled = enabled;
    if (!enabled) {
        disconnectDevice();
        m_devices.clear();
        emit devicesChanged();
    }
    emit enabledChanged();
}

QString HeartRateSensor::trackPreferenceKey() const
{
    return QStringLiteral("plugins/osmand.antplus/saveHeartRate/") + m_profiles.active();
}

void HeartRateSensor::restoreTrackPreference()
{
    const bool save = m_settings.value(trackPreferenceKey(), true).toBool();
    m_saveWithTrack = save;
    emit trackPreferenceChanged();
}

bool HeartRateSensor::saveSpeedWithTrack() const
{
    return m_settings.value(QStringLiteral("plugins/osmand.antplus/saveSpeed/") + m_profiles.active(), true).toBool();
}

void HeartRateSensor::setSaveSpeedWithTrack(bool save)
{
    if (save == saveSpeedWithTrack()) return;
    m_settings.setValue(QStringLiteral("plugins/osmand.antplus/saveSpeed/") + m_profiles.active(), save);
    emit trackPreferenceChanged();
}

bool HeartRateSensor::saveCadenceWithTrack() const
{
    return m_settings.value(QStringLiteral("plugins/osmand.antplus/saveCadence/") + m_profiles.active(), true).toBool();
}

void HeartRateSensor::setSaveCadenceWithTrack(bool save)
{
    if (save == saveCadenceWithTrack()) return;
    m_settings.setValue(QStringLiteral("plugins/osmand.antplus/saveCadence/") + m_profiles.active(), save);
    emit trackPreferenceChanged();
}

void HeartRateSensor::setSaveWithTrack(bool save)
{
    if (save == m_saveWithTrack)
        return;
    m_saveWithTrack = save;
    m_settings.setValue(trackPreferenceKey(), save);
    emit trackPreferenceChanged();
}

std::optional<int> HeartRateSensor::recordingHeartRate() const
{
    if (m_enabled && m_saveWithTrack && m_state == Connected && m_reading > 0
        && m_sampleAge.isValid() && m_sampleAge.elapsed() < readingLifetimeMs)
        return m_reading;
    return std::nullopt;
}

std::optional<int> HeartRateSensor::decodeMeasurement(QByteArrayView packet)
{
    if (packet.size() < 2)
        return std::nullopt;
    const auto flags = quint8(packet[0]);
    const bool wide = flags & 1;
    if (packet.size() < (wide ? 3 : 2) || (flags & 6) == 4)
        return std::nullopt;
    const auto rate = wide ? qFromLittleEndian<quint16>(packet.data() + 1) : quint8(packet[1]);
    return rate > 0 ? std::optional<int>(rate) : std::nullopt;
}

QVariantList HeartRateSensor::devices() const
{
    auto addresses = m_devices.keys();
    std::sort(addresses.begin(), addresses.end(), [this](const QString &a, const QString &b) {
        const auto order = m_devices.value(a).name().localeAwareCompare(m_devices.value(b).name());
        return order == 0 ? a < b : order < 0;
    });
    QVariantList result;
    for (const auto &address : addresses) {
        result.append(QVariantMap{
            {QStringLiteral("address"), address},
            {QStringLiteral("name"), m_devices.value(address).name()},
        });
    }
    return result;
}

void HeartRateSensor::scan()
{
    if (!m_enabled || m_state != Idle)
        return;
    if (!m_scanner) {
        m_scanner = new QBluetoothDeviceDiscoveryAgent(this);
        m_scanner->setLowEnergyDiscoveryTimeout(10000);
        connect(m_scanner, &QBluetoothDeviceDiscoveryAgent::deviceDiscovered, this, &HeartRateSensor::addDevice);
        connect(m_scanner, &QBluetoothDeviceDiscoveryAgent::deviceUpdated, this, &HeartRateSensor::addDevice);
        connect(m_scanner, &QBluetoothDeviceDiscoveryAgent::finished, this, &HeartRateSensor::finishScan);
        connect(m_scanner, &QBluetoothDeviceDiscoveryAgent::canceled, this, &HeartRateSensor::finishScan);
        connect(m_scanner, &QBluetoothDeviceDiscoveryAgent::errorOccurred, this, [this] {
            if (m_state == Scanning) {
                setError(m_scanner->errorString());
                finishScan();
            }
        });
    }
    setError({});
    m_devices.clear();
    emit devicesChanged();
    setState(Scanning);
    m_scanner->start(QBluetoothDeviceDiscoveryAgent::LowEnergyMethod);
}

void HeartRateSensor::addDevice(const QBluetoothDeviceInfo &device)
{
    if (m_state != Scanning || device.address().isNull()
        || !device.coreConfigurations().testFlag(QBluetoothDeviceInfo::LowEnergyCoreConfiguration)
        || !device.serviceUuids().contains(heartRateService))
        return;
    const auto address = device.address().toString();
    if (m_devices.value(address) == device)
        return;
    m_devices.insert(address, device);
    emit devicesChanged();
}

void HeartRateSensor::finishScan()
{
    if (m_state == Scanning)
        setState(Idle);
}

void HeartRateSensor::stopScan()
{
    if (m_state != Scanning)
        return;
    finishScan();
    m_scanner->stop();
}

void HeartRateSensor::connectToDevice(const QString &address)
{
    if (m_enabled && m_devices.contains(address))
        startConnection(m_devices.value(address));
}

void HeartRateSensor::reconnect()
{
    if (m_enabled && !savedAddress().isEmpty())
        startConnection(m_savedDevice);
}

void HeartRateSensor::startConnection(const QBluetoothDeviceInfo &device)
{
    disconnectDevice();
    m_controller = QLowEnergyController::createCentral(device, this);
    connect(m_controller, &QLowEnergyController::connected, m_controller, &QLowEnergyController::discoverServices);
    connect(m_controller, &QLowEnergyController::discoveryFinished, this, &HeartRateSensor::openHeartRateService);
    connect(m_controller, &QLowEnergyController::errorOccurred, this, [this] {
        failConnection(m_controller->errorString());
    });
    connect(m_controller, &QLowEnergyController::disconnected, this, [this] {
        failConnection(tr("The heart-rate sensor disconnected."));
    });
    setState(Connecting);
    m_connectionTimer.start();
    m_controller->connectToDevice();
}

void HeartRateSensor::openHeartRateService()
{
    m_service = m_controller->createServiceObject(heartRateService, m_controller);
    if (!m_service) {
        failConnection(tr("This device does not offer a heart-rate service."));
        return;
    }
    connect(m_service, &QLowEnergyService::errorOccurred, this, [this] {
        failConnection(tr("Could not read the heart-rate service."));
    });
    connect(m_service, &QLowEnergyService::stateChanged, this, [this](QLowEnergyService::ServiceState state) {
        if (state != QLowEnergyService::RemoteServiceDiscovered)
            return;
        const auto measurement = m_service->characteristic(measurementCharacteristic);
        const auto descriptor = measurement.descriptor(notificationDescriptor);
        if (!descriptor.isValid() || !measurement.properties().testFlag(QLowEnergyCharacteristic::Notify)) {
            failConnection(tr("The sensor does not send heart-rate notifications."));
            return;
        }
        m_service->writeDescriptor(descriptor, QLowEnergyCharacteristic::CCCDEnableNotification);
    });
    connect(m_service, &QLowEnergyService::descriptorWritten, this,
            [this](const QLowEnergyDescriptor &descriptor, const QByteArray &value) {
        if (m_state != Connecting || descriptor.uuid() != notificationDescriptor
            || value != QLowEnergyCharacteristic::CCCDEnableNotification)
            return;
        m_connectionTimer.stop();
        const auto address = m_controller->remoteAddress();
        const auto name = m_controller->remoteName();
        m_savedDevice = m_devices.value(address.toString(), QBluetoothDeviceInfo(address, name, 0));
        m_savedDevice.setCoreConfigurations(QBluetoothDeviceInfo::LowEnergyCoreConfiguration);
        m_settings.setValue(deviceKey, QVariantMap{
            {QStringLiteral("address"), address.toString()},
            {QStringLiteral("name"), name},
        });
        emit savedDeviceChanged();
        setState(Connected);
    });
    connect(m_service, &QLowEnergyService::characteristicChanged, this,
            [this](const QLowEnergyCharacteristic &characteristic, const QByteArray &packet) {
        if (characteristic.uuid() == measurementCharacteristic)
            setReading(decodeMeasurement(packet).value_or(0));
    });
    m_service->discoverDetails(QLowEnergyService::SkipValueDiscovery);
}

void HeartRateSensor::disconnectDevice()
{
    stopScan();
    m_connectionTimer.stop();
    if (m_service) {
        m_service->disconnect(this);
        m_service = nullptr;
    }
    if (auto *controller = std::exchange(m_controller, nullptr)) {
        controller->disconnect(this);
        controller->disconnectFromDevice();
        controller->deleteLater();
    }
    setReading(0);
    setState(Idle);
    setError({});
}

void HeartRateSensor::failConnection(const QString &error)
{
    disconnectDevice();
    setError(error);
}

void HeartRateSensor::forgetDevice()
{
    disconnectDevice();
    m_savedDevice = {};
    m_settings.remove(deviceKey);
    emit savedDeviceChanged();
}

void HeartRateSensor::setReading(int beatsPerMinute)
{
    if (beatsPerMinute > 0) {
        m_sampleAge.start();
        m_readingTimer.start();
    } else {
        m_sampleAge.invalidate();
        m_readingTimer.stop();
    }
    if (m_reading != beatsPerMinute) {
        m_reading = beatsPerMinute;
        emit readingChanged();
    }
}

void HeartRateSensor::setState(State state)
{
    if (m_state != state) {
        m_state = state;
        emit stateChanged();
    }
}

void HeartRateSensor::setError(const QString &error)
{
    if (m_error != error) {
        m_error = error;
        emit errorChanged();
    }
}
