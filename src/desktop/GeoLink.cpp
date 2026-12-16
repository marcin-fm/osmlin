#include "GeoLink.h"

#include <QPointF>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>

namespace {
QGeoCoordinate coordinate(const QString &text)
{
    static const QRegularExpression pattern(QStringLiteral(
        R"(^([+-]?\d+(?:\.\d+)?),\s*([+-]?\d+(?:\.\d+)?)(?:,([+-]?\d+(?:\.\d+)?))?$)"));
    const auto match = pattern.match(text.trimmed());
    if (!match.hasMatch())
        return {};
    bool latitudeOk = false;
    bool longitudeOk = false;
    const double latitude = match.captured(1).toDouble(&latitudeOk);
    const double longitude = match.captured(2).toDouble(&longitudeOk);
    return latitudeOk && longitudeOk ? QGeoCoordinate(latitude, longitude) : QGeoCoordinate();
}

QString decode(QByteArray value)
{
    return QUrl::fromPercentEncoding(value.replace('+', ' ')).trimmed();
}

QString removeLabel(QString &text)
{
    static const QRegularExpression suffix(QStringLiteral(R"(\s*\(([^()]*)\)$)"));
    const auto match = suffix.match(text);
    if (!match.hasMatch())
        return {};
    text.truncate(match.capturedStart());
    return match.captured(1).trimmed();
}

QGeoCoordinate navigationCoordinate(const QString &latitudeText, const QString &longitudeText)
{
    bool latitudeOk = false;
    bool longitudeOk = false;
    const double latitude = latitudeText.toDouble(&latitudeOk);
    const double longitude = longitudeText.toDouble(&longitudeOk);
    if (!latitudeOk || !longitudeOk || !std::isfinite(latitude) || !std::isfinite(longitude))
        return {};
    return {latitude, longitude};
}

QGeoCoordinate navigationCoordinate(const QString &text)
{
    const auto parts = text.split(u',');
    return parts.size() == 2 ? navigationCoordinate(parts[0], parts[1]) : QGeoCoordinate();
}
}

std::optional<GeoLink> GeoLink::parse(const QString &uri)
{
    if (!uri.startsWith(QLatin1String("geo:"), Qt::CaseInsensitive) || uri.contains(u'#'))
        return std::nullopt;

    auto address = uri.trimmed();
    GeoLink result;
    if (!address.contains(u'?') || address.lastIndexOf(u'(') > address.lastIndexOf(u'='))
        result.label = removeLabel(address);
    if (!QUrl(address, QUrl::StrictMode).isValid())
        return std::nullopt;

    const auto body = address.mid(4).toUtf8();
    const auto question = body.indexOf('?');
    const auto parts = (question < 0 ? body : body.left(question)).split(';');
    auto position = QUrl::fromPercentEncoding(parts.first()).trimmed();
    const auto positionLabel = removeLabel(position);
    if (!positionLabel.isEmpty())
        result.label = positionLabel;
    result.position = coordinate(position);
    if (!result.position.isValid())
        return std::nullopt;

    for (qsizetype i = 1; i < parts.size(); ++i) {
        if (!parts[i].startsWith("u="))
            continue;
        bool parsed = false;
        const double uncertainty = parts[i].mid(2).toDouble(&parsed);
        if (!parsed || !std::isfinite(uncertainty) || uncertainty < 0)
            return std::nullopt;
    }

    if (question < 0)
        return result;

    for (const auto &parameter : body.mid(question + 1).split('&')) {
        const auto equals = parameter.indexOf('=');
        if (equals < 0)
            continue;
        const auto name = parameter.left(equals);
        const auto value = parameter.mid(equals + 1);
        if (name == "q") {
            result.query = decode(value);
        } else if (name == "m") {
            result.label = decode(value);
        } else if (name == "z") {
            bool parsed = false;
            const double zoom = value.toDouble(&parsed);
            if (parsed && std::isfinite(zoom) && zoom >= 0 && zoom <= 31)
                result.zoom = std::max(1, int(zoom));
        }
    }

    if (result.query.isEmpty())
        return result;

    auto queryPoint = result.query;
    QString queryLabel;
    const auto openingLabel = queryPoint.indexOf(u'(');
    if (openingLabel >= 0 && queryPoint.endsWith(u')')) {
        queryLabel = queryPoint.mid(openingLabel + 1, queryPoint.size() - openingLabel - 2).trimmed();
        queryPoint.truncate(openingLabel);
    }
    const auto target = coordinate(queryPoint);
    if (!target.isValid())
        return result;

    if (result.position.latitude() == 0 && result.position.longitude() == 0)
        result.position = target;
    if (!queryLabel.isEmpty())
        result.label = queryLabel;
    result.query.clear();
    return result;
}

QVariantMap GeoLink::toTarget() const
{
    return {{QStringLiteral("location"), QPointF(position.longitude(), position.latitude())},
            {QStringLiteral("label"), label},
            {QStringLiteral("query"), query},
            {QStringLiteral("zoom"), zoom}};
}

bool NavigationLink::matches(const QUrl &url)
{
    const auto host = url.host();
    const auto path = url.path();
    if ((url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https"))
        || (host != QLatin1String("osmand.net") && !host.endsWith(QLatin1String(".osmand.net")))
        || (path != QLatin1String("/map") && !path.startsWith(QLatin1String("/map/"))))
        return false;
    return path == QLatin1String("/map/navigate") || QUrlQuery(url).hasQueryItem(QStringLiteral("end"));
}

std::optional<NavigationLink> NavigationLink::parse(const QUrl &url)
{
    if (!url.isValid() || !matches(url))
        return std::nullopt;
    const QUrlQuery query(url);
    const auto value = [&query](const QString &name) {
        return query.queryItemValue(name, QUrl::FullyDecoded);
    };
    NavigationLink result;
    result.end = navigationCoordinate(value(QStringLiteral("end")));
    if (!result.end.isValid())
        return std::nullopt;
    result.start = navigationCoordinate(value(QStringLiteral("start")));
    result.profile = value(QStringLiteral("profile"));

    auto stops = value(QStringLiteral("via")).split(QRegularExpression(QStringLiteral("[,;]")));
    while (!stops.isEmpty() && stops.constLast().isEmpty())
        stops.removeLast();
    if (stops.size() % 2 == 0) {
        for (qsizetype index = 0; index < stops.size(); index += 2) {
            const auto stop = navigationCoordinate(stops[index], stops[index + 1]);
            if (stop.isValid())
                result.stops.append(stop);
        }
    }

    const auto parameters = value(QStringLiteral("params")).split(u',', Qt::SkipEmptyParts);
    static const QRegularExpression separator(QStringLiteral("[:=]"));
    for (const auto &parameter : parameters) {
        const auto split = parameter.indexOf(separator);
        const auto key = split < 0 ? parameter : parameter.left(split);
        if (!key.isEmpty())
            result.parameters.append({key, split < 0 ? QStringLiteral("true") : parameter.mid(split + 1)});
    }
    return result;
}
