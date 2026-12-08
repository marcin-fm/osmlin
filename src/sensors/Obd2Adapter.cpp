#include "Obd2Adapter.h"
#include "Obd2GattTransport.h"

#include <QBluetoothDeviceDiscoveryAgent>
#include <QBluetoothSocket>
#include <QBluetoothUuid>
#include <QSettings>

#include <algorithm>
#include <utility>

namespace {
const auto deviceKey = QStringLiteral("plugins/osmand.odb/adapter");
}

Obd2Adapter::Obd2Adapter(QSettings &settings)
    : m_settings(settings)
{
    m_autoReconnect = settings.value(QStringLiteral("plugins/osmand.odb/autoReconnect"), false).toBool();
    const auto saved = settings.value(deviceKey).toMap();
    m_savedAddress = QBluetoothAddress(saved.value(QStringLiteral("address")).toString());
    if (!m_savedAddress.isNull()) {
        m_savedName = saved.value(QStringLiteral("name")).toString();
        if (saved.value(QStringLiteral("transport")).toString() == QStringLiteral("le")) {
            m_savedTransport = BluetoothLe;
            m_savedService = QBluetoothUuid(saved.value(QStringLiteral("service")).toString());
        }
    }

    m_connectionTimer.setSingleShot(true);
    m_connectionTimer.setInterval(15000);
    connect(&m_connectionTimer, &QTimer::timeout, this, [this] {
        fail(tr("The OBD adapter did not connect."));
    });
    m_scanTimer.setSingleShot(true);
    m_scanTimer.setInterval(12000);
    connect(&m_scanTimer, &QTimer::timeout, this, &Obd2Adapter::stopScan);
    connect(&m_session, &Obd2Session::readingsChanged, this, &Obd2Adapter::readingsChanged);
    connect(&m_session, &Obd2Session::failed, this, &Obd2Adapter::fail);
    m_retryTimer.setSingleShot(true);
    m_retryTimer.setInterval(5000);
    connect(&m_retryTimer, &QTimer::timeout, this, [this] {
        if (m_enabled && m_autoReconnect && m_retryArmed && m_state == Idle)
            reconnect();
    });
}

Obd2Adapter::~Obd2Adapter()
{
    m_session.disconnect(this);
    disconnectDevice();
}

QVariantMap Obd2Adapter::metrics() const
{
    using R = Obd2Session::Reading;
    QVariantMap result;
    const std::pair<const char *, R> fields[] = {
        {"coolant", R::CoolantTemperature}, {"intake", R::IntakeTemperature},
        {"ambient", R::AmbientTemperature}, {"oil", R::OilTemperature},
        {"fuelPressure", R::FuelPressure}, {"fuelLevel", R::FuelLevel},
        {"engineLoad", R::EngineLoad}, {"throttle", R::Throttle},
        {"batteryVoltage", R::BatteryVoltage}, {"engineRuntime", R::EngineRuntime},
        {"fuelRate", R::FuelRate}, {"adapterBatteryVoltage", R::AdapterBatteryVoltage}
    };
    for (const auto &[name, field] : fields) {
        if (const auto value = m_session.reading(field))
            result.insert(QString::fromLatin1(name), *value);
    }
    return result;
}

void Obd2Adapter::setAutoReconnect(bool enabled)
{
    if (m_autoReconnect == enabled) return;
    m_autoReconnect = enabled;
    m_settings.setValue(QStringLiteral("plugins/osmand.odb/autoReconnect"), enabled);
    if (!enabled) m_retryTimer.stop();
    emit autoReconnectChanged();
}

void Obd2Adapter::setEnabled(bool enabled)
{
    if (m_enabled == enabled)
        return;
    m_enabled = enabled;
    if (!enabled) {
        disconnectDevice();
        m_devices.clear();
        emit devicesChanged();
        setError({});
    }
    emit enabledChanged();
}

QVariantList Obd2Adapter::devices() const
{
    auto addresses = m_devices.keys();
    std::sort(addresses.begin(), addresses.end(), [this](const QString &first, const QString &second) {
        const int order = m_devices.value(first).name().localeAwareCompare(m_devices.value(second).name());
        return order == 0 ? first < second : order < 0;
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

void Obd2Adapter::scan(Transport transport)
{
    if (!m_enabled || m_state == Scanning || m_state == Connecting || m_state == Connected)
        return;
    m_retryTimer.stop();
    m_retryArmed = false;
    setError({});
    m_scanTransport = transport;
    m_devices.clear();
    emit devicesChanged();
    auto *scanner = new QBluetoothDeviceDiscoveryAgent(this);
    m_scanner = scanner;
    connect(scanner, &QBluetoothDeviceDiscoveryAgent::deviceDiscovered, this,
            [this](const QBluetoothDeviceInfo &device) {
        if (device.address().isNull())
            return;
        m_devices.insert(device.address().toString(), device);
        emit devicesChanged();
    });
    connect(scanner, &QBluetoothDeviceDiscoveryAgent::finished, this, &Obd2Adapter::stopScan);
    connect(scanner, &QBluetoothDeviceDiscoveryAgent::errorOccurred, this, [this, scanner] {
        const QString error = scanner->errorString();
        stopScan();
        setError(error);
    });
    setState(Scanning);
    m_scanTimer.start();
    scanner->start(transport == BluetoothLe ? QBluetoothDeviceDiscoveryAgent::LowEnergyMethod
                                            : QBluetoothDeviceDiscoveryAgent::ClassicMethod);
}

void Obd2Adapter::stopScan()
{
    m_scanTimer.stop();
    if (auto *scanner = std::exchange(m_scanner, nullptr)) {
        scanner->disconnect(this);
        scanner->stop();
        scanner->deleteLater();
        setState(Idle);
    }
}

void Obd2Adapter::connectToDevice(const QString &address)
{
    const auto device = m_devices.constFind(address);
    if (device != m_devices.cend())
        startConnection(*device, m_scanTransport);
}

void Obd2Adapter::reconnect()
{
    if (m_savedAddress.isNull())
        return;
    QBluetoothDeviceInfo device(m_savedAddress, m_savedName, 0);
    if (m_savedTransport == BluetoothLe) {
        device.setCoreConfigurations(QBluetoothDeviceInfo::LowEnergyCoreConfiguration);
        if (!m_savedService.isNull())
            device.setServiceUuids({m_savedService});
    }
    startConnection(device, m_savedTransport);
}

void Obd2Adapter::startConnection(QBluetoothDeviceInfo device, Transport transport)
{
    if (!m_enabled || device.address().isNull())
        return;
    disconnectDevice();
    m_retryArmed = true;
    setError({});
    setState(Connecting);
    m_connectionTimer.start();
    if (transport == BluetoothLe) {
        auto *gatt = new Obd2GattTransport(device, this);
        m_gatt = gatt;
        connect(gatt, &Obd2GattTransport::connected, this, [this, gatt] {
            m_session.start(*gatt);
        });
        connect(gatt, &Obd2GattTransport::failed, this, &Obd2Adapter::fail);
        connect(&m_session, &Obd2Session::initialized, gatt, [this, device] {
            rememberDevice(device, BluetoothLe);
        });
        gatt->connectToDevice();
        return;
    }

    auto *socket = new QBluetoothSocket(QBluetoothServiceInfo::RfcommProtocol, this);
    m_socket = socket;
    connect(socket, &QBluetoothSocket::connected, this, [this, socket] { m_session.start(*socket); });
    connect(socket, &QBluetoothSocket::errorOccurred, this, [this, socket] { fail(socket->errorString()); });
    connect(socket, &QBluetoothSocket::disconnected, this, [this] { fail(tr("The OBD adapter disconnected.")); });
    connect(&m_session, &Obd2Session::initialized, socket, [this, device] {
        rememberDevice(device, Classic);
    });
    socket->connectToService(device.address(), QBluetoothUuid(QBluetoothUuid::ServiceClassUuid::SerialPort));
}

void Obd2Adapter::rememberDevice(const QBluetoothDeviceInfo &device, Transport transport)
{
    m_connectionTimer.stop();
    m_savedAddress = device.address();
    m_savedName = device.name();
    m_savedTransport = transport;
    m_savedService = transport == BluetoothLe && m_gatt ? m_gatt->serviceUuid() : QBluetoothUuid{};
    QVariantMap saved{{QStringLiteral("address"), savedAddress()}, {QStringLiteral("name"), m_savedName}};
    if (transport == BluetoothLe) {
        saved.insert(QStringLiteral("transport"), QStringLiteral("le"));
        saved.insert(QStringLiteral("service"), m_savedService.toString());
    }
    m_settings.setValue(deviceKey, saved);
    emit savedDeviceChanged();
    setState(Connected);
}

void Obd2Adapter::disconnectDevice()
{
    m_retryTimer.stop();
    m_retryArmed = false;
    stopScan();
    m_connectionTimer.stop();
    m_session.stop();
    if (auto *socket = std::exchange(m_socket, nullptr)) {
        socket->disconnect(this);
        // Remove the initialization handler immediately, even during a reconnect.
        m_session.disconnect(socket);
        socket->abort();
        socket->deleteLater();
    }
    if (auto *gatt = std::exchange(m_gatt, nullptr)) {
        gatt->disconnect(this);
        m_session.disconnect(gatt);
        gatt->close();
        gatt->deleteLater();
    }
    setState(Idle);
}

void Obd2Adapter::forgetDevice()
{
    disconnectDevice();
    m_savedAddress.clear();
    m_savedName.clear();
    m_savedTransport = Classic;
    m_savedService = {};
    m_settings.remove(deviceKey);
    setError({});
    emit savedDeviceChanged();
}

void Obd2Adapter::fail(const QString &error)
{
    const QString message = error;
    const bool retry = m_retryArmed && m_enabled && m_autoReconnect && !m_savedAddress.isNull();
    disconnectDevice();
    setError(message);
    if (retry) {
        m_retryArmed = true;
        m_retryTimer.start();
    }
}

void Obd2Adapter::setState(State state)
{
    if (m_state == state)
        return;
    m_state = state;
    emit stateChanged();
}

void Obd2Adapter::setError(const QString &error)
{
    if (m_error == error)
        return;
    m_error = error;
    emit errorChanged();
}
