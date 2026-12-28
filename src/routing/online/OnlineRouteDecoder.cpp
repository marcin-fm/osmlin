#include "OnlineRouteDecoder.h"

#include <QCoreApplication>
#include <QGeoCoordinate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <limits>
#include <utility>

namespace {

QString osrmTurn(const QString &type, const QString &modifier, int exit)
{
    if ((type == QLatin1String("roundabout") || type == QLatin1String("rotary")
         || type == QLatin1String("roundabout turn")) && exit > 0)
        return QStringLiteral("RNDB%1").arg(exit);
    if (modifier == QLatin1String("uturn")) return QStringLiteral("TU");
    if (modifier == QLatin1String("sharp right")) return QStringLiteral("TSHR");
    if (modifier == QLatin1String("right")) return QStringLiteral("TR");
    if (modifier == QLatin1String("slight right")) return QStringLiteral("TSLR");
    if (modifier == QLatin1String("slight left")) return QStringLiteral("TSLL");
    if (modifier == QLatin1String("left")) return QStringLiteral("TL");
    if (modifier == QLatin1String("sharp left")) return QStringLiteral("TSHL");
    return QStringLiteral("C");
}

QString graphhopperTurn(int sign, int exit)
{
    switch (sign) {
    case -98: case -8: return QStringLiteral("TU");
    case -7: return QStringLiteral("KL");
    case -3: return QStringLiteral("TSHL");
    case -2: return QStringLiteral("TL");
    case -1: return QStringLiteral("TSLL");
    case 1: return QStringLiteral("TSLR");
    case 2: return QStringLiteral("TR");
    case 3: return QStringLiteral("TSHR");
    case 6: return QStringLiteral("RNDB%1").arg(exit);
    case 7: return QStringLiteral("KR");
    case 8: return QStringLiteral("TRU");
    default: return QStringLiteral("C");
    }
}

QString orsTurn(int type, int exit)
{
    if (type == 7 && exit > 0)
        return QStringLiteral("RNDB%1").arg(exit);
    static const QStringList turns{"TL", "TR", "TSHL", "TSHR", "TSLL", "TSLR", "C",
                                   "RNDB", "TR", "TU", "C", "KR", "KL", "KR"};
    return type >= 0 && type < turns.size() ? turns.at(type) : QStringLiteral("C");
}

bool decodePolyline(const QString &encoded, QList<QPointF> &points)
{
    qsizetype i = 0;
    qint64 lat = 0, lon = 0;
    const auto value = [&]() -> std::optional<qint64> {
        quint64 bits = 0;
        int shift = 0;
        while (i < encoded.size() && shift <= 30) {
            const int c = encoded.at(i++).unicode() - 63;
            if (c < 0 || c > 63) return {};
            bits |= quint64(c & 31) << shift;
            if (!(c & 32)) return (bits & 1) ? -qint64((bits >> 1) + 1) : qint64(bits >> 1);
            shift += 5;
        }
        return {};
    };
    while (i < encoded.size()) {
        const auto a = value(), b = value();
        if (!a || !b) return false;
        lat += *a; lon += *b;
        const QPointF point(lon / 1e5, lat / 1e5);
        if (!QGeoCoordinate(point.y(), point.x()).isValid()) return false;
        points.append(point);
    }
    return points.size() >= 2;
}

qsizetype nearestPoint(const QList<QPointF> &points, const QPointF &point, qsizetype start)
{
    qsizetype nearest = start;
    double best = std::numeric_limits<double>::infinity();
    for (qsizetype i = start; i < points.size(); ++i) {
        const auto delta = points.at(i) - point;
        const auto distance = delta.x() * delta.x() + delta.y() * delta.y();
        if (distance < best) {
            best = distance;
            nearest = i;
        }
    }
    return nearest;
}

void appendIndexedSteps(RouteProvider::Route &route, const QString &provider,
                        const QJsonObject &object, const QJsonObject &properties)
{
    QJsonArray genericSteps;
    if (provider == QLatin1String("graphhopper")) genericSteps = object.value(QStringLiteral("instructions")).toArray();
    if (provider == QLatin1String("ors"))
        for (const auto &segment : properties.value(QStringLiteral("segments")).toArray())
            for (const auto &step : segment.toObject().value(QStringLiteral("steps")).toArray()) genericSteps.append(step);
    for (const auto &stepValue : genericSteps) {
        const auto step = stepValue.toObject();
        const auto interval = step.value(provider == QLatin1String("ors") ? QStringLiteral("way_points") : QStringLiteral("interval")).toArray();
        if (interval.isEmpty() || !interval.at(0).isDouble()) continue;
        const int index = interval.at(0).toInt(-1);
        if (index < 0 || index >= route.points.size()) continue;
        const auto name = step.value(provider == QLatin1String("ors") ? QStringLiteral("name") : QStringLiteral("street_name")).toString();
        const auto text = step.value(provider == QLatin1String("ors") ? QStringLiteral("instruction") : QStringLiteral("text")).toString();
        const auto turn = provider == QLatin1String("ors") ? orsTurn(step.value(QStringLiteral("type")).toInt(-1),
                                                                     step.value(QStringLiteral("exit_number")).toInt())
            : graphhopperTurn(step.value(QStringLiteral("sign")).toInt(), step.value(QStringLiteral("exit_number")).toInt());
        route.steps.append({route.points.at(index), text, step.value(QStringLiteral("distance")).toDouble(), index, turn, false, {}, name});
    }
}

void appendLocationSteps(RouteProvider::Route &route, const QJsonObject &object)
{
    qsizetype searchFrom = 0;
    for (const auto &legValue : object.value(QStringLiteral("legs")).toArray()) {
        const auto leg = legValue.toObject();
        for (const auto &stepValue : leg.value(QStringLiteral("steps")).toArray()) {
            const auto step = stepValue.toObject();
            const auto maneuver = step.value(QStringLiteral("maneuver")).toObject();
            const auto location = maneuver.value(QStringLiteral("location")).toArray();
            if (location.size() < 2 || !location.at(0).isDouble() || !location.at(1).isDouble())
                continue;
            const QPointF point(location.at(0).toDouble(), location.at(1).toDouble());
            const auto nearest = nearestPoint(route.points, point, searchFrom);
            searchFrom = nearest;
            const auto modifier = maneuver.value(QStringLiteral("modifier")).toString();
            const auto name = step.value(QStringLiteral("name")).toString();
            const auto type = maneuver.value(QStringLiteral("type")).toString();
            const auto text = (modifier.isEmpty() ? type : modifier) + (name.isEmpty() ? QString() : QStringLiteral(" — ") + name);
            route.steps.append({route.points.at(nearest), text, step.value(QStringLiteral("distance")).toDouble(),
                                nearest, osrmTurn(type, modifier, maneuver.value(QStringLiteral("exit")).toInt()),
                                false, {}, name});
        }
    }
}

void appendStops(RouteProvider::Route &route, const QJsonObject &root,
                 const QList<QPointF> &stops, qsizetype waypointCount)
{
    // OSRM waypoints are snapped to the road; use them where supplied.
    // A leg can contain no maneuvers, so maneuver indices are not stop indices.
    const auto snapped = root.value(QStringLiteral("waypoints")).toArray();
    qsizetype stopSearchFrom = 0;
    for (qsizetype stop = 0; stop < stops.size(); ++stop) {
        QPointF point = stops.at(stop);
        if (snapped.size() == waypointCount) {
            const auto location = snapped.at(stop + 1).toObject().value(QStringLiteral("location")).toArray();
            if (location.size() >= 2 && location.at(0).isDouble() && location.at(1).isDouble())
                point = QPointF(location.at(0).toDouble(), location.at(1).toDouble());
        }
        const auto nearest = nearestPoint(route.points, point, stopSearchFrom);
        route.stopIndices.append(nearest);
        stopSearchFrom = nearest;
    }
}

} // namespace

RouteProvider::Route OnlineRouteDecoder::decode(const QByteArray &payload, const QString &provider,
                                                const QList<QPointF> &stops, const QList<QPointF> &waypoints)
{
    using namespace RouteProvider;
    Route result;
    const auto fail = [&result](const QString &message) {
        result.error = message;
        return result;
    };
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(payload, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return fail(QCoreApplication::translate("RouteProvider", "Invalid online routing response."));
    const auto root = document.object();
    if (provider == QLatin1String("osrm") && root.value(QStringLiteral("code")).toString() != QStringLiteral("Ok"))
        return fail(root.value(QStringLiteral("message")).toString(
            QCoreApplication::translate("RouteProvider", "Online routing found no route.")));
    if (provider != QLatin1String("osrm")) {
        const auto error = root.value(provider == QLatin1String("ors") ? QStringLiteral("error") : QStringLiteral("message"));
        if (!error.isUndefined()) {
            const auto message = error.isObject() ? error.toObject().value(QStringLiteral("message")).toString() : error.toString();
            if (!message.isEmpty()) return fail(message);
        }
    }
    QList<Route> routes;
    const auto entries = root.value(provider == QLatin1String("graphhopper") ? QStringLiteral("paths")
                                    : provider == QLatin1String("ors") ? QStringLiteral("features") : QStringLiteral("routes")).toArray();
    for (const auto &entry : entries) {
        const auto object = entry.toObject();
        Route route;
        const auto properties = object.value(QStringLiteral("properties")).toObject();
        const auto summary = provider == QLatin1String("ors") ? properties.value(QStringLiteral("summary")).toObject() : object;
        route.distance = summary.value(QStringLiteral("distance")).toDouble(-1);
        route.duration = summary.value(provider == QLatin1String("graphhopper") ? QStringLiteral("time") : QStringLiteral("duration")).toDouble(-1);
        if (provider == QLatin1String("graphhopper")) route.duration /= 1000;
        const auto geometry = object.value(provider == QLatin1String("graphhopper") ? QStringLiteral("points") : QStringLiteral("geometry")).toObject();
        if (route.distance < 0 || route.duration < 0)
            continue;
        bool valid = true;
        const auto encoded = object.value(QStringLiteral("points"));
        if (provider == QLatin1String("graphhopper") && encoded.isString())
            valid = decodePolyline(encoded.toString(), route.points);
        else if (geometry.value(QStringLiteral("type")).toString() != QLatin1String("LineString"))
            valid = false;
        for (const auto &coordinate : geometry.value(QStringLiteral("coordinates")).toArray()) {
            const auto pair = coordinate.toArray();
            if (pair.size() < 2 || !pair.at(0).isDouble() || !pair.at(1).isDouble()
                || !QGeoCoordinate(pair.at(1).toDouble(), pair.at(0).toDouble()).isValid()) {
                valid = false;
                break;
            }
            route.points.append({pair.at(0).toDouble(), pair.at(1).toDouble()});
        }
        if (!valid || route.points.size() < 2)
            continue;
        // Distribute total duration along the geometry when OSRM does not return
        // edge annotations. This keeps remaining-time and simulation calculations
        // meaningful even for servers which omit annotations.
        QList<double> lengths;
        double totalLength = 0;
        for (qsizetype i = 1; i < route.points.size(); ++i) {
            const auto a = route.points.at(i - 1);
            const auto b = route.points.at(i);
            const double length = QGeoCoordinate(a.y(), a.x()).distanceTo(QGeoCoordinate(b.y(), b.x()));
            lengths.append(length);
            totalLength += length;
        }
        for (const double length : lengths)
            route.edgeTimes.append(totalLength > 0 ? route.duration * length / totalLength
                                                  : route.duration / lengths.size());
        appendIndexedSteps(route, provider, object, properties);
        appendLocationSteps(route, object);
        appendStops(route, root, stops, waypoints.size());
        routes.append(std::move(route));
    }
    if (routes.isEmpty())
        return fail(QCoreApplication::translate("RouteProvider", "Online routing returned no valid route."));
    result = routes.takeFirst();
    result.alternatives = std::move(routes);
    return result;
}
