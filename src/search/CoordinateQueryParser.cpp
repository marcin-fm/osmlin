#include "CoordinateQueryParser.h"

#include "CoordinateFormats.h"
#include "ProjectedCoordinates.h"
#include "desktop/GeoLink.h"

#include <GeographicLib/DMS.hpp>
#include <GeographicLib/GeoCoords.hpp>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>
#include <algorithm>
#include <cmath>

using CoordinateQueryParser::CoordinateTarget;

namespace {
std::optional<int> parseLinkZoom(const QString &text)
{
    bool ok = false;
    const double zoom = text.toDouble(&ok);
    if (!ok || !std::isfinite(zoom) || zoom < 0 || zoom > 31)
        return {};
    // Zero denotes an unspecified zoom in the map handoff.
    return std::max(1, int(zoom));
}

bool hasRouteParameters(const QUrlQuery &query)
{
    return query.hasQueryItem(QStringLiteral("route")) || query.hasQueryItem(QStringLiteral("from"))
        || query.hasQueryItem(QStringLiteral("to")) || query.hasQueryItem(QStringLiteral("end"));
}

std::optional<QPointF> validLinkPosition(const QString &latitudeText, const QString &longitudeText)
{
    bool latitudeOk = false, longitudeOk = false;
    const double latitude = latitudeText.toDouble(&latitudeOk);
    const double longitude = longitudeText.toDouble(&longitudeOk);
    if (!latitudeOk || !longitudeOk || !std::isfinite(latitude) || !std::isfinite(longitude)
        || std::abs(latitude) > 90 || std::abs(longitude) > 180)
        return {};
    return QPointF(longitude, latitude);
}

bool validMapFragmentPosition(const QStringList &parts)
{
    if (parts.size() != 3)
        return false;
    return validLinkPosition(parts[1], parts[2]).has_value();
}

std::optional<CoordinateTarget> parseOpenStreetMapLink(const QString &text)
{
    const QUrl url(text, QUrl::StrictMode);
    const auto host = url.host().toLower();
    if (!url.isValid() || (url.scheme() != u"http" && url.scheme() != u"https")
        || (host != u"osm.org" && host != u"openstreetmap.org" && host != u"www.openstreetmap.org")
        || !url.userInfo().isEmpty())
        return {};
    const QUrlQuery query(url);
    const bool routeLink = hasRouteParameters(query);
    if (url.path().startsWith(QStringLiteral("/go/"))) {
        // MapUtils.decodeShortLinkString interleaves longitude and latitude bits.
        static const QRegularExpression codePattern(QStringLiteral(R"(\A/go/([A-Za-z0-9_@~]{1,10})(-{0,2})/?\z)"));
        const auto match = codePattern.match(url.path());
        if (!match.hasMatch())
            return {};
        const auto code = match.capturedView(1);
        constexpr QLatin1StringView alphabet("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_~");
        quint64 longitude = 0;
        quint64 latitude = 0;
        for (const auto character : code) {
            const auto digit = alphabet.indexOf(character == u'@' ? u'~' : character);
            longitude <<= 3;
            latitude <<= 3;
            for (int bit = 2; bit >= 0; --bit) {
                longitude |= quint64((digit >> (2 * bit + 1)) & 1) << bit;
                latitude |= quint64((digit >> (2 * bit)) & 1) << bit;
            }
        }
        const auto scale = std::ldexp(1.0, -3 * int(code.size()));
        const int dashes = int(match.capturedLength(2));
        const int zoom = 3 * int(code.size()) - 8 - (dashes == 0 ? 0 : 3 - dashes);
        return CoordinateTarget{QPointF(double(longitude) * 360.0 * scale - 180.0,
                                        double(latitude) * 180.0 * scale - 90.0),
                                routeLink ? 0 : std::max(1, zoom)};
    }
    const auto markerLatitudes = query.allQueryItemValues(QStringLiteral("mlat"), QUrl::FullyDecoded);
    const auto markerLongitudes = query.allQueryItemValues(QStringLiteral("mlon"), QUrl::FullyDecoded);
    const auto fragment = url.fragment();
    const auto parts = fragment.startsWith(QStringLiteral("map="))
        ? fragment.sliced(4).section(u'&', 0, 0).split(u'/') : QStringList{};
    auto zoom = parts.size() == 3 ? parseLinkZoom(parts[0]) : std::nullopt;
    std::optional<QPointF> position;
    if (!markerLatitudes.isEmpty() || !markerLongitudes.isEmpty()) {
        if (markerLatitudes.size() != 1 || markerLongitudes.size() != 1)
            return {};
        position = validLinkPosition(markerLatitudes.first(), markerLongitudes.first());
        if (zoom && !validMapFragmentPosition(parts))
            zoom.reset();
    } else if (zoom) {
        position = validLinkPosition(parts[1], parts[2]);
    } else if (!url.hasFragment() && !routeLink) {
        const auto values = query.allQueryItemValues(QStringLiteral("query"), QUrl::FullyEncoded);
        if (values.size() != 1)
            return {};
        // A form-encoded '+' separates coordinates; an escaped '+' can be a sign.
        const auto coordinates = QUrl::fromPercentEncoding(values.first().toLatin1().replace('+', ' '));
        static const QRegularExpression separator(QStringLiteral("\\s*,\\s*|\\s+"));
        const auto pair = coordinates.trimmed().split(separator);
        if (pair.size() != 2)
            return {};
        position = validLinkPosition(pair[0], pair[1]);
    }
    if (!position)
        return {};
    return CoordinateTarget{*position, routeLink ? 0 : zoom.value_or(0)};
}

std::optional<CoordinateTarget> parseOsmAndMapLink(const QString &text)
{
    const QUrl url(text, QUrl::StrictMode);
    const auto host = url.host().toLower();
    if (!url.isValid() || (url.scheme() != u"http" && url.scheme() != u"https")
        || (host != u"osmand.net" && host != u"www.osmand.net"
            && host != u"test.osmand.net" && host != u"download.osmand.net")
        || !url.userInfo().isEmpty() || (url.path() != u"/map" && !url.path().startsWith(u"/map/")))
        return {};
    const QUrlQuery query(url);
    const auto latitudes = query.allQueryItemValues(QStringLiteral("lat"), QUrl::FullyDecoded);
    const auto longitudes = query.allQueryItemValues(QStringLiteral("lon"), QUrl::FullyDecoded);
    if (!latitudes.isEmpty() || !longitudes.isEmpty()) {
        if (latitudes.size() != 1 || longitudes.size() != 1)
            return {};
        const auto position = validLinkPosition(latitudes.first(), longitudes.first());
        if (!position)
            return {};
        auto zooms = query.allQueryItemValues(QStringLiteral("z"), QUrl::FullyDecoded);
        zooms.append(query.allQueryItemValues(QStringLiteral("zoom"), QUrl::FullyDecoded));
        const int zoom = zooms.size() == 1 && !hasRouteParameters(query)
            ? parseLinkZoom(zooms.first()).value_or(0) : 0;
        return CoordinateTarget{*position, zoom};
    }
    const auto pins = query.allQueryItemValues(QStringLiteral("pin"), QUrl::FullyDecoded);
    if (pins.size() != 1)
        return {};
    const auto coordinates = pins.first().split(u',');
    if (coordinates.size() != 2)
        return {};
    const auto position = validLinkPosition(coordinates[0], coordinates[1]);
    if (!position)
        return {};
    const auto parts = url.fragment().split(u'/');
    const int zoom = !hasRouteParameters(query) && (parts.size() == 1 || validMapFragmentPosition(parts))
        ? parseLinkZoom(parts.first()).value_or(0) : 0;
    return CoordinateTarget{*position, zoom};
}

std::optional<CoordinateTarget> parseGeoLocation(const QString &text)
{
    const auto link = GeoLink::parse(text);
    if (!link || !link->query.isEmpty())
        return {};
    const QUrlQuery query{QUrl(text)};
    const int zoom = query.allQueryItemValues(QStringLiteral("z")).size() == 1 ? link->zoom : 0;
    return CoordinateTarget{QPointF(link->position.longitude(), link->position.latitude()), zoom};
}

// LocationParser normalizes decimal commas and rejects out-of-range points.
// GeographicLib supplies the DMS, UTM and MGRS decoding used by the native core.
std::optional<CoordinateTarget> parseLocation(QString query)
{
    static const QRegularExpression directionMarks(QStringLiteral("[\u200e\u200f\u202c\u061c]"));
    static const QRegularExpression labelledDecimals(QStringLiteral(
        "\\A\\p{L}{2,}:? (-?[0-9]+\\.[0-9]+) \\p{L}{2,}:? (-?[0-9]+\\.[0-9]+)\\z"));
    static const QRegularExpression decimalComma(QStringLiteral("(?<=\\d),(?=\\d{3})"));
    static const QRegularExpression separator(QStringLiteral("[,;\\s]+"));
    static const QRegularExpression whitespace(QStringLiteral("\\s+"));
    // GeographicLib's fractional component check accepts exactly 60.0.
    static const QRegularExpression sixtySubdegrees(
        QStringLiteral("(?<![\\d.])60\\.0*\\s*['′’\"″”]"));
    query.remove(directionMarks);
    query = query.trimmed();
    if (query.contains(u'\n')) {
        const auto lines = query.split(u'\n');
        for (const auto &line : lines) {
            const auto candidate = line.trimmed();
            if (const auto point = parseOpenStreetMapLink(candidate))
                return point;
            if (const auto point = parseOsmAndMapLink(candidate))
                return point;
            if (!candidate.startsWith(QStringLiteral("geo:"), Qt::CaseInsensitive))
                continue;
            if (const auto target = parseGeoLocation(candidate))
                return target;
        }
        return std::nullopt;
    }
    if (const auto point = parseOpenStreetMapLink(query))
        return point;
    if (const auto point = parseOsmAndMapLink(query))
        return point;
    if (query.startsWith(QLatin1Char('(')) && query.endsWith(QLatin1Char(')')))
        query = query.sliced(1, query.size() - 2).trimmed();
    if (query.startsWith(QStringLiteral("geo:"), Qt::CaseInsensitive))
        return parseGeoLocation(query);
    if (query.startsWith(QStringLiteral("epsg:"), Qt::CaseInsensitive)) {
        const auto location = ProjectedCoordinates::parse(query);
        if (location)
            return CoordinateTarget{*location};
        return {};
    }
    if (const auto grid = CoordinateFormats::parseGrid(query))
        return CoordinateTarget{*grid};
    // A pasted labelled pair gives latitude first, as in Android's LocationParser fallback.
    const auto labelled = labelledDecimals.match(query);
    if (labelled.hasMatch())
        query = labelled.captured(1) + u' ' + labelled.captured(2);
    if (query.isEmpty() || !std::any_of(query.cbegin(), query.cend(), [](QChar c) { return c.isDigit(); }))
        return std::nullopt;
    if (query.contains(sixtySubdegrees))
        return std::nullopt;

    auto commas = decimalComma.globalMatch(query);
    if (commas.hasNext()) {
        const auto first = commas.next().capturedStart();
        if (commas.hasNext()) {
            const auto second = commas.next().capturedStart();
            query[first] = query[second] = QLatin1Char('.');
        }
    }

    const auto parts = query.split(separator, Qt::SkipEmptyParts);
    double latitude;
    double longitude;
    try {
        if (parts.size() == 2) {
            // GeoCoords normalizes longitude. Decode the angles directly so 181° is invalid.
            GeographicLib::DMS::DecodeLatLon(parts[0].toStdString(), parts[1].toStdString(), latitude, longitude);
        } else {
            const auto coordinate = GeographicLib::GeoCoords(query.simplified().toStdString());
            latitude = coordinate.Latitude();
            longitude = coordinate.Longitude();
        }
    } catch (const GeographicLib::GeographicErr &) {
        // Android also accepts spaces inside each angle, e.g. 56° 57' N, 24° 6' E.
        const auto angles = query.split(QLatin1Char(','));
        if (angles.size() != 2)
            return std::nullopt;
        try {
            auto first = angles[0];
            auto second = angles[1];
            GeographicLib::DMS::DecodeLatLon(first.remove(whitespace).toStdString(),
                                             second.remove(whitespace).toStdString(), latitude, longitude);
        } catch (const GeographicLib::GeographicErr &) {
            return std::nullopt;
        }
    }
    if (!std::isfinite(latitude) || !std::isfinite(longitude)
        || std::abs(latitude) > 90 || std::abs(longitude) > 180)
        return std::nullopt;
    return CoordinateTarget{QPointF(longitude, latitude)};
}

} // namespace

std::optional<CoordinateTarget> CoordinateQueryParser::parseWithCenter(const QString &text, const QPointF &center)
{
    if (const auto location = CoordinateFormats::recoverShortPlusCode(text, center))
        return CoordinateTarget{*location};
    return parseLocation(text);
}

QString CoordinateQueryParser::incompleteLatitude(const QString &text)
{
    // A single leading latitude is a cue to complete the pair, not a map result.
    static const QRegularExpression latitudePattern(QStringLiteral(
        "\\A(?:([NS])\\s*)?(-?[0-9]+(?:\\.[0-9]*)?)[\\s,;]*\\z"),
        QRegularExpression::CaseInsensitiveOption);
    const auto match = latitudePattern.match(text.trimmed());
    if (!match.hasMatch())
        return {};

    auto latitude = match.captured(2);
    const auto hemisphere = match.captured(1);
    bool ok = false;
    const double value = latitude.toDouble(&ok);
    if (!ok || std::abs(value) > 90 || (!hemisphere.isEmpty() && latitude.startsWith(u'-')))
        return {};
    if (hemisphere.compare(QLatin1String("S"), Qt::CaseInsensitive) == 0)
        latitude.prepend(u'-');
    return latitude;
}
