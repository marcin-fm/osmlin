#include "AisReceiver.h"
#include <QDateTime>
#include <QHostAddress>
#include <QNetworkDatagram>
#include <QSettings>
#include <algorithm>

namespace {
constexpr int maxTargets = 20000;
constexpr qint64 maxAge = 7 * 60 * 1000;
constexpr qsizetype maxSentenceLength = 8192;
}

AisReceiver::AisReceiver(QSettings &settings) : m_settings(settings),
    m_protocol(settings.value(QStringLiteral("aisReceiver/protocol"), QStringLiteral("UDP")).toString()),
    m_host(settings.value(QStringLiteral("aisReceiver/host"), QStringLiteral("0.0.0.0")).toString()),
    m_port(settings.value(QStringLiteral("aisReceiver/port"), 10110).toInt())
{
    m_status = tr("Disconnected");
    connect(&m_udp, &QUdpSocket::readyRead, this, [this] {
        while (m_udp.hasPendingDatagrams()) {
            const auto now = QDateTime::currentMSecsSinceEpoch();
            for (const auto &line : m_udp.receiveDatagram().data().split('\n')) {
                if (line.size() <= maxSentenceLength)
                    ingest(line.trimmed(), now);
            }
        }
    });
    connect(&m_tcp, &QTcpSocket::readyRead, this, [this] {
        while (m_tcp.bytesAvailable() > 0) {
            const QByteArray bytes = m_tcp.read(maxSentenceLength);
            if (bytes.isEmpty())
                break;
            consumeTcp(bytes);
        }
    });
    connect(&m_tcp, &QTcpSocket::stateChanged, this, [this] (QAbstractSocket::SocketState state) {
        if (m_enabled && m_protocol == QLatin1String("TCP")
            && (state == QAbstractSocket::HostLookupState || state == QAbstractSocket::ConnectingState)
            && m_status != tr("Connecting")) {
            m_status = tr("Connecting");
            emit changed();
        }
    });
    connect(&m_tcp, &QTcpSocket::connected, this, [this] { m_status = tr("Connected"); emit changed(); });
    connect(&m_tcp, &QTcpSocket::disconnected, this, [this] {
        m_buffer.clear();
        m_discardingLine = false;
        m_decoder = AisDecoder();
    });
    connect(&m_tcp, &QTcpSocket::errorOccurred, this, [this] (QAbstractSocket::SocketError) {
        m_status = m_tcp.errorString(); emit changed();
    });
    connect(&m_timer, &QTimer::timeout, this, [this] {
        expire(QDateTime::currentMSecsSinceEpoch());
        if (m_enabled && m_protocol == QLatin1String("TCP") && m_tcp.state() == QAbstractSocket::UnconnectedState)
            m_tcp.connectToHost(m_host, quint16(m_port));
    });
    // A previous session's enabled switch is deliberately not restored.
}

void AisReceiver::setEnabled(bool value) { if (m_enabled != value) { m_enabled = value; restart(); } }
void AisReceiver::setProtocol(const QString &value) {
    if ((value == QLatin1String("UDP") || value == QLatin1String("TCP")) && m_protocol != value) {
        m_protocol = value; m_settings.setValue(QStringLiteral("aisReceiver/protocol"), value); restart();
    }
}
void AisReceiver::setHost(const QString &value) {
    if (m_host != value.trimmed()) { m_host = value.trimmed(); m_settings.setValue(QStringLiteral("aisReceiver/host"), m_host); restart(); }
}
void AisReceiver::setPort(int value) {
    if (value >= 1 && value <= 65535 && m_port != value) { m_port = value; m_settings.setValue(QStringLiteral("aisReceiver/port"), value); restart(); }
}
void AisReceiver::restart() {
    m_timer.stop();
    m_udp.close();
    m_tcp.abort();
    m_buffer.clear();
    m_discardingLine = false;
    m_decoder = AisDecoder();
    if (!m_targets.isEmpty()) {
        m_targets.clear();
        emit targetsChanged();
    }
    m_status = tr("Disconnected");
    if (m_enabled) {
        m_timer.start(5000);
        if (m_protocol == QLatin1String("UDP")) {
            QHostAddress address;
            if (!address.setAddress(m_host) || !m_udp.bind(address, quint16(m_port)))
                m_status = tr("Cannot bind UDP address: %1").arg(m_udp.errorString());
            else m_status = tr("Listening");
        } else {
            m_status = tr("Connecting");
            m_tcp.connectToHost(m_host, quint16(m_port));
        }
    }
    emit changed();
}
void AisReceiver::consumeTcp(const QByteArray &bytes) {
    const auto now = QDateTime::currentMSecsSinceEpoch();
    for (qsizetype start = 0; start < bytes.size();) {
        const auto newline = bytes.indexOf('\n', start);
        const auto end = newline < 0 ? bytes.size() : newline;
        if (!m_discardingLine) {
            const auto length = end - start;
            if (m_buffer.size() + length > maxSentenceLength) {
                m_buffer.clear();
                m_discardingLine = true;
            } else {
                m_buffer.append(bytes.constData() + start, length);
            }
        }
        if (newline < 0)
            break;
        if (!m_discardingLine)
            ingest(m_buffer.trimmed(), now);
        m_buffer.clear();
        m_discardingLine = false;
        start = newline + 1;
    }
}
void AisReceiver::ingest(const QByteArray &line, qint64 now) {
    const auto decoded = m_decoder.receive(line.toStdString());
    if (!decoded) return;
    if (!m_targets.contains(decoded->mmsi) && m_targets.size() >= maxTargets) {
        auto oldest = std::min_element(m_targets.begin(), m_targets.end(), [](const Target &a, const Target &b) { return a.seen < b.seen; });
        m_targets.erase(oldest);
    }
    auto &target = m_targets[decoded->mmsi];
    auto &u = target.update;
    u.mmsi = decoded->mmsi; u.type = decoded->type;
    if (decoded->latitude) u.latitude = decoded->latitude;
    if (decoded->longitude) u.longitude = decoded->longitude;
    if (decoded->speedKnots) u.speedKnots = decoded->speedKnots;
    if (decoded->courseDegrees) u.courseDegrees = decoded->courseDegrees;
    if (decoded->headingDegrees) u.headingDegrees = decoded->headingDegrees;
    if (decoded->name) u.name = decoded->name;
    target.seen = now;
    emit targetsChanged();
}
void AisReceiver::expire(qint64 now) {
    bool removed = false;
    for (auto it = m_targets.begin(); it != m_targets.end();) {
        if (now - it->seen >= maxAge) { it = m_targets.erase(it); removed = true; }
        else ++it;
    }
    if (removed) emit targetsChanged();
}
QVariantList AisReceiver::targets() const {
    QVariantList result;
    for (const auto &target : m_targets) {
        const auto &u = target.update;
        QVariantMap row{{QStringLiteral("mmsi"), u.mmsi}, {QStringLiteral("name"), u.name ? QString::fromStdString(*u.name) : QString()},
                        {QStringLiteral("position"), u.latitude && u.longitude ? QStringLiteral("%1, %2").arg(*u.latitude, 0, 'f', 5).arg(*u.longitude, 0, 'f', 5) : tr("Position unavailable")}};
        if (u.speedKnots) row.insert(QStringLiteral("speed"), *u.speedKnots);
        result.append(row);
    }
    return result;
}

QList<AisReceiver::MapTarget> AisReceiver::mapTargets() const {
    QList<MapTarget> result;
    for (const auto &target : m_targets) {
        const auto &u = target.update;
        if (!u.latitude || !u.longitude)
            continue;
        QVariantMap details{{QStringLiteral("mmsi"), u.mmsi},
                            {QStringLiteral("name"), u.name ? QString::fromStdString(*u.name) : QString()}};
        if (u.speedKnots) details.insert(QStringLiteral("speed"), *u.speedKnots);
        if (u.courseDegrees) details.insert(QStringLiteral("course"), *u.courseDegrees);
        if (u.headingDegrees) details.insert(QStringLiteral("heading"), *u.headingDegrees);
        result.append({QPointF(*u.longitude, *u.latitude), details});
    }
    std::sort(result.begin(), result.end(), [](const MapTarget &a, const MapTarget &b) {
        return a.details.value(QStringLiteral("mmsi")).toUInt() < b.details.value(QStringLiteral("mmsi")).toUInt();
    });
    return result;
}
