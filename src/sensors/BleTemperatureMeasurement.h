#pragma once

#include <QByteArrayView>
#include <cmath>
#include <optional>

// Health Thermometer Service Temperature Measurement. Return Celsius.
inline std::optional<double> decodeBleTemperature(QByteArrayView bytes)
{
    if (bytes.size() < 5)
        return {};
    const auto byte = [&](qsizetype i) { return quint8(bytes[i]); };
    const auto flags = byte(0);
    if (bytes.size() < 5 + ((flags & 2) ? 7 : 0) + ((flags & 4) ? 1 : 0))
        return {};
    int mantissa = int(byte(1)) | (int(byte(2)) << 8) | (int(byte(3)) << 16);
    if (mantissa & 0x800000)
        mantissa -= 0x1000000;
    if (mantissa >= 0x7ffffe || mantissa <= -0x7ffffe)
        return {};
    const int exponent = byte(4) < 128 ? byte(4) : int(byte(4)) - 256;
    double value = mantissa * std::pow(10.0, exponent);
    if (flags & 1)
        value = (value - 32.0) * 5.0 / 9.0;
    return std::isfinite(value) ? std::optional<double>(value) : std::nullopt;
}
