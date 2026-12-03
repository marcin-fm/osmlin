#include "CyclingMeasurement.h"

#include <QtEndian>

#include <cmath>

std::optional<CyclingMeasurement::Packet> CyclingMeasurement::decode(QByteArrayView bytes)
{
    if (bytes.empty())
        return std::nullopt;
    const auto flags = quint8(bytes[0]);
    if (flags == 0 || (flags & ~0x03))
        return std::nullopt;
    const qsizetype required = 1 + ((flags & 1) ? 6 : 0) + ((flags & 2) ? 4 : 0);
    if (bytes.size() != required)
        return std::nullopt;
    Packet packet;
    qsizetype offset = 1;
    if (flags & 1) {
        packet.wheel = Event{qFromLittleEndian<quint32>(bytes.data() + offset),
                             qFromLittleEndian<quint16>(bytes.data() + offset + 4)};
        offset += 6;
    }
    if (flags & 2)
        packet.crank = Event{qFromLittleEndian<quint16>(bytes.data() + offset),
                             qFromLittleEndian<quint16>(bytes.data() + offset + 2)};
    return packet;
}

CyclingMeasurement::Reading CyclingMeasurement::update(const Packet &packet, double circumference)
{
    Reading reading;
    if (packet.wheel) {
        const auto current = *packet.wheel;
        if (m_wheel && std::isfinite(circumference) && circumference > 0) {
            const quint32 revolutions = current.revolutions - m_wheel->revolutions;
            const quint16 ticks = quint16(current.time - m_wheel->time);
            // A backwards counter reset is not a plausible wrap-around delta.
            if (revolutions <= 0x7fffffffU && ticks && revolutions) {
                m_distanceMetres += revolutions * circumference;
                reading.speedMetresPerSecond = revolutions * circumference * 1024.0 / ticks;
            }
        }
        m_wheel = current;
    }
    if (packet.crank) {
        const auto current = *packet.crank;
        if (m_crank) {
            const quint16 revolutions = quint16(current.revolutions - m_crank->revolutions);
            const quint16 ticks = quint16(current.time - m_crank->time);
            if (revolutions && revolutions <= 0x7fff && ticks)
                reading.cadenceRpm = revolutions * 60.0 * 1024.0 / ticks;
        }
        m_crank = current;
    }
    reading.distanceMetres = m_distanceMetres;
    return reading;
}

void CyclingMeasurement::reset()
{
    m_wheel.reset();
    m_crank.reset();
    m_distanceMetres = 0;
}
