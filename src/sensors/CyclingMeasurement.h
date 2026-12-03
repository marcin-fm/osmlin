#pragma once

#include <QByteArrayView>
#include <QtGlobal>

#include <optional>

// Bluetooth Cycling Speed and Cadence Measurement (0x2a5b).
class CyclingMeasurement
{
public:
    struct Event {
        quint32 revolutions;
        quint16 time;
    };
    struct Packet {
        std::optional<Event> wheel;
        std::optional<Event> crank;
    };
    struct Reading {
        std::optional<double> speedMetresPerSecond;
        std::optional<double> cadenceRpm;
        double distanceMetres = 0;
    };

    static std::optional<Packet> decode(QByteArrayView bytes);
    Reading update(const Packet &packet, double wheelCircumferenceMetres);
    void reset();

private:
    std::optional<Event> m_wheel;
    std::optional<Event> m_crank;
    double m_distanceMetres = 0;
};
