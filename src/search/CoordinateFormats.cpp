#include "CoordinateFormats.h"
#include "ProjectedCoordinates.h"

#include <GeographicLib/GeoCoords.hpp>

#include <QCoreApplication>
#include <QLocale>
#include <QRegularExpression>

#include <algorithm>
#include <array>
#include <cmath>

namespace {
enum class Kind { Degrees, Minutes, Minutes4, Seconds, Utm, PlusCode, Mgrs, Swiss, SwissPlus, Maidenhead };

struct Format {
    Kind kind;
    const char *id;
    const char *title;
};

constexpr Format formats[] = {
    {Kind::Degrees, "ddd", QT_TRANSLATE_NOOP("CoordinateFormats", "Decimal degrees")},
    {Kind::Minutes, "ddm", QT_TRANSLATE_NOOP("CoordinateFormats", "Degrees and decimal minutes")},
    {Kind::Minutes4, "ddm4", QT_TRANSLATE_NOOP("CoordinateFormats", "Degrees and decimal minutes (4 decimals)")},
    {Kind::Seconds, "dms", QT_TRANSLATE_NOOP("CoordinateFormats", "Degrees, minutes and seconds")},
    {Kind::Utm, "utm", QT_TRANSLATE_NOOP("CoordinateFormats", "UTM")},
    {Kind::PlusCode, "olc", QT_TRANSLATE_NOOP("CoordinateFormats", "Open Location Code (Plus Code)")},
    {Kind::Mgrs, "mgrs", QT_TRANSLATE_NOOP("CoordinateFormats", "MGRS")},
    {Kind::Swiss, "swiss_grid", QT_TRANSLATE_NOOP("CoordinateFormats", "Swiss Grid (LV03)")},
    {Kind::SwissPlus, "swiss_grid_plus", QT_TRANSLATE_NOOP("CoordinateFormats", "Swiss Grid (LV95)")},
    {Kind::Maidenhead, "maidenhead", QT_TRANSLATE_NOOP("CoordinateFormats", "Maidenhead Locator")},
};

QString formatId(const Format &format)
{
    return QStringLiteral("builtin:") + QLatin1String(format.id);
}

QString angle(double value, Kind kind, char positive, char negative)
{
    const double magnitude = std::abs(value);
    const auto hemisphere = QLatin1Char(value > 0 ? positive : negative);
    if (kind == Kind::Degrees)
        return QStringLiteral("%1° %2").arg(magnitude, 0, 'f', 5).arg(hemisphere);
    if (kind == Kind::Minutes || kind == Kind::Minutes4) {
        const int precision = kind == Kind::Minutes4 ? 4 : 3;
        const auto scale = qint64(std::pow(10, precision));
        const auto unitsPerDegree = 60 * scale;
        const auto scaledMinutes = std::llround(magnitude * unitsPerDegree);
        return QStringLiteral("%1°%2′ %3").arg(scaledMinutes / unitsPerDegree, 2, 10, QLatin1Char('0'))
            .arg((scaledMinutes % unitsPerDegree) / double(scale), precision + 3, 'f', precision, QLatin1Char('0'))
            .arg(hemisphere);
    }
    const auto tenths = std::llround(magnitude * 36000);
    return QStringLiteral("%1°%2′%3″ %4").arg(tenths / 36000, 2, 10, QLatin1Char('0'))
        .arg((tenths / 600) % 60, 2, 10, QLatin1Char('0'))
        .arg((tenths % 600) / 10.0, 4, 'f', 1, QLatin1Char('0')).arg(hemisphere);
}

// OpenLocationCode.kt: the first five digit pairs use base 20, then a 5 × 4 grid.
constexpr QLatin1StringView plusAlphabet("23456789CFGHJMPQRVWX");
QString plusCode(const QPointF &location)
{
    auto latitude = static_cast<qint64>(std::min(location.y() + 90, 180.0 - 0.0000225) * 40000 + 1e-8);
    const double longitudeValue = location.x() == 180 ? -180 : location.x();
    auto longitude = static_cast<qint64>((longitudeValue + 180) * 32000 + 1e-8);
    QString result(12, QLatin1Char('+'));
    result[11] = plusAlphabet[latitude % 5 * 4 + longitude % 4];
    latitude /= 5;
    longitude /= 4;
    for (const int index : {9, 6, 4, 2, 0}) {
        result[index] = plusAlphabet[latitude % 20];
        result[index + 1] = plusAlphabet[longitude % 20];
        latitude /= 20;
        longitude /= 20;
    }
    return result;
}

std::optional<QPointF> decodePlusCode(const QString &query)
{
    static const QRegularExpression fullCode(QStringLiteral("\\A[2-9C][2-9CFGHJMPQRV][2-9CFGHJMPQRVWX]{6}"
                                                             "\\+(?:[2-9CFGHJMPQRVWX]{2,})?\\z"));
    static const QRegularExpression paddedCode(QStringLiteral("^[2-9C][2-9CFGHJMPQRV](?:[2-9CFGHJMPQRVWX]{2}){0,2}(?:00){1,3}\\+$"));
    if (!fullCode.match(query).hasMatch() && !paddedCode.match(query).hasMatch())
        return {};
    if (query.size() != 9 && query.contains(u'0'))
        return {};
    double latitude = -90, longitude = -180;
    double latitudeStep = 20, longitudeStep = 20;
    for (const int index : {0, 2, 4, 6, 9}) {
        if (index + 1 >= query.size() || query.at(index) == u'0')
            break;
        if (index != 0) {
            latitudeStep /= 20;
            longitudeStep /= 20;
        }
        latitude += plusAlphabet.indexOf(query.at(index)) * latitudeStep;
        longitude += plusAlphabet.indexOf(query.at(index + 1)) * longitudeStep;
    }
    // Android validates the entire code but ignores digits beyond its 15-digit precision.
    constexpr qsizetype maximumLength = 16; // Includes the separator.
    const auto decodeLength = std::min(query.size(), maximumLength);
    for (qsizetype i = 11; i < decodeLength; ++i) {
        latitudeStep /= 5;
        longitudeStep /= 4;
        const auto digit = plusAlphabet.indexOf(query.at(i));
        latitude += digit / 4 * latitudeStep;
        longitude += digit % 4 * longitudeStep;
    }
    return QPointF(longitude + longitudeStep / 2, latitude + latitudeStep / 2);
}

// MaidenheadPoint.java: letter fields alternate with decimal squares.
constexpr std::array<double, 5> latitudeSteps{10, 1, 1.0 / 24, 1.0 / 240, 1.0 / 5760};
constexpr std::array<double, 5> longitudeSteps{20, 2, 1.0 / 12, 1.0 / 120, 1.0 / 2880};

QString maidenhead(const QPointF &location)
{
    double latitude = std::min(location.y() + 90, 180.0 - 0.0001);
    double longitude = std::min(location.x() + 180, 360.0 - 0.0001);
    QString result;
    for (size_t i = 0; i < latitudeSteps.size(); ++i) {
        if (i == 3)
            result += u' ';
        const auto base = i % 2 == 0 ? u'A' : u'0';
        const int row = static_cast<int>(latitude / latitudeSteps[i] + 1e-9);
        const int column = static_cast<int>(longitude / longitudeSteps[i] + 1e-9);
        result += QChar(base + column);
        result += QChar(base + row);
        latitude -= row * latitudeSteps[i];
        longitude -= column * longitudeSteps[i];
    }
    return result;
}

std::optional<QPointF> decodeMaidenhead(QString query)
{
    static const QRegularExpression locator(QStringLiteral("^[A-R]{2}[0-9]{2}([A-X]{2}([0-9]{2}([A-X]{2})?)?)?$"));
    query.remove(u' ');
    if (!locator.match(query).hasMatch())
        return {};
    double latitude = -90, longitude = -180;
    const auto pairs = static_cast<size_t>(query.size() / 2);
    for (size_t i = 0; i < pairs; ++i) {
        const auto base = i % 2 == 0 ? u'A' : u'0';
        longitude += (query.at(2 * i).unicode() - base) * longitudeSteps[i];
        latitude += (query.at(2 * i + 1).unicode() - base) * latitudeSteps[i];
    }
    return QPointF(longitude + longitudeSteps[pairs - 1] / 2, latitude + latitudeSteps[pairs - 1] / 2);
}

// SwissGridApproximation.java uses the same polynomial for LV03 and LV95,
// applying a false origin of 2 000 000 m east and 1 000 000 m north to LV95.
QString swissGrid(const QPointF &location, bool plus)
{
    const double x = (location.y() * 3600 - 169028.66) / 10000;
    const double y = (location.x() * 3600 - 26782.5) / 10000;
    const double easting = (plus ? 2600072.37 : 600072.37)
        + 211455.93 * y - 10938.51 * y * x - 0.36 * y * x * x - 44.54 * y * y * y;
    const double northing = (plus ? 1200147.07 : 200147.07)
        + 308807.95 * x + 3745.25 * y * y + 76.63 * x * x - 194.56 * y * y * x + 119.79 * x * x * x;
    const auto grouped = [](double value) {
        auto text = QLocale(QLocale::English, QLocale::UnitedStates).toString(value, 'f', 2);
        return text.replace(u',', u' ');
    };
    return QStringLiteral("%1, %2").arg(grouped(easting), grouped(northing));
}

std::optional<QPointF> decodeSwissGrid(const QString &query)
{
    static const QRegularExpression coordinates(QStringLiteral(
        "^(LV03|LV95)?\\s*([0-9 ]+(?:\\.[0-9]+)?),\\s*([0-9 ]+(?:\\.[0-9]+)?)$"));
    const auto match = coordinates.match(query);
    if (!match.hasMatch())
        return {};
    bool eastingValid, northingValid;
    const double easting = match.captured(2).remove(u' ').toDouble(&eastingValid);
    const double northing = match.captured(3).remove(u' ').toDouble(&northingValid);
    if (!eastingValid || !northingValid)
        return {};
    const bool plus = match.captured(1) == QLatin1String("LV95") || (match.captured(1).isEmpty() && easting >= 2000000);
    const double y = (easting - (plus ? 2600000 : 600000)) / 1000000;
    const double x = (northing - (plus ? 1200000 : 200000)) / 1000000;
    if (y < -0.2 || y > 0.3 || x < -0.15 || x > 0.15)
        return {};
    const double latitude = 16.9023892 + 3.238272 * x - 0.270978 * y * y
        - 0.002528 * x * x - 0.0447 * y * y * x - 0.0140 * x * x * x;
    const double longitude = 2.6779094 + 4.728982 * y + 0.791484 * y * x
        + 0.1306 * y * x * x - 0.0436 * y * y * y;
    return QPointF(longitude * 100 / 36, latitude * 100 / 36);
}
}

QStringList CoordinateFormats::defaults()
{
    return {formatId(formats[0]), formatId(formats[1]), formatId(formats[2]), formatId(formats[3]), formatId(formats[4])};
}

QStringList CoordinateFormats::sanitize(const QStringList &ids)
{
    QStringList result;
    for (const auto &raw : ids) {
        const int code = ProjectedCoordinates::code(raw);
        const auto id = code > 0 ? ProjectedCoordinates::id(code) : raw.trimmed().toLower();
        if (!result.contains(id) && (code > 0 || !title(id).isEmpty()))
            result.append(id);
    }
    return result.isEmpty() ? defaults() : result;
}

QVariantList CoordinateFormats::choices()
{
    QVariantList result;
    for (const auto &format : formats) {
        result.append(QVariantMap{{QStringLiteral("id"), formatId(format)},
            {QStringLiteral("title"), QCoreApplication::translate("CoordinateFormats", format.title)}});
    }
    return result;
}

QString CoordinateFormats::title(const QString &id)
{
    const int code = ProjectedCoordinates::code(id);
    if (code > 0)
        return ProjectedCoordinates::title(code);
    const auto entry = std::find_if(std::begin(formats), std::end(formats),
        [&id](const Format &format) { return formatId(format) == id; });
    return entry == std::end(formats) ? QString() : QCoreApplication::translate("CoordinateFormats", entry->title);
}

QString CoordinateFormats::format(const QString &id, const QPointF &location)
{
    if (!std::isfinite(location.y()) || !std::isfinite(location.x())
        || std::abs(location.y()) > 90 || std::abs(location.x()) > 180)
        return {};
    const int code = ProjectedCoordinates::code(id);
    if (code > 0)
        return ProjectedCoordinates::format(code, location);
    const auto entry = std::find_if(std::begin(formats), std::end(formats),
        [&id](const Format &format) { return formatId(format) == id; });
    if (entry == std::end(formats))
        return {};
    switch (entry->kind) {
    case Kind::Degrees:
    case Kind::Minutes:
    case Kind::Minutes4:
    case Kind::Seconds:
        return angle(location.y(), entry->kind, 'N', 'S') + QStringLiteral(", ")
            + angle(location.x(), entry->kind, 'E', 'W');
    case Kind::Utm:
    case Kind::Mgrs:
        try {
            const GeographicLib::GeoCoords grid(location.y(), location.x());
            return QString::fromStdString(entry->kind == Kind::Utm ? grid.UTMUPSRepresentation()
                                                                 : grid.MGRSRepresentation());
        } catch (const GeographicLib::GeographicErr &) {
            return {};
        }
    case Kind::PlusCode:
        return plusCode(location);
    case Kind::Swiss:
    case Kind::SwissPlus:
        return swissGrid(location, entry->kind == Kind::SwissPlus);
    case Kind::Maidenhead:
        return maidenhead(location);
    }
    return {};
}

std::optional<QPointF> CoordinateFormats::parseGrid(const QString &query)
{
    const auto text = query.simplified().toUpper();
    if (const auto plus = decodePlusCode(text))
        return plus;
    if (const auto locator = decodeMaidenhead(text))
        return locator;
    return decodeSwissGrid(text);
}

std::optional<QPointF> CoordinateFormats::recoverShortPlusCode(const QString &query, const QPointF &reference)
{
    const auto text = query.trimmed().toUpper();
    static const QRegularExpression shortCode(QStringLiteral("\\A(?:[2-9CFGHJMPQRVWX]{2}){0,3}\\+(?:[2-9CFGHJMPQRVWX]{2,})?\\z"));
    if (text.size() < 2 || !shortCode.match(text).hasMatch() || !std::isfinite(reference.x()) || !std::isfinite(reference.y())
        || std::abs(reference.y()) > 90 || std::abs(reference.x()) > 180)
        return {};
    const int missing = 8 - text.indexOf(u'+');
    const auto prefix = plusCode(reference).left(missing);
    auto result = decodePlusCode(prefix + text);
    if (!result)
        return {};
    const double precision = std::pow(20.0, 2 - missing / 2);
    if (result->y() - reference.y() > precision / 2 && result->y() - precision > -90)
        result->ry() -= precision;
    else if (result->y() - reference.y() < -precision / 2 && result->y() + precision < 90)
        result->ry() += precision;
    if (result->x() - reference.x() > precision / 2)
        result->rx() -= precision;
    else if (result->x() - reference.x() < -precision / 2)
        result->rx() += precision;
    if (result->x() >= 180) result->rx() -= 360;
    if (result->x() < -180) result->rx() += 360;
    return result;
}
