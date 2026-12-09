#pragma once

#include <QJsonValue>
#include <QRegularExpression>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <locale.h>

// Android JSON.toLong parses strings as Java doubles before casting to long.
inline qint64 pluginFeedLong(const QJsonValue &value)
{
    constexpr auto minimum = std::numeric_limits<qint64>::min();
    constexpr auto maximum = std::numeric_limits<qint64>::max();
    double number;
    if (value.isString()) {
        auto text = value.toString();
        while (!text.isEmpty() && text.front().unicode() <= 0x20)
            text.remove(0, 1);
        while (!text.isEmpty() && text.back().unicode() <= 0x20)
            text.chop(1);
        static const QRegularExpression javaDouble(QStringLiteral(
            R"(\A[+-]?(?:NaN|Infinity|(?:(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?|0[xX](?:[0-9a-fA-F]+(?:\.[0-9a-fA-F]*)?|\.[0-9a-fA-F]+)[pP][+-]?[0-9]+)[fFdD]?)\z)"));
        if (!javaDouble.match(text).hasMatch())
            return 0;
        if (text.endsWith(u'f') || text.endsWith(u'F') || text.endsWith(u'd') || text.endsWith(u'D'))
            text.chop(1);
        static const locale_t cLocale = newlocale(LC_NUMERIC_MASK, "C", nullptr);
        if (!cLocale)
            return 0;
        const auto bytes = text.toLatin1();
        number = strtod_l(bytes.constData(), nullptr, cLocale);
    } else if (value.isDouble()) {
        // Distinct defaults distinguish failed conversion from either endpoint.
        const auto integer = value.toInteger(minimum);
        if (integer != minimum || value.toInteger(maximum) == minimum)
            return integer;
        number = value.toDouble();
    } else {
        return 0;
    }
    if (std::isnan(number))
        return 0;
    constexpr double limit = 0x1p63;
    if (number >= limit)
        return maximum;
    if (number <= -limit)
        return minimum;
    return static_cast<qint64>(number);
}
