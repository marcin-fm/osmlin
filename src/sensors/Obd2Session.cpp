#include "Obd2Session.h"

#include <QIODevice>
#include <QDateTime>
#include <QRegularExpression>

#include <algorithm>
#include <array>

namespace {
const std::array<QByteArray, 6> initCommands = {"ATZ", "ATE0", "ATL0", "ATSP0", "ATH0", "ATS0"};

QByteArray commandFor(Obd2Session::Reading reading)
{
    static const std::array<QByteArray, 14> commands = {
        "010D", "010C", "0105", "010F", "0146", "015C", "010A",
        "012F", "0104", "0111", "0142", "011F", "015E", "ATRV"
    };
    const int index = static_cast<int>(reading);
    return index >= 0 && index < int(commands.size()) ? commands[index] : QByteArray{};
}
}

Obd2Session::Obd2Session(QObject *parent)
    : QObject(parent)
{
    m_poll.setSingleShot(true);
    m_poll.setInterval(500);
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(3500);
    m_speedExpiry.setSingleShot(true);
    m_speedExpiry.setInterval(5000);
    m_rpmExpiry.setSingleShot(true);
    m_rpmExpiry.setInterval(5000);
    m_metricExpiry.setInterval(1000);

    connect(&m_poll, &QTimer::timeout, this, &Obd2Session::sendCommand);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        fail(tr("The OBD adapter stopped responding."));
    });
    connect(&m_speedExpiry, &QTimer::timeout, this, [this] { setReading(Reading::Speed, -1); });
    connect(&m_rpmExpiry, &QTimer::timeout, this, [this] { setReading(Reading::EngineRpm, -1); });
    connect(&m_metricExpiry, &QTimer::timeout, this, [this] {
        bool expired = false;
        const auto now = QDateTime::currentMSecsSinceEpoch();
        for (size_t i = 0; i < m_metrics.size(); ++i) {
            if (m_metrics[i] && now - m_metricTimes[i] > 30000) {
                m_metrics[i].reset();
                expired = true;
            }
        }
        if (expired) emit readingsChanged();
    });
}

std::optional<int> Obd2Session::decodeReading(Reading reading, QByteArray response)
{
    const auto value = decodeMetric(reading, response);
    return value ? std::optional<int>(int(*value)) : std::nullopt;
}

std::optional<double> Obd2Session::decodeMetric(Reading reading, QByteArray response)
{
    const QByteArray command = commandFor(reading);
    if (command.isEmpty()) return {};
    if (reading == Reading::AdapterBatteryVoltage) {
        static const QRegularExpression voltage(
            QStringLiteral(R"(\A[ \t\r\n]*(?:AT[ \t]*RV[ \t\r\n]*)?([0-9]+(?:\.[0-9]+)?)[ \t]*V[ \t\r\n]*>?[ \t\r\n]*\z)"),
            QRegularExpression::CaseInsensitiveOption);
        const auto match = voltage.match(QString::fromLatin1(response));
        if (!match.hasMatch())
            return {};
        bool ok = false;
        const double value = match.captured(1).toDouble(&ok);
        return ok ? std::optional<double>(value) : std::nullopt;
    }
    const QByteArray prefix = QByteArrayLiteral("41") + command.mid(2);
    const bool twoBytes = reading == Reading::EngineRpm || reading == Reading::BatteryVoltage
        || reading == Reading::EngineRuntime || reading == Reading::FuelRate;
    const qsizetype size = twoBytes ? 8 : 6;
    response.replace('\r', '\n');
    response = response.toUpper();
    auto frames = response.split('\n');
    if (frames.size() > 1) {
        QByteArray wrapped = response.trimmed();
        if (wrapped.endsWith('>'))
            wrapped.chop(1);
        wrapped.replace("\n", "").replace(" ", "").replace("\t", "");
        if (wrapped.startsWith(command))
            wrapped.remove(0, command.size());
        if (wrapped.startsWith("SEARCHING..."))
            wrapped.remove(0, 12);
        else if (wrapped.startsWith("SEARCHING"))
            wrapped.remove(0, 9);
        // Prefer complete individual frames. Only join an exact single reply,
        // without merging multiple ECU replies or fragments after BUS INIT.
        if (wrapped.size() == size && wrapped.startsWith(prefix)
            && std::all_of(wrapped.cbegin(), wrapped.cend(), [](char c) {
                   return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F');
               })) {
            frames.append(wrapped);
        }
    }
    for (QByteArray line : frames) {
        line.replace(" ", "").replace("\t", "").replace(".", "").replace(">", "");
        if (line.startsWith(command))
            line.remove(0, command.size());
        if (line.startsWith("SEARCHING"))
            line.remove(0, 9);
        if (line.startsWith("BUSINIT"))
            line.remove(0, 7);
        if (line.size() != size || !line.startsWith(prefix))
            continue;
        if (!std::all_of(line.cbegin(), line.cend(), [](char c) {
                return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F');
            })) {
            continue;
        }
        const QByteArray bytes = QByteArray::fromHex(line.mid(prefix.size()));
        const int first = static_cast<unsigned char>(bytes.at(0));
        const int combined = twoBytes ? first * 256 + static_cast<unsigned char>(bytes.at(1)) : first;
        switch (reading) {
        case Reading::EngineRpm: return double(combined / 4);
        case Reading::CoolantTemperature: case Reading::IntakeTemperature:
        case Reading::AmbientTemperature: case Reading::OilTemperature: return first - 40;
        case Reading::FuelPressure: return first * 3;
        case Reading::FuelLevel: case Reading::EngineLoad: case Reading::Throttle: return first * 100.0 / 255.0;
        case Reading::BatteryVoltage: return combined / 1000.0;
        case Reading::FuelRate: return combined / 20.0;
        default: return combined;
        }
    }
    return std::nullopt;
}

std::optional<double> Obd2Session::reading(Reading reading) const
{
    const int index = static_cast<int>(reading);
    if (index < 0 || index >= int(m_metrics.size()) || !m_metrics[index]
        || QDateTime::currentMSecsSinceEpoch() - m_metricTimes[index] > 30000)
        return {};
    return m_metrics[index];
}

void Obd2Session::start(QIODevice &transport)
{
    stop();
    if (!transport.isReadable() || !transport.isWritable()) {
        fail(tr("The OBD adapter connection is unavailable."));
        return;
    }

    m_transport = &transport;
    m_initIndex = 0;
    m_reading = Reading::Speed;
    m_metricExpiry.start();
    m_pollPhase = 0;
    m_nextMetric = static_cast<int>(Reading::CoolantTemperature);
    connect(&transport, &QIODevice::readyRead, this, &Obd2Session::readResponse);
    connect(&transport, &QIODevice::aboutToClose, this, [this] {
        fail(tr("The OBD adapter disconnected."));
    });
    connect(&transport, &QObject::destroyed, this, [this] {
        fail(tr("The OBD adapter disconnected."));
    });
    sendCommand();
}

void Obd2Session::stop()
{
    if (m_transport)
        m_transport->disconnect(this);
    m_transport.clear();
    m_poll.stop();
    m_timeout.stop();
    m_speedExpiry.stop();
    m_rpmExpiry.stop();
    m_metricExpiry.stop();
    m_response.clear();
    const bool hadReadings = m_speed >= 0 || m_rpm >= 0
        || std::any_of(m_metrics.cbegin(), m_metrics.cend(), [](const auto &value) { return value.has_value(); });
    m_metrics.fill(std::nullopt);
    m_metricTimes.fill(0);
    m_speed = -1;
    m_rpm = -1;
    if (hadReadings)
        emit readingsChanged();
}

void Obd2Session::sendCommand()
{
    if (!m_transport)
        return;

    const QByteArray command = m_initIndex < int(initCommands.size())
        ? initCommands.at(m_initIndex) : commandFor(m_reading);
    m_response.clear();
    m_timeout.start();
    if (m_transport->write(command + '\r') != command.size() + 1)
        fail(tr("Could not send a request to the OBD adapter."));
}

void Obd2Session::readResponse()
{
    if (!m_transport)
        return;
    m_response += m_transport->readAll();
    if (!m_timeout.isActive()) {
        m_response.clear();
        return;
    }
    if (m_response.size() > 4096) {
        fail(tr("The OBD adapter sent an invalid response."));
        return;
    }
    const qsizetype prompt = m_response.indexOf('>');
    if (prompt < 0)
        return;

    m_timeout.stop();
    const QByteArray response = m_response.left(prompt).toUpper();
    m_response.clear();
    if (m_initIndex < int(initCommands.size())) {
        const QByteArray expected = m_initIndex == 0 ? QByteArrayLiteral("ELM") : QByteArrayLiteral("OK");
        if (!response.contains(expected) || response.contains('?') || response.contains("ERROR")) {
            fail(tr("The OBD adapter could not be initialized."));
            return;
        }
        if (++m_initIndex == int(initCommands.size()))
            emit initialized();
        if (m_transport)
            sendCommand();
        return;
    }

    QByteArray status = response;
    status.replace("\r", "").replace("\n", "").replace(" ", "").replace("\t", "").replace(".", "");
    const QByteArray command = commandFor(m_reading);
    if (status.startsWith(command))
        status.remove(0, command.size());
    if (status.startsWith("SEARCHING"))
        status.remove(0, 9);
    if (status.startsWith("BUSINIT"))
        status.remove(0, 7);
    if (status == "UNABLETOCONNECT") {
        fail(tr("The OBD adapter could not connect to the vehicle."));
        return;
    }

    if (const auto value = decodeMetric(m_reading, response)) {
        const int index = static_cast<int>(m_reading);
        m_metrics[index] = *value;
        m_metricTimes[index] = QDateTime::currentMSecsSinceEpoch();
        if (m_reading == Reading::Speed || m_reading == Reading::EngineRpm)
            setReading(m_reading, int(*value));
        else
            emit readingsChanged();
    } else {
        if (status == "NODATA") {
            const int index = static_cast<int>(m_reading);
            const bool hadMetric = m_metrics[index].has_value();
            m_metrics[index].reset();
            m_metricTimes[index] = 0;
            if (m_reading == Reading::Speed || m_reading == Reading::EngineRpm) {
                const int oldValue = m_reading == Reading::Speed ? m_speed : m_rpm;
                setReading(m_reading, -1);
                if (oldValue == -1 && hadMetric)
                    emit readingsChanged();
            } else if (hadMetric) {
                emit readingsChanged();
            }
        }
    }
    m_pollPhase = (m_pollPhase + 1) % 4;
    if (m_pollPhase == 1)
        m_reading = Reading::EngineRpm;
    else if (m_pollPhase == 3) {
        m_reading = static_cast<Reading>(m_nextMetric++);
        if (m_nextMetric == static_cast<int>(Reading::Count))
            m_nextMetric = static_cast<int>(Reading::CoolantTemperature);
    } else
        m_reading = Reading::Speed;
    if (m_transport)
        m_poll.start();
}

void Obd2Session::fail(const QString &message)
{
    stop();
    emit failed(message);
}

void Obd2Session::setReading(Reading reading, int value)
{
    int &current = reading == Reading::Speed ? m_speed : m_rpm;
    QTimer &expiry = reading == Reading::Speed ? m_speedExpiry : m_rpmExpiry;
    if (value >= 0)
        expiry.start();
    else
        expiry.stop();
    if (current != value) {
        current = value;
        emit readingsChanged();
    }
}
