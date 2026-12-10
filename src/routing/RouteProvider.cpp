#include <OsmAndCore/QtExtensions.h>

#include "RouteGeometry.h"
#include "offline-maps/MapCatalog.h"
#include "tracks/TrackStartPointFinder.h"

#include <OsmAndCore.h>
#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/ICoreResourcesProvider.h>
#include <OsmAndCore/Utilities.h>
#include <binaryRoutePlanner.h>
#include <gpxRouteApproximation.h>
#include <routeDataBundle.h>
#include <routeDataResources.h>
#include <routeCalculationProgress.h>
#include <routePlannerFrontEnd.h>
#include <routeSegment.h>
#include <routeSegmentResult.h>
#include <transportRoutePlanner.h>
#include <transportRouteResult.h>
#include <transportRouteResultSegment.h>
#include <transportRoutingConfiguration.h>
#include <transportRoutingContext.h>
#include <transportRoutingObjects.h>

#include <QDir>
#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QGeoCoordinate>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSet>
#include <QTemporaryFile>
#include <QTimer>
#include <QUrlQuery>
#include <QXmlStreamReader>
#include <QtMath>

#include <algorithm>
#include <numeric>
#include <cmath>
#include <iterator>
#include <limits>

bool RouteProvider::shouldSplitIntermediateDirection(qsizetype directionPoint, qsizetype stopPoint,
                                                       double targetDistance)
{
    return directionPoint > stopPoint && targetDistance > 50;
}

std::optional<RouteProvider::IntermediateDirections> RouteProvider::associateIntermediateDirections(
    const Route &route, const QList<QPointF> &stops)
{
    if (stops.size() != route.stopIndices.size())
        return std::nullopt;
    qsizetype previous = 0;
    for (const auto index : route.stopIndices) {
        if (index < previous || index < 0 || index >= route.points.size())
            return std::nullopt;
        previous = index;
    }
    previous = 0;
    for (const auto &step : route.steps) {
        if (step.pointIndex < previous || step.pointIndex < 0 || step.pointIndex >= route.points.size())
            return std::nullopt;
        previous = step.pointIndex;
    }
    for (const auto &point : stops)
        if (!QGeoCoordinate(point.y(), point.x()).isValid())
            return std::nullopt;

    IntermediateDirections result{route.steps, {}};
    qsizetype direction = 0;
    for (qsizetype stop = 0; stop < stops.size(); ++stop) {
        const auto location = route.stopIndices.at(stop);
        while (direction < result.directions.size()
               && result.directions.at(direction).pointIndex < location)
            ++direction;
        if (direction == result.directions.size()) {
            if (result.directions.isEmpty())
                return std::nullopt;
            Step straight{route.points.at(location), QCoreApplication::translate("RouteProvider", "Continue"),
                          0, location, QStringLiteral("C")};
            result.directions.append(straight);
        } else if (result.directions.at(direction).pointIndex >= location) {
            const auto &next = result.directions.at(direction).location;
            const auto target = stops.at(stop);
            const bool reserveDirection = stop + 1 < stops.size()
                && route.stopIndices.at(stop + 1) <= result.directions.at(direction).pointIndex;
            if (reserveDirection || shouldSplitIntermediateDirection(result.directions.at(direction).pointIndex, location,
                    QGeoCoordinate(next.y(), next.x()).distanceTo(QGeoCoordinate(target.y(), target.x())))) {
                Step straight{route.points.at(location), QCoreApplication::translate("RouteProvider", "Continue"),
                              0, location, QStringLiteral("C")};
                result.directions.insert(direction, straight);
            }
        }
        result.stopDirections.append(direction++);
    }
    return result;
}

namespace {

RouteProvider::Route prepareOnlineMatchedRoute(const RouteProvider::Route &matched,
                                               const RouteProvider::Route &original,
                                               const QString &profile, const QDateTime &startTime);

class TrackApproximationProgress final : public RouteCalculationProgress {
public:
    explicit TrackApproximationProgress(std::shared_ptr<RouteProvider::ApproximationProgress> progress)
        : state(std::move(progress)) {}

    bool isCancelled() override { return state->cancelled.load() || cancelled; }

    void updateStatus(float from, int directQueue, float to, int reverseQueue) override
    {
        RouteCalculationProgress::updateStatus(from, directQueue, to, reverseQueue);
        if (total <= 0)
            state->fraction.store(std::clamp(getLinearProgress() / 100.0f, 0.0f, 1.0f));
    }

    void updateTotalApproximateDistance(float distance) override
    {
        RouteCalculationProgress::updateTotalApproximateDistance(distance);
        total = distance;
    }

    void updateApproximatedDistance(float distance) override
    {
        RouteCalculationProgress::updateApproximatedDistance(distance);
        if (total > 0)
            state->fraction.store(state->segmentOffset.load()
                                  + state->segmentScale.load() * std::clamp(distance / total, 0.0f, 1.0f));
    }

private:
    std::shared_ptr<RouteProvider::ApproximationProgress> state;
    float total = 0;
};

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

RouteProvider::Route onlineRoute(const QPointF &start, const QPointF &end,
                                 const QList<QPointF> &stops, const RouteProvider::Options &options,
                                 const QList<QUrl> &maps, const QString &profile)
{
    using namespace RouteProvider;
    Route result;
    const auto fail = [&result](const QString &message) {
        result.error = message;
        return result;
    };
    QUrl base(options.onlineUrl);
    if (!base.isValid() || (base.scheme() != QStringLiteral("http") && base.scheme() != QStringLiteral("https"))
        || base.host().isEmpty() || !base.userInfo().isEmpty() || base.hasFragment()
        || (base.hasQuery() && options.onlineProvider != QLatin1String("gpx")
            && options.onlineProvider != QLatin1String("graphhopper")))
        return fail(QCoreApplication::translate("RouteProvider", "Invalid online routing URL."));
    const auto vehicle = options.onlineVehicle;
    const auto provider = options.onlineProvider;
    const QStringList vehicles = provider == QLatin1String("ors")
        ? QStringList{"driving-car", "driving-hgv", "cycling-regular", "cycling-road", "cycling-mountain", "cycling-electric", "foot-walking", "foot-hiking", "wheelchair"}
        : provider == QLatin1String("graphhopper")
            ? QStringList{"car", "bike", "foot", "hike", "mtb", "racingbike", "scooter", "truck", "small_truck"}
            : QStringList{"car", "bike", "foot"};
    if (provider != QLatin1String("gpx") && !vehicles.contains(vehicle))
        return fail(QCoreApplication::translate("RouteProvider", "Invalid online routing vehicle."));
    if (provider != QLatin1String("osrm") && provider != QLatin1String("graphhopper")
        && provider != QLatin1String("ors") && provider != QLatin1String("gpx"))
        return fail(QCoreApplication::translate("RouteProvider", "Unknown online routing provider."));
    QList<QPointF> waypoints{start};
    waypoints.append(stops);
    waypoints.append(end);
    QStringList coordinates;
    for (const auto &point : waypoints) {
        if (!QGeoCoordinate(point.y(), point.x()).isValid())
            return fail(QCoreApplication::translate("RouteProvider", "Invalid route coordinate."));
        coordinates.append(QString::number(point.x(), 'f', 6) + u',' + QString::number(point.y(), 'f', 6));
    }
    QUrlQuery query(base);
    QJsonArray requestPoints;
    if (provider == QLatin1String("osrm")) {
        QString path = base.path();
        if (!path.endsWith(u'/')) path += u'/';
        base.setPath(path + vehicle + u'/' + coordinates.join(u';'));
        query.addQueryItem(QStringLiteral("overview"), QStringLiteral("full"));
        query.addQueryItem(QStringLiteral("steps"), QStringLiteral("true"));
        query.addQueryItem(QStringLiteral("alternatives"), QStringLiteral("true"));
        query.addQueryItem(QStringLiteral("geometries"), QStringLiteral("geojson"));
    } else if (provider == QLatin1String("ors")) {
        QString path = base.path();
        if (!path.endsWith(u'/')) path += u'/';
        base.setPath(path + vehicle + QStringLiteral("/geojson"));
        for (const auto &point : waypoints)
            requestPoints.append(QJsonArray{point.x(), point.y()});
    } else {
        for (const auto &point : waypoints)
            query.addQueryItem(QStringLiteral("point"), QString::number(point.y(), 'f', 6) + u',' + QString::number(point.x(), 'f', 6));
        if (provider == QLatin1String("graphhopper")) {
            query.addQueryItem(QStringLiteral("profile"), vehicle);
            query.addQueryItem(QStringLiteral("points_encoded"), QStringLiteral("false"));
            if (!options.onlineApiKey.isEmpty()) query.addQueryItem(QStringLiteral("key"), options.onlineApiKey);
        }
    }
    if (!query.isEmpty()) base.setQuery(query);
    QNetworkAccessManager manager;
    QNetworkRequest request(base);
    request.setTransferTimeout(15000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    QNetworkReply *reply;
    if (provider == QLatin1String("ors")) {
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        if (!options.onlineApiKey.isEmpty()) request.setRawHeader("Authorization", options.onlineApiKey.toUtf8());
        reply = manager.post(request, QJsonDocument(QJsonObject{{QStringLiteral("coordinates"), requestPoints}}).toJson(QJsonDocument::Compact));
    } else {
        reply = manager.get(request);
    }
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    const auto payload = reply->readAll();
    const auto networkError = reply->error();
    const auto networkMessage = reply->errorString();
    const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    delete reply;
    if (networkError != QNetworkReply::NoError)
        return fail(QCoreApplication::translate("RouteProvider", "Online routing failed: %1").arg(networkMessage));
    if (httpStatus < 200 || httpStatus >= 300)
        return fail(QCoreApplication::translate("RouteProvider", "Online routing failed (HTTP %1).").arg(httpStatus));
    if (provider == QLatin1String("gpx")) {
        QBuffer buffer;
        buffer.setData(payload);
        buffer.open(QIODevice::ReadOnly);
        auto document = OsmAnd::GpxDocument::loadFrom(buffer);
        if (!document) return fail(QCoreApplication::translate("RouteProvider", "Invalid GPX routing response."));
        TrackSelection selection;
        selection.document = document;
        selection.connectRoutePointsStraight = true;
        TrackApproach approach;
        approach.fromBeginning = true;
        auto route = RouteProvider::followTrack(selection, {}, profile, approach);
        if (route.points.size() < 2)
            return fail(QCoreApplication::translate("RouteProvider", "GPX routing response contains no route."));
        QDateTime externalStartTime;
        if (options.onlineGpxTimestamps) {
            QList<QDateTime> times;
            QList<QPointF> points;
            for (const auto &track : document->tracks)
                for (const auto &segment : track->segments)
                    for (const auto &point : segment->points) {
                        points.append({point->position.longitude, point->position.latitude});
                        times.append(point->timestamp);
                    }
            if (points == route.points && times.size() == route.points.size()) {
                QList<double> durations;
                for (qsizetype i = 1; i < times.size(); ++i) {
                    if (!times.at(i - 1).isValid() || !times.at(i).isValid() || times.at(i) <= times.at(i - 1)) {
                        durations.clear();
                        break;
                    }
                    durations.append(times.at(i - 1).msecsTo(times.at(i)) / 1000.0);
                }
                if (durations.size() == route.points.size() - 1) {
                    route.edgeTimes = durations;
                    route.duration = std::accumulate(durations.cbegin(), durations.cend(), 0.0);
                    externalStartTime = times.first();
                }
            }
        }
        if (options.onlineGpxApproximate) {
            const auto approximationProfile = options.onlineGpxApproximationProfile.isEmpty() ? profile : options.onlineGpxApproximationProfile;
            auto approximated = RouteProvider::approximateTrack(maps, route.points, approximationProfile, 50.0, options);
            if (approximated.error.isEmpty() && approximated.points.size() >= 2) {
                auto prepared = prepareOnlineMatchedRoute(approximated, route, approximationProfile,
                                                         externalStartTime);
                if (prepared.error.isEmpty() && prepared.points.size() >= 2)
                    route = std::move(prepared);
            }
        }
        qsizetype from = 0;
        for (const auto &stop : stops) {
            double best = std::numeric_limits<double>::infinity();
            qsizetype nearest = from;
            for (qsizetype i = from; i < route.points.size(); ++i) {
                const auto delta = route.points.at(i) - stop;
                const auto distance = delta.x() * delta.x() + delta.y() * delta.y();
                if (distance < best) { best = distance; nearest = i; }
            }
            route.stopIndices.append(nearest);
            from = nearest;
        }
        return route;
    }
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
        qsizetype searchFrom = 0;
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
        for (const auto &legValue : object.value(QStringLiteral("legs")).toArray()) {
            const auto leg = legValue.toObject();
            for (const auto &stepValue : leg.value(QStringLiteral("steps")).toArray()) {
                const auto step = stepValue.toObject();
                const auto maneuver = step.value(QStringLiteral("maneuver")).toObject();
                const auto location = maneuver.value(QStringLiteral("location")).toArray();
                if (location.size() < 2 || !location.at(0).isDouble() || !location.at(1).isDouble())
                    continue;
                const QPointF point(location.at(0).toDouble(), location.at(1).toDouble());
                qsizetype nearest = searchFrom;
                double best = std::numeric_limits<double>::infinity();
                for (qsizetype i = searchFrom; i < route.points.size(); ++i) {
                    const auto delta = route.points.at(i) - point;
                    const auto distance = delta.x() * delta.x() + delta.y() * delta.y();
                    if (distance < best) { best = distance; nearest = i; }
                }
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
        // OSRM waypoints are snapped to the road; use them where supplied.
        // A leg can contain no maneuvers, so maneuver indices are not stop indices.
        const auto snapped = root.value(QStringLiteral("waypoints")).toArray();
        qsizetype stopSearchFrom = 0;
        for (qsizetype stop = 0; stop < stops.size(); ++stop) {
            QPointF point = stops.at(stop);
            if (snapped.size() == waypoints.size()) {
                const auto location = snapped.at(stop + 1).toObject().value(QStringLiteral("location")).toArray();
                if (location.size() >= 2 && location.at(0).isDouble() && location.at(1).isDouble())
                    point = QPointF(location.at(0).toDouble(), location.at(1).toDouble());
            }
            qsizetype nearest = stopSearchFrom;
            double best = std::numeric_limits<double>::infinity();
            for (qsizetype i = stopSearchFrom; i < route.points.size(); ++i) {
                const auto delta = route.points.at(i) - point;
                const double distance = delta.x() * delta.x() + delta.y() * delta.y();
                if (distance < best) { best = distance; nearest = i; }
            }
            route.stopIndices.append(nearest);
            stopSearchFrom = nearest;
        }
        routes.append(std::move(route));
    }
    if (routes.isEmpty())
        return fail(QCoreApplication::translate("RouteProvider", "Online routing returned no valid route."));
    result = routes.takeFirst();
    result.alternatives = std::move(routes);
    return result;
}

QMutex routingFilesMutex;
QMutex pluginRoutersMutex;

struct PluginRouter {
    QString fileName;
    QString name;
    QByteArray xml;

    std::string nativeKey() const { return (fileName + u'/' + name).toStdString(); }
};

QMap<QString, QMap<QString, PluginRouter>> pluginRouters;
quint64 pluginGeneration = 0;
const auto pluginRouterPrefix = QStringLiteral("plugin:");

std::optional<PluginRouter> findPluginRouter(const QString &id)
{
    if (!id.startsWith(pluginRouterPrefix))
        return {};
    const auto separator = id.indexOf(u'/', pluginRouterPrefix.size());
    if (separator < 0)
        return {};
    const auto owner = id.mid(pluginRouterPrefix.size(), separator - pluginRouterPrefix.size());
    const auto key = id.mid(separator + 1);
    const QMutexLocker lock(&pluginRoutersMutex);
    const auto group = pluginRouters.constFind(owner);
    if (group == pluginRouters.cend())
        return {};
    const auto router = group->constFind(key);
    return router == group->cend() ? std::nullopt : std::optional<PluginRouter>(*router);
}

QMap<QString, PluginRouter> readPluginRouters(const QMap<QString, QByteArray> &files)
{
    static const QSet<QString> ruleTags{
        QStringLiteral("select"), QStringLiteral("if"), QStringLiteral("ifnot"), QStringLiteral("gt"),
        QStringLiteral("ge"), QStringLiteral("lt"), QStringLiteral("le"), QStringLiteral("eq"),
        QStringLiteral("min"), QStringLiteral("max")};
    QMap<QString, PluginRouter> result;
    for (auto file = files.cbegin(); file != files.cend(); ++file) {
        QXmlStreamReader reader(file.value());
        QStringList stack;
        bool hasProfile = false;
        while (!reader.atEnd()) {
            reader.readNext();
            if (reader.isDTD())
                return {};
            if (reader.isEndElement()) {
                stack.removeLast();
                continue;
            }
            if (!reader.isStartElement())
                continue;
            if (stack.size() >= 32 || !reader.namespaceUri().isEmpty())
                return {};
            const auto tag = reader.name();
            const auto parent = stack.isEmpty() ? QString() : stack.constLast();
            if (parent.isEmpty()) {
                if (tag != u"osmand_routing_config")
                    return {};
            } else if (tag == u"routingProfile" && parent == u"osmand_routing_config") {
                const auto name = reader.attributes().value(u"name").toString();
                const auto key = file.key() + u'/' + name;
                if (name.isEmpty() || name.contains(u'/') || result.contains(key))
                    return {};
                result.insert(key, {file.key(), name, file.value()});
                hasProfile = true;
            } else if (tag == u"attribute" && (parent == u"osmand_routing_config" || parent == u"routingProfile")) {
                // Both the global configuration and a profile can have attributes.
            } else if (tag == u"parameter" && parent == u"routingProfile") {
                if (reader.attributes().value(u"id").isEmpty())
                    return {};
            } else if ((tag == u"way" || tag == u"point") && parent == u"routingProfile") {
                const auto attribute = reader.attributes().value(u"attribute").toString().toStdString();
                if (parseRouteDataObjectAttribute(attribute, RouteDataObjectAttribute::UNDEFINED)
                    == RouteDataObjectAttribute::UNDEFINED)
                    return {};
            } else if (!ruleTags.contains(tag.toString())
                       || (parent != u"way" && parent != u"point" && !ruleTags.contains(parent))) {
                return {};
            }
            stack.append(tag.toString());
        }
        if (reader.hasError() || !hasProfile)
            return {};
    }
    return result;
}

struct RoutingProfile {
    const char *id;
    const char *name;
    const char *router;
    const char *variant;
    double speed;
    int speedLimitProfile = RouteTypeRule::PROFILE_NONE;
};

// ApplicationMode and OsmandSettings define the profiles, routing modes and default speeds.
const RoutingProfile routingProfiles[] = {
    {"car", QT_TRANSLATE_NOOP("RouteProvider", "Car"), "car", "default", 12.5, RouteTypeRule::PROFILE_CAR},
    {"bicycle", QT_TRANSLATE_NOOP("RouteProvider", "Bicycle"), "bicycle", "default", 2.77},
    {"pedestrian", QT_TRANSLATE_NOOP("RouteProvider", "Walking"), "pedestrian", "default", 1.11},
    {"public_transport", QT_TRANSLATE_NOOP("RouteProvider", "Public transport"), nullptr, "default", 10},
    {"truck", QT_TRANSLATE_NOOP("RouteProvider", "Truck"), "car", "truck", 12.5, RouteTypeRule::PROFILE_TRUCK},
    {"motorcycle", QT_TRANSLATE_NOOP("RouteProvider", "Motorcycle"), "car", "motorcycle", 12.5,
     RouteTypeRule::PROFILE_CAR},
    {"moped", QT_TRANSLATE_NOOP("RouteProvider", "Moped"), "moped", "default", 2.77},
    {"train", QT_TRANSLATE_NOOP("RouteProvider", "Train"), "train", "default", 10},
    {"boat", QT_TRANSLATE_NOOP("RouteProvider", "Boat"), "boat", "default", 1.38},
    {"aircraft", QT_TRANSLATE_NOOP("RouteProvider", "Aircraft"), nullptr, "default", 200},
    {"ski", QT_TRANSLATE_NOOP("RouteProvider", "Skiing"), "ski", "default", 1.38},
    {"horse", QT_TRANSLATE_NOOP("RouteProvider", "Horseback riding"), "horsebackriding", "default", 1.66},
};

const RoutingProfile *findProfile(const QString &id)
{
    const auto entry = std::find_if(std::begin(routingProfiles), std::end(routingProfiles),
                                    [&id](const auto &profile) { return id == QLatin1String(profile.id); });
    return entry == std::end(routingProfiles) ? nullptr : entry;
}

std::time_t conditionalRoutingTime(const RouteProvider::Options &options)
{
    // Android RouteProvider uses the departure time of the calculation for conditional tags.
    return options.considerTemporaryLimitations ? options.departureTime.value_or(std::time(nullptr)) : 0;
}

QPointF coordinate(int x, int y)
{
    const auto location = OsmAnd::Utilities::convert31ToLatLon({x, y});
    return {location.longitude, location.latitude};
}

// Mirrors RouteCalculationResult.toString, without appending the core's lane debug encoding.
QString instruction(TurnType &turn)
{
    const auto text = [](const char *message) { return QCoreApplication::translate("RouteProvider", message); };
    if (turn.isRoundAbout())
        return text(QT_TR_NOOP("Take exit %1")).arg(turn.getExitOut());
    switch (turn.getValue()) {
    case TurnType::C: return text(QT_TR_NOOP("Go ahead"));
    case TurnType::TSLL: return text(QT_TR_NOOP("Turn slightly left"));
    case TurnType::TL: return text(QT_TR_NOOP("Turn left"));
    case TurnType::TSHL: return text(QT_TR_NOOP("Turn sharply left"));
    case TurnType::TSLR: return text(QT_TR_NOOP("Turn slightly right"));
    case TurnType::TR: return text(QT_TR_NOOP("Turn right"));
    case TurnType::TSHR: return text(QT_TR_NOOP("Turn sharply right"));
    case TurnType::TU:
    case TurnType::TRU: return text(QT_TR_NOOP("Make a U-turn"));
    case TurnType::KL: return text(QT_TR_NOOP("Keep left"));
    case TurnType::KR: return text(QT_TR_NOOP("Keep right"));
    default: return {};
    }
}

QList<RouteProvider::Lane> laneDirections(const std::vector<int> &encoded)
{
    QList<RouteProvider::Lane> lanes;
    for (const int lane : encoded) {
        RouteProvider::Lane directions;
        directions.recommended = lane % 2 == 1;
        const auto appendTurn = [&directions](int turn) {
            directions.turns.append(QString::fromStdString(TurnType::valueOf(turn, false).toXmlString()));
        };
        const auto primary = TurnType::getPrimaryTurn(lane);
        appendTurn(primary ? primary : TurnType::C);
        if (const auto secondary = TurnType::getSecondaryTurn(lane))
            appendTurn(secondary);
        if (const auto tertiary = TurnType::getTertiaryTurn(lane))
            appendTurn(tertiary);
        lanes.append(std::move(directions));
    }
    return lanes;
}

class RoutingFiles {
public:
    explicit RoutingFiles(const QList<QUrl> &maps)
    {
        for (const auto &map : maps) {
            if (!map.isLocalFile())
                continue;
            const auto name = QFile::encodeName(map.toLocalFile()).toStdString();
            const auto update = !MapCatalog::livePatchRegion(QFileInfo(map.toLocalFile()).fileName()).isEmpty();
            if (const auto file = initBinaryMapFile(name, update, true)) {
                m_paths.push_back(name);
                for (const auto &index : file->hhIndexes)
                    m_fastProfiles.insert(index->profile);
            }
        }
    }

    ~RoutingFiles()
    {
        for (const auto &path : m_paths)
            closeBinaryMapFile(path);
    }

    bool isEmpty() const { return m_paths.empty(); }
    bool hasFastRouting(const std::string &profile) const { return m_fastProfiles.count(profile) != 0; }

private:
    std::vector<std::string> m_paths;
    std::set<std::string> m_fastProfiles;
};

using Gpx = OsmAnd::GpxDocument;
using Extension = OsmAnd::GpxExtensions::GpxExtension;
using NativeSegments = std::vector<std::shared_ptr<RouteSegmentResult>>;

std::shared_ptr<RoutingConfigurationBuilder> loadRoutingProfiles(const std::optional<PluginRouter> &plugin = {})
{
    QByteArray xml;
    if (plugin) {
        xml = plugin->xml;
    } else {
        const auto resources = OsmAnd::getCoreResourcesProvider();
        if (!resources)
            return {};
        xml = resources->getResource(QStringLiteral("routing/routing.xml"));
    }
    QTemporaryFile rules(QDir::temp().filePath(QStringLiteral("osmlin-routing.XXXXXX")));
    if (xml.isEmpty() || !rules.open() || rules.write(xml) != xml.size() || !rules.flush())
        return {};
    const auto path = QFile::encodeName(rules.fileName());
    const auto fileName = plugin ? plugin->fileName.toUtf8() : QByteArray();
    return parseRoutingConfigurationFromXml(path.constData(), fileName.constData());
}

bool isDimension(const RoutingParameter &parameter)
{
    return parameter.type == RoutingParameterType::NUMERIC
        && (parameter.id == "width" || parameter.id == "height" || parameter.id == "length"
             || parameter.id == "weight");
}

std::shared_ptr<RouteSegmentPoint> findNearbySegment(const QPointF &point, const QString &profile)
{
    const auto definition = findProfile(profile);
    const auto plugin = findPluginRouter(profile);
    if (!plugin && (!definition || !definition->router))
        return {};
    const auto router = plugin ? plugin->nativeKey() : std::string(definition->router);
    const auto builder = loadRoutingProfiles(plugin);
    if (!builder || builder->routers.find(router) == builder->routers.end())
        return {};

    MAP_STR_STR parameters;
    RoutePlannerFrontEnd planner;
    const auto context = planner.buildRoutingContext(builder->build(
        definition && QLatin1String(definition->variant) != QLatin1String("default")
            ? std::string(definition->variant) : router, 10, parameters));
    const auto tap = OsmAnd::Utilities::convertLatLonTo31({point.y(), point.x()});
    return findRouteSegment(tap.x, tap.y, context.get());
}

int speedProfile(const QString &profile)
{
    const auto definition = findProfile(profile);
    return definition ? definition->speedLimitProfile : RouteTypeRule::PROFILE_NONE;
}

MAP_STR_STR routingParameters(GeneralRouter &router, const std::string &variant,
                             const RouteProvider::Options &options)
{
    const auto definitions = router.getParametersList(variant);
    QHash<QString, QString> choices;
    for (const auto &parameter : definitions) {
        if (parameter.type != RoutingParameterType::BOOLEAN || parameter.group.empty())
            continue;
        const auto group = QString::fromStdString(parameter.group);
        const auto id = QString::fromStdString(parameter.id);
        if (options.groups.value(group) == id)
            choices.insert(group, id);
    }

    MAP_STR_STR parameters;
    for (const auto &parameter : definitions) {
        const auto id = QString::fromStdString(parameter.id);
        if (parameter.type == RoutingParameterType::BOOLEAN) {
            const auto group = QString::fromStdString(parameter.group);
            const auto choice = choices.value(group);
            const auto enabled = choice.isEmpty() ? options.switches.value(id, parameter.defaultBoolean) : choice == id;
            // Android omits false booleans: rules test for the key's presence.
            if (enabled)
                parameters[parameter.id] = "true";
        } else if (isDimension(parameter)) {
            const auto value = options.dimensions.value(id, parameter.defaultNumeric);
            parameters[parameter.id] = std::isfinite(value) && value >= 0
                ? QString::number(value, 'f', 6).toStdString() : parameter.getDefaultString();
        } else {
            const auto selected = options.numericChoices.value(id).toStdString();
            const bool valid = parameter.type == RoutingParameterType::NUMERIC
                && !selected.empty() && std::any_of(parameter.possibleValues.begin(), parameter.possibleValues.end(),
                    [&parameter, &selected](double value) { return parameter.getNumericValueAsString(value) == selected; });
            parameters[parameter.id] = valid ? selected : parameter.getDefaultString();
        }
    }
    if (variant != "default")
        parameters["profile_" + variant] = "true";
    return parameters;
}

// RouteExporter generates the track points and types needed by RouteImporter.
// Each bundle after the first shares its starting point with the preceding bundle.
std::shared_ptr<Gpx::TrkSegment> exportSegment(const NativeSegments &segments,
                                              std::vector<int> routePoints = {})
{
    auto result = std::make_shared<Gpx::TrkSegment>();
    auto resources = std::make_shared<RouteDataResources>(std::vector<Location>(), routePoints);
    auto route = std::make_shared<Extension>();
    route->name = QStringLiteral("route");
    auto types = std::make_shared<Extension>();
    types->name = QStringLiteral("types");

    for (const auto &segment : segments)
        segment->collectTypes(resources);
    for (const auto &segment : segments)
        segment->collectNames(resources);

    for (const auto &segment : segments) {
        const auto startIndex = resources->getCurrentSegmentStartLocationIndex();
        auto bundle = std::make_shared<RouteDataBundle>(resources);
        segment->writeToBundle(bundle);
        auto entry = std::make_shared<Extension>();
        entry->name = QStringLiteral("segment");
        for (const auto &[key, value] : bundle->data) {
            // These are the fields copied by OsmAnd's GpxUtilities.RouteSegment.
            if (key != "pointNames")
                entry->attributes.insert(QString::fromStdString(key), QString::fromStdString(value));
        }
        route->subextensions.append(entry);
        const auto &attributes = entry->attributes;
        auto saved = std::make_shared<Gpx::RouteSegment>();
        saved->id = attributes.value(QStringLiteral("id"));
        saved->length = attributes.value(QStringLiteral("length"));
        saved->startTrackPointIndex = attributes.value(QStringLiteral("startTrkptIdx"));
        saved->segmentTime = attributes.value(QStringLiteral("segmentTime"));
        saved->speed = attributes.value(QStringLiteral("speed"));
        saved->turnType = attributes.value(QStringLiteral("turnType"));
        saved->skipTurn = attributes.value(QStringLiteral("skipTurn"));
        saved->turnLanes = attributes.value(QStringLiteral("turnLanes"));
        saved->turnAngle = attributes.value(QStringLiteral("turnAngle"));
        saved->types = attributes.value(QStringLiteral("types"));
        saved->pointTypes = attributes.value(QStringLiteral("pointTypes"));
        saved->names = attributes.value(QStringLiteral("names"));
        result->routeSegments.append(saved);

        const auto first = segment->getStartPointIndex();
        const auto last = segment->getEndPointIndex();
        const auto direction = first <= last ? 1 : -1;
        const auto heights = segment->object->calculateHeightArray();
        const auto start = startIndex >= result->points.size() ? first : first + direction;
        for (int i = start; i != last + direction; i += direction) {
            auto point = std::make_shared<Gpx::WptPt>();
            const auto location = segment->getPoint(i);
            point->position = {location.lat, location.lon};
            point->speed = segment->segmentSpeed;
            const auto heightIndex = 2 * static_cast<size_t>(i) + 1;
            if (heightIndex < heights.size())
                point->elevation = heights.at(heightIndex);
            result->points.append(point);
        }
    }

    for (const auto &rule : resources->insertOrder) {
        auto entry = std::make_shared<Extension>();
        entry->name = QStringLiteral("type");
        auto saved = std::make_shared<Gpx::RouteType>();
        saved->tag = QString::fromStdString(rule.getTag());
        saved->value = QString::fromStdString(rule.getValue());
        entry->attributes.insert(QStringLiteral("t"), saved->tag);
        entry->attributes.insert(QStringLiteral("v"), saved->value);
        types->subextensions.append(entry);
        result->routeTypes.append(saved);
    }
    if (!types->subextensions.isEmpty()) {
        result->extensions.append(route);
        result->extensions.append(types);
    }
    return result;
}

void addApproximationTimes(Gpx::TrkSegment &track, const NativeSegments &segments, const QDateTime &start)
{
    if (!start.isValid() || start.toMSecsSinceEpoch() <= 0 || track.points.isEmpty())
        return;

    // Keep the source anchor even when the generated geometry cannot be timed.
    track.points.first()->timestamp = start;
    QList<qint64> elapsed;
    elapsed.reserve(track.points.size());
    elapsed.append(0);
    QList<float> speeds;
    speeds.reserve(track.points.size());
    const auto maximumElapsed = std::numeric_limits<qint64>::max() - start.toMSecsSinceEpoch();
    std::shared_ptr<RouteSegmentResult> previous;
    for (const auto &road : segments) {
        const auto speed = road->segmentSpeed;
        const auto edges = std::abs(road->getEndPointIndex() - road->getStartPointIndex());
        const bool gap = previous && !road->continuesBeyondRouteSegment(previous);
        const auto exportedEdges = edges + (gap ? 1 : 0);
        if (edges == 0 || !std::isfinite(speed) || exportedEdges > track.points.size() - elapsed.size())
            return;
        for (int edge = 0; edge < exportedEdges; ++edge) {
            const auto &a = track.points.at(elapsed.size() - 1)->position;
            const auto &b = track.points.at(elapsed.size())->position;
            const auto distance = OsmAnd::Utilities::distance(a.longitude, a.latitude, b.longitude, b.latitude);
            // Android times the gap at the next road's speed. The connector's
            // first point still belongs to the preceding road.
            const auto duration = speed > 0 ? distance / speed * 1000.0 : 0.0;
            if (!std::isfinite(duration) || duration >= double(maximumElapsed - elapsed.last()))
                return;
            speeds.append(gap && edge == 0 ? previous->segmentSpeed : speed);
            elapsed.append(elapsed.last() + static_cast<qint64>(duration));
        }
        previous = road;
    }
    if (elapsed.size() != track.points.size() || speeds.isEmpty())
        return;

    // Shared endpoints use the next road's speed, as on Android.
    speeds.append(speeds.last());
    for (qsizetype i = 0; i < elapsed.size(); ++i) {
        track.points[i]->timestamp = start.addMSecs(elapsed.at(i));
        track.points[i]->speed = speeds.at(i);
    }
}

void setPointExtension(Gpx::WptPt &point, const QString &name, const QString &value)
{
    auto extension = std::make_shared<Extension>();
    extension->name = name;
    extension->value = value;
    point.addExtension(extension);
}

QGeoCoordinate geoCoordinate(const QPointF &point)
{
    return {point.y(), point.x()};
}

QList<QPointF> gpxPoints(const QList<OsmAnd::Ref<Gpx::WptPt>> &source, QList<qsizetype> *indices = nullptr)
{
    QList<QPointF> result;
    for (const auto &point : source) {
        if (!point) {
            if (indices)
                indices->append(-1);
            continue;
        }
        const auto &position = point->position;
        const QPointF coordinate(position.longitude, position.latitude);
        const bool valid = geoCoordinate(coordinate).isValid();
        if (valid && (result.isEmpty() || result.constLast() != coordinate))
            result.append(coordinate);
        if (indices)
            indices->append(valid ? result.size() - 1 : -1);
    }
    return result;
}

void addMissingTurns(RouteProvider::Route &route, double speed)
{
    const auto &points = route.points;
    const int minimumDistance = int(7 + speed * 2);
    qsizetype previousBearingPoint = 0;
    qsizetype turnStart = 0;
    double before = 0;
    double afterDistance = 0;
    for (qsizetype i = 1; i + 1 < points.size(); ++i) {
        const auto current = geoCoordinate(points[i]);
        const auto next = geoCoordinate(points[i + 1]);
        while (previousBearingPoint + 1 < i
               && geoCoordinate(points[previousBearingPoint + 1]).distanceTo(current) > 70)
            ++previousBearingPoint;
        if (afterDistance == 0) {
            before = geoCoordinate(points[previousBearingPoint]).azimuthTo(current);
            turnStart = i;
        }
        afterDistance += current.distanceTo(next);
        if (afterDistance < minimumDistance)
            continue;
        afterDistance = 0;
        const double turn = std::remainder(current.azimuthTo(next) - before, 360.0);
        const double angle = std::abs(turn);
        if (angle <= 30)
            continue;
        int type = turn < 0 ? TurnType::TSLL : TurnType::TSLR;
        if (angle >= 180 || (turn < 0 && angle >= 150))
            type = TurnType::TU;
        else if (angle >= 120)
            type = turn < 0 ? TurnType::TSHL : TurnType::TSHR;
        else if (angle >= 60)
            type = turn < 0 ? TurnType::TL : TurnType::TR;
        auto direction = TurnType::valueOf(type, false);
        route.steps.append({points[turnStart], instruction(direction), 0, turnStart,
                            QString::fromStdString(direction.toXmlString())});
        previousBearingPoint = i;
    }
}

void addSegmentTime(RouteProvider::Route &route, qsizetype first, qsizetype last,
                    double seconds, double fallbackSpeed)
{
    if (first < 0 || last <= first || last >= route.points.size())
        return;
    double length = 0;
    for (auto i = first; i < last; ++i) {
        const auto distance = geoCoordinate(route.points.at(i)).distanceTo(geoCoordinate(route.points.at(i + 1)));
        route.edgeTimes[i] = distance;
        length += distance;
    }
    const double secondsPerMeter = std::isfinite(seconds) && seconds > 0 && length > 0
        ? seconds / length : 1 / fallbackSpeed;
    for (auto i = first; i < last; ++i)
        route.edgeTimes[i] *= secondsPerMeter;
}

RouteProvider::Route prepareOnlineMatchedRoute(const RouteProvider::Route &matched,
                                               const RouteProvider::Route &original,
                                               const QString &profile, const QDateTime &startTime)
{
    const QList<QPointF> endpoints{matched.points.constFirst(), matched.points.constLast()};
    auto document = RouteProvider::exportMeasurement(endpoints, {profile, profile}, {matched});
    document->creator = QStringLiteral("OsmAndRouterV2");
    RouteProvider::TrackSelection selection;
    selection.document = document;
    RouteProvider::TrackApproach approach;
    approach.fromBeginning = true;
    approach.routeConnections = false;
    auto result = RouteProvider::followTrack(selection, {}, profile, approach);
    if (!result.error.isEmpty() || result.points.size() < 2)
        return result;
    result.geometry = matched.geometry;
    auto segment = document->tracks.first()->segments.first();
    QList<qsizetype> exportedIndices;
    const auto exportedPoints = gpxPoints(segment->points, &exportedIndices);
    if (exportedPoints != result.points)
        return RouteProvider::Route{};
    for (const auto index : matched.approximationIndices) {
        if (index < 0 || index >= exportedIndices.size())
            return RouteProvider::Route{};
        result.approximationIndices.append(exportedIndices.at(index));
    }
    result.gpx = document;

    // The exported point mapping is monotonic. Merge collapsed input anchors,
    // retaining elapsed time until the next distinct matched point.
    const auto &indices = result.approximationIndices;
    const bool validMapping = indices.size() == original.points.size()
        && original.edgeTimes.size() + 1 == original.points.size()
        && !indices.isEmpty() && indices.first() == 0 && indices.last() == result.points.size() - 1
        && std::is_sorted(indices.cbegin(), indices.cend());
    if (startTime.isValid() && validMapping) {
        double elapsed = 0;
        qsizetype previous = 0;
        for (qsizetype i = 1; i < indices.size(); ++i) {
            elapsed += original.edgeTimes.at(i - 1);
            if (indices.at(i) > previous) {
                addSegmentTime(result, previous, indices.at(i), elapsed, RouteProvider::profileSpeed(profile));
                previous = indices.at(i);
                elapsed = 0;
            }
        }
        if (elapsed > 0 && !result.edgeTimes.isEmpty())
            result.edgeTimes.last() += elapsed;
        result.duration = std::accumulate(result.edgeTimes.cbegin(), result.edgeTimes.cend(), 0.0);
        if (exportedIndices.size() == segment->points.size()) {
            double seconds = 0;
            segment->points[0]->timestamp = startTime;
            for (qsizetype i = 1; i < segment->points.size(); ++i) {
                for (auto index = exportedIndices.at(i - 1); index < exportedIndices.at(i); ++index)
                    seconds += result.edgeTimes.at(index);
                segment->points[i]->timestamp = startTime.addMSecs(qRound64(seconds * 1000));
            }
            qsizetype bundleIndex = 0;
            for (auto &bundle : segment->routeSegments) {
                bool okStart = false, okLength = false;
                const auto first = bundle->startTrackPointIndex.toLongLong(&okStart);
                const auto length = bundle->length.toLongLong(&okLength);
                if (okStart && okLength && first >= 0 && length >= 2
                    && first + length <= segment->points.size()) {
                    double bundleTime = 0;
                    for (qsizetype i = exportedIndices.at(first); i < exportedIndices.at(first + length - 1); ++i)
                        bundleTime += result.edgeTimes.at(i);
                    bundle->segmentTime = QString::number(bundleTime, 'f', 3);
                    for (auto &extension : segment->extensions) {
                        if (extension->name == QLatin1String("route")
                            && bundleIndex < extension->subextensions.size())
                            extension->subextensions[bundleIndex]->attributes.insert(
                                QStringLiteral("segmentTime"), bundle->segmentTime);
                    }
                }
                ++bundleIndex;
            }
        }
    }
    return result;
}

void appendTrackPart(RouteProvider::Route &route, const RouteProvider::Route &part, double speed)
{
    if (part.points.isEmpty())
        return;
    const bool shared = !route.points.isEmpty() && route.points.constLast() == part.points.constFirst();
    const qsizetype offset = route.points.size() - (shared ? 1 : 0);
    if (!route.points.isEmpty() && !shared)
        route.edgeTimes.append(geoCoordinate(route.points.constLast()).distanceTo(geoCoordinate(part.points.constFirst())) / speed);
    route.points.append(shared ? part.points.sliced(1) : part.points);
    route.edgeTimes.append(part.edgeTimes);
    for (auto step : part.steps) {
        step.pointIndex += offset;
        route.steps.append(std::move(step));
    }
    for (const auto index : part.stopIndices)
        route.stopIndices.append(index + offset);
    for (auto span : part.roads) {
        span.first += offset;
        span.last += offset;
        route.roads.append(std::move(span));
    }
    for (auto alarm : part.alarms) {
        alarm.first += offset;
        alarm.last += offset;
        route.alarms.append(alarm);
    }
    for (const auto index : part.trafficLights)
        route.trafficLights.append(index + offset);
    route.updateTerminalTunnelWarnings();
}

}

QVariantList RouteProvider::profiles()
{
    QVariantList result;
    for (const auto &profile : routingProfiles) {
        result.append(QVariantMap{
            {QStringLiteral("id"), QString::fromLatin1(profile.id)},
            {QStringLiteral("name"), QCoreApplication::translate("RouteProvider", profile.name)},
            {QStringLiteral("offlineRouter"), profile.router != nullptr}
        });
    }
    return result;
}

bool RouteProvider::supportsProfile(const QString &profile)
{
    return findProfile(profile) != nullptr || findPluginRouter(profile).has_value();
}

bool RouteProvider::usesOfflineRouter(const QString &profile)
{
    const auto definition = findProfile(profile);
    return (definition && definition->router) || findPluginRouter(profile).has_value();
}

bool RouteProvider::validatePluginRouters(const QMap<QString, QByteArray> &files)
{
    return files.isEmpty() || !readPluginRouters(files).isEmpty();
}

void RouteProvider::setPluginRouters(const QString &owner, const QMap<QString, QByteArray> &files)
{
    auto routers = readPluginRouters(files);
    const QMutexLocker lock(&pluginRoutersMutex);
    ++pluginGeneration;
    if (routers.isEmpty())
        pluginRouters.remove(owner);
    else
        pluginRouters.insert(owner, std::move(routers));
}

quint64 RouteProvider::pluginRouterGeneration()
{
    const QMutexLocker lock(&pluginRoutersMutex);
    return pluginGeneration;
}

QString RouteProvider::pluginRouterId(const QString &owner, const QString &reference)
{
    if (owner.isEmpty() || reference.isEmpty())
        return {};
    const auto id = pluginRouterPrefix + owner + u'/' + reference;
    return findPluginRouter(id) ? id : QString();
}

bool RouteProvider::supportsFastRouting(const QString &profile)
{
    const auto definition = findProfile(profile);
    if (!definition || !definition->router)
        return false;
    const QLatin1String router(definition->router);
    return router == QLatin1String("car") || router == QLatin1String("bicycle");
}

QList<RouteProvider::Parameter> RouteProvider::availableParameters(const QString &profile)
{
    const auto definition = findProfile(profile);
    const auto plugin = findPluginRouter(profile);
    if (!plugin && (!definition || (!definition->router && profile != transitProfile)))
        return {};
    const auto builder = loadRoutingProfiles(plugin);
    if (!builder)
        return {};
    const auto router = builder->routers.find(
        plugin ? plugin->nativeKey() : definition->router ? definition->router : "public_transport");
    if (router == builder->routers.end())
        return {};
    QList<Parameter> result;
    for (const auto &parameter : router->second->getParametersList(plugin ? "default" : definition->variant)) {
        Parameter option;
        option.id = QString::fromStdString(parameter.id);
        option.name = QString::fromStdString(parameter.name);
        if (parameter.type == RoutingParameterType::BOOLEAN) {
            option.group = QString::fromStdString(parameter.group);
            option.enabledByDefault = parameter.defaultBoolean;
        } else if (isDimension(parameter)) {
            option.dimensionDefault = parameter.defaultNumeric;
        } else if (parameter.type == RoutingParameterType::NUMERIC && !parameter.possibleValues.empty()) {
            option.defaultChoice = QString::fromStdString(parameter.getDefaultString());
            for (std::size_t i = 0; i < parameter.possibleValues.size(); ++i) {
                const auto value = QString::fromStdString(parameter.getNumericValueAsString(parameter.possibleValues[i]));
                auto label = i < parameter.possibleValueDescriptions.size()
                    ? QString::fromStdString(parameter.possibleValueDescriptions[i]) : value;
                if (label == QLatin1String("-"))
                    label = QCoreApplication::translate("RouteProvider", "Not selected");
                option.choices.append({value, label});
            }
        } else {
            continue;
        }
        result.append(std::move(option));
    }
    return result;
}

double RouteProvider::profileSpeed(const QString &profile)
{
    const auto definition = findProfile(profile);
    return definition ? definition->speed : 1.11;
}

void RouteProvider::Route::updateTerminalTunnelWarnings()
{
    for (auto &alarm : alarms) {
        if (alarm.type == AlarmType::Tunnel)
            alarm.terminalTunnel = !points.isEmpty() && alarm.last == points.size() - 1;
    }
}

double RouteProvider::Route::maximumSpeedAt(qsizetype edge) const
{
    const auto span = std::upper_bound(roads.cbegin(), roads.cend(), edge,
        [](qsizetype point, const RoadSpan &road) { return point < road.last; });
    return span != roads.cend() && span->first <= edge ? span->maximumSpeed : 0;
}

std::optional<RouteProvider::Road> RouteProvider::roadOnRoute(const Route &route, const QPointF &point, double radius)
{
    const auto toMapPoint = [](const QPointF &location) {
        return OsmAnd::Utilities::convertLatLonTo31({location.y(), location.x()});
    };
    const auto tap = toMapPoint(point);
    std::optional<Road> selected;
    for (const auto &span : route.roads) {
        for (auto i = span.first; i < span.last; ++i) {
            const auto start = toMapPoint(route.points.at(i));
            const auto end = toMapPoint(route.points.at(i + 1));
            const auto [x, y] = getProjectionPoint(tap.x, tap.y, start.x, start.y, end.x, end.y);
            const auto distance = OsmAnd::Utilities::measuredDist31(tap.x, tap.y, x, y);
            if (distance <= radius) {
                selected = span.road;
                selected->location = coordinate(x, y);
                radius = distance;
            }
        }
    }
    return selected;
}

std::optional<RouteProvider::Road> RouteProvider::nearbyRoad(const QList<QUrl> &maps, const QPointF &point,
                                                           const QString &profile)
{
    const QMutexLocker lock(&routingFilesMutex);
    const RoutingFiles files(maps);
    if (files.isEmpty())
        return std::nullopt;
    const auto tap = OsmAnd::Utilities::convertLatLonTo31({point.y(), point.x()});
    const auto segment = findNearbySegment(point, profile);
    // GeocodingUtilities drops roads more than 400 m from the selected point.
    if (!segment || !segment->road
        || OsmAnd::Utilities::measuredDist31(tap.x, tap.y, segment->preciseX, segment->preciseY) > 400)
        return std::nullopt;
    return Road{segment->road->id, coordinate(segment->preciseX, segment->preciseY),
                QString::fromStdString(segment->road->getName())};
}

double RouteProvider::RoadSpeed::distanceTo(const QPointF &point) const
{
    const auto position = OsmAnd::Utilities::convertLatLonTo31({point.y(), point.x()});
    auto distance = std::numeric_limits<double>::infinity();
    for (qsizetype i = 1; i < points.size(); ++i) {
        const auto first = points.at(i - 1);
        const auto last = points.at(i);
        const auto start = OsmAnd::Utilities::convertLatLonTo31({first.y(), first.x()});
        const auto end = OsmAnd::Utilities::convertLatLonTo31({last.y(), last.x()});
        const auto [x, y] = getProjectionPoint(position.x, position.y, start.x, start.y, end.x, end.y);
        distance = std::min(distance, OsmAnd::Utilities::measuredDist31(position.x, position.y, x, y));
    }
    return distance;
}

double RouteProvider::RoadSpeed::forBearing(double bearing) const
{
    // RouteDataObject.bearingVsRouteDirection() uses the start of the way.
    return !std::isfinite(bearing) || bearing < 0 || std::abs(std::remainder(bearing - forwardBearing, 360.0)) < 90
        ? forward : backward;
}

RouteProvider::RoadSpeed RouteProvider::nearbyRoadSpeed(const QList<QUrl> &maps, const QPointF &point,
                                                      const QString &profile)
{
    const QMutexLocker lock(&routingFilesMutex);
    const RoutingFiles files(maps);
    const auto segment = files.isEmpty() ? nullptr : findNearbySegment(point, profile);
    if (!segment || !segment->road)
        return {};

    auto &road = *segment->road;
    RoadSpeed result;
    const auto count = road.getPointsLength();
    result.points.reserve(count);
    for (int i = 0; i < count; ++i)
        result.points.append(coordinate(road.getPoint31XTile(i), road.getPoint31YTile(i)));
    result.forwardBearing = qRadiansToDegrees(road.directionRoute(0, true));
    result.forward = road.getMaximumSpeed(true, speedProfile(profile));
    result.backward = road.getMaximumSpeed(false, speedProfile(profile));
    return result;
}

namespace {

struct PedestrianConnector {
    QList<QPointF> path;
    double distance = 0;
    double duration = 0;
};

PedestrianConnector routePedestrianConnector(RoutingConfigurationBuilder &profiles, MAP_STR_STR &parameters,
                                              const QPointF &start, const QPointF &end,
                                              bool startIsStop, bool endIsStop, std::time_t departureTime)
{
    RoutePlannerFrontEnd planner;
    const auto context = planner.buildRoutingContext(profiles.build("pedestrian", 128, parameters));
    context->setConditionalTime(departureTime);
    context->publicTransport = true;
    context->startTransportStop = startIsStop;
    context->targetTransportStop = endIsStop;
    const auto from = OsmAnd::Utilities::convertLatLonTo31({start.y(), start.x()});
    const auto to = OsmAnd::Utilities::convertLatLonTo31({end.y(), end.x()});
    std::vector<int> viaX, viaY;
    const auto segments = planner.searchRoute(context, from.x, from.y, to.x, to.y, viaX, viaY);

    PedestrianConnector route;
    for (const auto &segment : segments) {
        route.distance += segment->distance;
        route.duration += segment->routingTime;
        const int first = segment->getStartPointIndex();
        const int last = segment->getEndPointIndex();
        const int direction = last >= first ? 1 : -1;
        for (int i = first; i != last + direction; i += direction) {
            const auto point = coordinate(segment->object->getPoint31XTile(i), segment->object->getPoint31YTile(i));
            if (route.path.isEmpty() || route.path.constLast() != point)
                route.path.append(point);
        }
    }
    return route;
}

void routeTransitWalks(QList<RouteProvider::TransitItinerary> &itineraries, RoutingConfigurationBuilder &profiles,
                       const RouteProvider::Options &options)
{
    const auto pedestrian = profiles.routers.find("pedestrian");
    if (pedestrian == profiles.routers.end())
        return;
    auto parameters = routingParameters(*pedestrian->second, "default", options);
    const auto departureTime = conditionalRoutingTime(options);
    struct CachedWalk {
        QPointF start;
        QPointF end;
        PedestrianConnector route;
    };
    QList<CachedWalk> cache;
    for (qsizetype alternative = 0; alternative < itineraries.size(); ++alternative) {
        auto &itinerary = itineraries[alternative];
        for (qsizetype index = 0; index < itinerary.legs.size(); ++index) {
            auto &leg = itinerary.legs[index];
            if (!leg.walking())
                continue;
            const bool startIsStop = index > 0;
            const bool endIsStop = index + 1 < itinerary.legs.size();
            if (startIsStop && endIsStop && leg.distance <= 50)
                continue;
            auto cached = std::find_if(cache.cbegin(), cache.cend(), [&leg](const CachedWalk &walk) {
                return walk.start == leg.start && walk.end == leg.end;
            });
            if (cached == cache.cend()) {
                if (alternative >= 4)
                    continue;
                cache.append({leg.start, leg.end, routePedestrianConnector(profiles, parameters, leg.start, leg.end,
                                                                            startIsStop, endIsStop, departureTime)});
                cached = std::prev(cache.cend());
            }
            if (cached->route.path.size() < 2)
                continue;
            itinerary.walkingDistance += cached->route.distance - leg.distance;
            if (cached->route.duration > 0) {
                itinerary.duration += cached->route.duration - leg.duration;
                leg.duration = cached->route.duration;
            }
            leg.distance = cached->route.distance;
            leg.paths = {cached->route.path};
            leg.estimated = false;
        }
    }
}

RouteProvider::Route calculateTransit(const QList<QUrl> &maps, const QPointF &start, const QPointF &end,
                                      const RouteProvider::Options &options,
                                      const RouteProvider::Options &walkingOptions)
{
    RouteProvider::Route route;
    const auto fail = [&route](const char *message) {
        route.error = QCoreApplication::translate("RouteProvider", message);
        return route;
    };

    const QMutexLocker lock(&routingFilesMutex);
    const RoutingFiles files(maps);
    if (files.isEmpty())
        return fail("Open an offline map with public transport data.");
    const auto profiles = loadRoutingProfiles();
    if (!profiles || !profiles->routers.count("public_transport"))
        return fail("Could not load the public transport routing profile.");

    const auto router = profiles->routers.at("public_transport");
    const auto parameters = routingParameters(*router, "default", options);
    auto config = std::make_shared<TransportRoutingConfiguration>(router, parameters);
    auto context = std::make_unique<TransportRoutingContext>(config);
    context->startLon = start.x();
    context->startLat = start.y();
    context->endLon = end.x();
    context->endLat = end.y();
    const auto origin = OsmAnd::Utilities::convertLatLonTo31({start.y(), start.x()});
    const auto destination = OsmAnd::Utilities::convertLatLonTo31({end.y(), end.x()});
    context->startX = origin.x;
    context->startY = origin.y;
    context->targetX = destination.x;
    context->targetY = destination.y;
    context->calculationProgress = std::make_shared<RouteCalculationProgress>();

    std::vector<std::shared_ptr<TransportRouteResult>> results;
    TransportRoutePlanner().buildTransportRoute(context, results);
    for (const auto &result : results) {
        if (result->segments.empty())
            continue;
        RouteProvider::TransitItinerary itinerary;
        itinerary.duration = result->getTravelTime() + result->getWalkTime();
        itinerary.walkingDistance = result->getWalkDist();
        itinerary.transfers = result->getChanges();
        auto previous = start;
        std::shared_ptr<TransportRouteResultSegment> previousSegment;
        for (const auto &segment : result->segments) {
            const auto &boarding = segment->getStart();
            const auto &alighting = segment->getEnd();
            const QPointF from(boarding.lon, boarding.lat);
            const QPointF to(alighting.lon, alighting.lat);
            const auto fromName = QString::fromStdString(boarding.name);
            const auto toName = QString::fromStdString(alighting.name);
            if (previous != from) {
                itinerary.legs.append({previous, from, {}, fromName, {}, {}, 0, segment->walkDist,
                                       segment->walkTime, {{previous, from}}, true, {}, {}});
            }
            RouteProvider::TransitLeg leg{
                from, to, fromName, toName, QString::fromStdString(segment->route->type),
                QString::fromStdString(segment->route->ref), segment->end - segment->start,
                segment->getTravelDist(), segment->travelTime, {}, false,
                QString::fromStdString(segment->route->color), {}
            };
            if (leg.type.isEmpty())
                leg.type = QStringLiteral("transit");
            leg.interval = QString::fromStdString(segment->route->getInterval());
            if (previousSegment && !config->useSchedule)
                leg.transferTime = result->getChangeTime(previousSegment, segment);
            for (int i = segment->start; i <= segment->end; ++i) {
                const auto &stop = segment->route->forwardStops.at(i);
                leg.stopLocations.append({stop->lon, stop->lat});
                leg.stopNames.append(QString::fromStdString(stop->name));
            }
            std::vector<std::shared_ptr<Way>> ways;
            segment->getGeometry(ways);
            for (const auto &way : ways) {
                if (way->id == STOPS_WAY_ID)
                    leg.estimated = true;
                QList<QPointF> path;
                for (const auto &node : way->nodes)
                    path.append({node.lon, node.lat});
                if (path.size() > 1)
                    leg.paths.append(std::move(path));
            }
            if (leg.paths.isEmpty()) {
                leg.paths.append({from, to});
                leg.estimated = true;
            }
            itinerary.legs.append(std::move(leg));
            previous = to;
            previousSegment = segment;
        }
        if (previous != end) {
            itinerary.legs.append({previous, end, {}, {}, {}, {}, 0, result->finishWalkDist,
                                   result->finishWalkDist / result->getWalkSpeed(), {{previous, end}}, true, {}, {}});
        }
        route.transit.append(std::move(itinerary));
    }

    if (route.transit.isEmpty())
        return fail("No public transport route was found in the opened maps.");
    routeTransitWalks(route.transit, *profiles, walkingOptions);
    return route;
}

}

static RouteProvider::Route calculateRoadRoute(const QList<QUrl> &maps, const QPointF &start,
                                               const QPointF &end, const QString &profile,
                                               const QList<QPointF> &stops,
                                               const RouteProvider::Options &options,
                                               RouteProvider::RouteGeometry *geometry = nullptr,
                                               const std::shared_ptr<RouteProvider::ApproximationProgress> &progress = {})
{
    RouteProvider::Route route;
    const auto fail = [](const char *message) {
        RouteProvider::Route failed;
        failed.error = QCoreApplication::translate("RouteProvider", message);
        return failed;
    };

    // The JNI planner also opens routing maps through the legacy process-wide registry.
    const QMutexLocker lock(&routingFilesMutex);
    if (progress && progress->cancelled.load())
        return fail("Route calculation cancelled.");
    const RoutingFiles files(maps);
    if (files.isEmpty())
        return fail("Open an offline map with routing data.");

    const auto definition = findProfile(profile);
    const auto plugin = findPluginRouter(profile);
    if (!plugin && (!definition || !definition->router))
        return fail("The selected routing profile is unavailable.");
    const auto builder = loadRoutingProfiles(plugin);
    if (!builder)
        return fail("Could not load offline routing profiles.");
    const auto routerKey = plugin ? plugin->nativeKey() : std::string(definition->router);
    const auto router = builder->routers.find(routerKey);
    if (router == builder->routers.end())
        return fail("The selected routing profile is unavailable.");

    for (const auto &road : options.avoidedRoads) {
        const auto point = OsmAnd::Utilities::convertLatLonTo31({road.location.y(), road.location.x()});
        builder->addImpassableRoad(road.id, point.x, point.y);
    }

    auto parameters = routingParameters(*router->second, plugin ? "default" : definition->variant, options);
    const auto departureTime = conditionalRoutingTime(options);
    constexpr int memoryLimitMb = 128;
    using Method = RouteProvider::CalculationMethod;
    const bool supportsFastRouting = RouteProvider::supportsFastRouting(profile);
    const bool fastOnly = supportsFastRouting && options.calculationMethod == Method::FastOnly;
    // The HH graph cannot exclude IDs from addImpassableRoad. Use A* for explicit road avoids.
    const bool tryFastRouting = supportsFastRouting && options.calculationMethod != Method::StandardOnly
        && options.avoidedRoads.isEmpty() && files.hasFastRouting(routerKey);
    if (fastOnly && !options.avoidedRoads.isEmpty())
        return fail("Fast routing cannot exclude individual roads. Choose Automatic or Standard only.");
    if (fastOnly && !tryFastRouting)
        return fail("The opened maps do not contain fast routing data for this profile.");

    std::unique_ptr<HHRoutingConfig> fastConfig;
    RoutePlannerFrontEnd planner;
    if (tryFastRouting) {
        planner.CALCULATE_MISSING_MAPS = false;
        planner.USE_ONLY_HH_ROUTING = fastOnly;
        fastConfig.reset(planner.setDefaultRoutingConfig());
    }
    auto targets = stops;
    targets.append(end);
    auto track = std::make_shared<Gpx::Track>();
    NativeSegments contiguous;
    std::optional<qsizetype> tunnel;
    QSet<RouteProvider::AlarmType> pointAlarms;
    qsizetype lastAlarmPoint = -1;
    auto from = OsmAnd::Utilities::convertLatLonTo31({start.y(), start.x()});
    for (qsizetype leg = 0; leg < targets.size(); ++leg) {
        const auto target = targets.at(leg);
        const auto to = OsmAnd::Utilities::convertLatLonTo31({target.y(), target.x()});
        if (from != to || route.points.isEmpty()) {
            const auto context = planner.buildRoutingContext(builder->build(routerKey, memoryLimitMb, parameters));
            if (progress)
                context->progress = std::make_shared<TrackApproximationProgress>(progress);
            context->setConditionalTime(departureTime);
            std::vector<int> viaX, viaY;
            const auto segments = planner.searchRoute(context, from.x, from.y, to.x, to.y, viaX, viaY);
            if (progress && progress->cancelled.load())
                return fail("Route calculation cancelled.");
            if (segments.empty()) {
                if (fastOnly)
                    return fail("No fast route found. Check offline map coverage or choose Automatic.");
                return stops.isEmpty() ? fail("No route found. Check that offline maps cover both endpoints.")
                                       : fail("No route found through all stops. Check offline map coverage.");
            }

            for (auto segmentIt = segments.cbegin(); segmentIt != segments.cend(); ++segmentIt) {
                const auto &segment = *segmentIt;
                if (geometry)
                    geometry->segments.push_back(segment);
                if (!contiguous.empty() && !segment->continuesBeyondRouteSegment(contiguous.back())) {
                    if (!geometry)
                        track->segments.append(exportSegment(contiguous));
                    contiguous.clear();
                }
                contiguous.push_back(segment);
                const auto location = coordinate(segment->getStartPointX(), segment->getStartPointY());
                const auto startPoint = !route.points.isEmpty() && route.points.constLast() == location
                    ? route.points.size() - 1 : route.points.size();
                const auto step = segment->turnType ? instruction(*segment->turnType) : QString();
                if (!step.isEmpty()) {
                    auto exitSegment = segmentIt;
                    if (segment->turnType->isRoundAbout()) {
                        while (std::next(exitSegment) != segments.cend()
                               && (*exitSegment)->object->roundabout())
                            ++exitSegment;
                    }
                    route.steps.append({location, step, segment->distance, startPoint,
                                        QString::fromStdString(segment->turnType->toXmlString()),
                                        segment->turnType->isSkipToSpeak(),
                                        laneDirections(segment->turnType->getLanes()),
                                        QString::fromStdString((*exitSegment)->object->getName()),
                                        QString::fromStdString((*exitSegment)->getRef("", false)),
                                         segment->hasExitInfo() ? QString::fromStdString(segment->object->getExitRef())
                                                                : QString(),
                                         segment->turnType->getTurnAngle()});
                } else if (!route.steps.isEmpty()) {
                    route.steps.last().distance += segment->distance;
                }
                route.distance += segment->distance;
                const int first = segment->getStartPointIndex();
                const int last = segment->getEndPointIndex();
                const int direction = last >= first ? 1 : -1;
                const bool inTunnel = segment->object->tunnel();
                if (!inTunnel || (tunnel && route.alarms.at(*tunnel).last != startPoint))
                    tunnel.reset();
                if (inTunnel && !tunnel) {
                    tunnel = route.alarms.size();
                    route.alarms.append({RouteProvider::AlarmType::Tunnel, startPoint, startPoint});
                }
                for (int i = first; i != last + direction; i += direction) {
                    const auto point = coordinate(segment->object->getPoint31XTile(i), segment->object->getPoint31YTile(i));
                    if (route.points.isEmpty() || route.points.constLast() != point)
                        route.points.append(point);
                    const auto pointIndex = route.points.size() - 1;
                    if (segment->object->hasTrafficLightAt(i)
                        && (route.trafficLights.isEmpty() || route.trafficLights.constLast() != pointIndex))
                        route.trafficLights.append(pointIndex);
                    if (pointIndex != lastAlarmPoint) {
                        lastAlarmPoint = pointIndex;
                        pointAlarms.clear();
                    }
                    for (const auto type : segment->object->getPointTypes(i)) {
                        const auto &rule = segment->object->region->quickGetEncodingRule(type);
                        const auto alarm = RouteProvider::pointAlarm(rule.getTag(), rule.getValue());
                        if (!alarm || !segment->object->isDirectionApplicable(direction > 0, i,
                                          *alarm == RouteProvider::AlarmType::Stop ? first : -1, last))
                            continue;
                        if (!pointAlarms.contains(*alarm)) {
                            pointAlarms.insert(*alarm);
                            route.alarms.append({*alarm, pointIndex, pointIndex});
                        }
                    }
                }
                if (tunnel) {
                    auto &alarm = route.alarms[*tunnel];
                    alarm.last = route.points.size() - 1;
                    alarm.length += segment->distance;
                }
                route.edgeTimes.resize(route.points.size() - 1);
                const auto speed = RouteProvider::profileSpeed(profile);
                if (startPoint > 0 && startPoint < route.points.size()
                    && route.edgeTimes.at(startPoint - 1) == 0) {
                    addSegmentTime(route, startPoint - 1, startPoint, 0, speed);
                }
                addSegmentTime(route, startPoint, route.points.size() - 1, segment->segmentTime, speed);
                if (startPoint + 1 < route.points.size()) {
                    route.roads.append({{segment->object->id, location,
                                         QString::fromStdString(segment->object->getName())},
                                        startPoint, route.points.size() - 1,
                                        segment->object->getMaximumSpeed(last > first, speedProfile(profile)),
                                        QString::fromStdString(segment->getRef("", false))});
                }
            }
        }
        if (leg < stops.size())
            route.stopIndices.append(route.points.size() - 1);
        from = to;
    }

    if (tunnel)
        route.alarms[*tunnel].terminalTunnel = true;
    if (route.points.size() < 2)
        return fail("No route found. Check that offline maps cover both endpoints.");
    for (const auto seconds : route.edgeTimes)
        route.duration += seconds;
    for (auto &step : route.steps)
        step.pointIndex = std::min(step.pointIndex, route.points.size() - 1);
    if (geometry)
        return route;
    track->segments.append(exportSegment(contiguous));
    route.gpx = std::make_shared<Gpx>();
    route.gpx->creator = QStringLiteral("OsmAndRouterV2");
    route.gpx->tracks.append(track);
    for (qsizetype i = 0; i < targets.size(); ++i) {
        const auto target = targets.at(i);
        auto waypoint = std::make_shared<Gpx::WptPt>();
        waypoint->position = {target.y(), target.x()};
        waypoint->name = i + 1 == targets.size() ? QCoreApplication::translate("RouteProvider", "Destination")
            : QCoreApplication::translate("RouteProvider", "Stop %1").arg(i + 1);
        waypoint->description = waypoint->name;
        route.gpx->points.append(waypoint);
    }
    return route;
}

static RouteProvider::Route calculateStraightRoute(const QPointF &start, const QPointF &end,
                                                    const QList<QPointF> &stops,
                                                    double speed = RouteProvider::profileSpeed(RouteProvider::aircraftProfile))
{
    using namespace RouteProvider;
    const auto fail = [](const char *message) {
        Route result;
        result.error = QCoreApplication::translate("RouteProvider", message);
        return result;
    };
    auto targets = stops;
    targets.append(end);
    auto origin = geoCoordinate(start);
    if (!origin.isValid() || std::any_of(targets.cbegin(), targets.cend(), [](const auto &point) {
            return !geoCoordinate(point).isValid();
        }))
        return fail(QT_TRANSLATE_NOOP("RouteProvider", "The route contains an invalid location."));

    // RouteProvider.findStraightRoute bisects great-circle legs until each section is under 50 km.
    constexpr double maximumSection = 50000;
    Route route;
    route.points.append(start);
    for (qsizetype i = 0; i < targets.size(); ++i) {
        const auto target = targets.at(i);
        const auto destination = geoCoordinate(target);
        const double distance = origin.distanceTo(destination);
        if (distance > 0) {
            route.steps.append({route.points.constLast(),
                                QCoreApplication::translate("RouteProvider", "Go ahead"),
                                distance, route.points.size() - 1, QStringLiteral("C"), false, {}});
            int sections = 1;
            while (distance / sections >= maximumSection)
                sections *= 2;
            const double bearing = origin.azimuthTo(destination);
            for (int section = 1; section < sections; ++section) {
                const auto point = origin.atDistanceAndAzimuth(distance * section / sections, bearing);
                route.points.append({point.longitude(), point.latitude()});
            }
            route.points.append(target);
            for (int section = 0; section < sections; ++section)
                route.edgeTimes.append(distance / sections / speed);
            route.distance += distance;
        }
        if (i < stops.size())
            route.stopIndices.append(route.points.size() - 1);
        origin = destination;
    }
    if (route.points.size() < 2)
        return fail(QT_TRANSLATE_NOOP("RouteProvider", "Choose two different route locations."));

    route.duration = route.distance / speed;
    route.gpx = std::make_shared<Gpx>();
    route.gpx->creator = QStringLiteral("OsmAndRouterV2");
    auto track = std::make_shared<Gpx::Track>();
    auto segment = std::make_shared<Gpx::TrkSegment>();
    for (const auto &point : route.points) {
        auto trackPoint = std::make_shared<Gpx::WptPt>();
        trackPoint->position = {point.y(), point.x()};
        segment->points.append(trackPoint);
    }
    track->segments.append(segment);
    route.gpx->tracks.append(track);
    for (qsizetype i = 0; i < targets.size(); ++i) {
        const auto target = targets.at(i);
        auto waypoint = std::make_shared<Gpx::WptPt>();
        waypoint->position = {target.y(), target.x()};
        waypoint->name = i < stops.size() ? QCoreApplication::translate("RouteProvider", "Stop %1").arg(i + 1)
                                         : QCoreApplication::translate("RouteProvider", "Destination");
        waypoint->description = waypoint->name;
        route.gpx->points.append(waypoint);
    }
    return route;
}

QStringList RouteProvider::laneInstructions(const Lane &lane)
{
    QStringList instructions;
    for (const auto &code : lane.turns) {
        auto turn = TurnType::fromString(code.toStdString(), false);
        const auto text = instruction(turn);
        if (!text.isEmpty() && !instructions.contains(text))
            instructions.append(text);
    }
    return instructions;
}

RouteProvider::Route RouteProvider::calculate(const QList<QUrl> &maps, const QPointF &start,
                                              const QPointF &end, const QString &profile,
                                              const QList<QPointF> &stops, const Options &options,
                                              const Options &walkingOptions)
{
    if (profile == aircraftProfile)
        return calculateStraightRoute(start, end, stops);
    if (profile != transitProfile && options.onlineRouting) {
        auto route = onlineRoute(start, end, stops, options, maps, profile);
        if (!route.error.isEmpty() && options.onlineProvider == QLatin1String("gpx") && options.onlineGpxFallback)
            return calculateRoadRoute(maps, start, end, profile, stops, options);
        return route;
    }
    if (profile != transitProfile)
        return calculateRoadRoute(maps, start, end, profile, stops, options);
    if (stops.isEmpty())
        return calculateTransit(maps, start, end, options, walkingOptions);
    Route route;
    route.error = QCoreApplication::translate("RouteProvider",
                                            "Public transport does not support intermediate destinations.");
    return route;
}

RouteProvider::Route RouteProvider::snapMeasurementLeg(const QList<QUrl> &maps, const QPointF &start,
                                                       const QPointF &end, const QString &profile,
                                                       const Options &options,
                                                       const std::shared_ptr<ApproximationProgress> &progress)
{
    const auto geometry = std::make_shared<RouteGeometry>();
    auto route = calculateRoadRoute(maps, start, end, profile, {}, options, geometry.get(), progress);
    if (route.error.isEmpty())
        route.geometry = geometry;
    return route;
}

RouteProvider::Route RouteProvider::approximateTrack(const QList<QUrl> &maps, const QList<QPointF> &points,
                                                     const QString &profile, double distance,
                                                     const Options &options,
                                                     const std::shared_ptr<ApproximationProgress> &progress)
{
    Route result;
    const auto fail = [&result](const char *message) {
        result.error = QCoreApplication::translate("RouteProvider", message);
        return result;
    };
    if (points.size() < 2)
        return fail("At least two track points are required.");
    if (!std::isfinite(distance) || distance < 0 || distance > 1000)
        return fail("Invalid approximation distance.");
    const QMutexLocker lock(&routingFilesMutex);
    if (progress && progress->cancelled.load())
        return fail("Track approximation cancelled.");
    const RoutingFiles files(maps);
    if (files.isEmpty())
        return fail("Open an offline map with routing data.");
    const auto definition = findProfile(profile);
    const auto plugin = findPluginRouter(profile);
    if (!plugin && (!definition || !definition->router))
        return fail("The selected routing profile is unavailable.");
    const auto builder = loadRoutingProfiles(plugin);
    if (!builder)
        return fail("Could not load offline routing profiles.");
    const auto routerKey = plugin ? plugin->nativeKey() : std::string(definition->router);
    const auto router = builder->routers.find(routerKey);
    if (router == builder->routers.end())
        return fail("The selected routing profile is unavailable.");
    for (const auto &road : options.avoidedRoads) {
        const auto point = OsmAnd::Utilities::convertLatLonTo31({road.location.y(), road.location.x()});
        builder->addImpassableRoad(road.id, point.x, point.y);
    }
    auto parameters = routingParameters(*router->second, plugin ? "default" : definition->variant, options);
    RoutePlannerFrontEnd planner;
    planner.CALCULATE_MISSING_MAPS = false;
    auto config = builder->build(routerKey, 128, parameters);
    config->minPointApproximation = float(distance);
    auto context = planner.buildRoutingContext(config);
    if (progress)
        context->progress = std::make_shared<TrackApproximationProgress>(progress);
    context->setConditionalTime(conditionalRoutingTime(options));
    auto approximation = std::make_shared<GpxRouteApproximation>(context.get());
    std::vector<std::pair<double, double>> locations;
    locations.reserve(points.size());
    for (const auto &point : points)
        locations.emplace_back(point.y(), point.x());
    try {
        auto gpxPoints = planner.generateGpxPoints(approximation, locations);
        planner.searchGpxRoute(approximation, gpxPoints);
    } catch (const std::exception &) {
        return fail("Could not match this track to roads.");
    }
    if (progress && progress->cancelled.load())
        return fail("Track approximation cancelled.");
    if (approximation->fullRoute.empty()) {
        result.approximationUnmatched = true;
        return fail("No matching roads found. Check offline map coverage.");
    }
    auto geometry = std::make_shared<RouteGeometry>();
    geometry->segments = approximation->fullRoute;
    bool hasRoad = false;
    for (const auto &segment : geometry->segments) {
        if (!segment || !segment->object)
            return fail("Could not match this track to roads.");
        hasRoad |= segment->object->getHighway() != "unmatched";
        const int first = segment->getStartPointIndex();
        const int last = segment->getEndPointIndex();
        const int step = last >= first ? 1 : -1;
        for (int i = first; i != last + step; i += step) {
            const auto point = coordinate(segment->object->getPoint31XTile(i), segment->object->getPoint31YTile(i));
            if (result.points.isEmpty() || result.points.last() != point)
                result.points.append(point);
        }
        result.distance += segment->distance;
    }
    if (!hasRoad || result.points.size() < 2) {
        result.approximationUnmatched = true;
        return fail("No matching roads found. Check offline map coverage.");
    }

    // Native finalPoints identify the original input index at the beginning of
    // each run of route segments. Count exactly as exportMeasurement does,
    // including the straight connector inserted at a discontinuity.
    QHash<const RouteSegmentResult *, qsizetype> starts;
    qsizetype count = 0;
    std::shared_ptr<RouteSegmentResult> previous;
    for (const auto &segment : geometry->segments) {
        if (previous && !segment->continuesBeyondRouteSegment(previous))
            ++count;
        starts.insert(segment.get(), previous ? count - 1 : 0);
        count += std::abs(segment->getEndPointIndex() - segment->getStartPointIndex())
            + (previous ? 0 : 1);
        previous = segment;
    }
    QList<QPair<qsizetype, qsizetype>> anchors;
    anchors.append({0, 0});
    for (const auto &point : approximation->finalPoints) {
        if (!point || point->ind < 0 || point->ind >= points.size() || point->routeToTarget.empty())
            continue;
        const auto start = starts.constFind(point->routeToTarget.front().get());
        if (start == starts.cend() || point->ind <= anchors.last().first || *start < anchors.last().second)
            continue;
        anchors.append({point->ind, *start});
    }
    const qsizetype lastIndex = count - 1;
    if (anchors.last().first == points.size() - 1)
        anchors.last().second = lastIndex;
    else
        anchors.append({points.size() - 1, lastIndex});
    result.approximationIndices.reserve(points.size());
    qsizetype anchor = 0;
    for (qsizetype i = 0; i < points.size(); ++i) {
        while (anchor + 1 < anchors.size() - 1 && i > anchors.at(anchor + 1).first)
            ++anchor;
        const auto &a = anchors.at(anchor);
        const auto &b = anchors.at(anchor + 1);
        result.approximationIndices.append(a.second + (i - a.first) * (b.second - a.second) / (b.first - a.first));
    }
    result.geometry = std::move(geometry);
    return result;
}

std::shared_ptr<Gpx> RouteProvider::exportMeasurement(const QList<QPointF> &points,
                                                       const QList<QString> &profiles,
                                                       const QList<Route> &legs,
                                                       const QDateTime &approximationStart)
{
    auto document = std::make_shared<Gpx>();
    if (points.size() < 2)
        return document;

    NativeSegments segments;
    // The route bundle indices overlap adjacent roads, except at control points.
    std::vector<int> routePoints;
    int pointCount = 0;
    const auto straight = [](const QPointF &start, const QPointF &end) {
        return RoutePlannerFrontEnd::generateStraightLineSegment(profileSpeed({}),
            {{start.y(), start.x()}, {end.y(), end.x()}});
    };
    for (qsizetype i = 0; i < legs.size(); ++i) {
        routePoints.push_back(pointCount);
        const auto &leg = legs.at(i);
        if (!leg.geometry || leg.geometry->segments.empty()) {
            segments.push_back(straight(points.at(i), points.at(i + 1)));
            pointCount += 2;
            continue;
        }
        bool first = true;
        for (const auto &segment : leg.geometry->segments) {
            if (!first && !segment->continuesBeyondRouteSegment(segments.back())) {
                const auto end = segments.back()->getEndPoint();
                const auto start = segment->getStartPoint();
                segments.push_back(straight({end.lon, end.lat}, {start.lon, start.lat}));
                ++pointCount;
            }
            segments.push_back(segment);
            pointCount += std::abs(segment->getEndPointIndex() - segment->getStartPointIndex()) + (first ? 1 : 0);
            first = false;
        }
    }
    routePoints.push_back(pointCount - 1);

    const auto exported = exportSegment(segments, routePoints);
    if (approximationStart.isValid() && approximationStart.toMSecsSinceEpoch() > 0
        && !exported->points.isEmpty()) {
        if (legs.size() == 1 && legs.first().geometry && !legs.first().geometry->segments.empty())
            addApproximationTimes(*exported, legs.first().geometry->segments, approximationStart);
        else
            exported->points.first()->timestamp = approximationStart;
    }
    auto track = std::make_shared<Gpx::Track>();
    track->segments.append(exported);
    document->tracks.append(track);
    auto route = std::make_shared<Gpx::Route>();
    for (qsizetype i = 0; i < points.size(); ++i) {
        auto point = std::make_shared<Gpx::WptPt>();
        point->position = {points.at(i).y(), points.at(i).x()};
        setPointExtension(*point, QStringLiteral("trkpt_idx"), QString::number(routePoints.at(i)));
        if (!profiles.at(i).isEmpty())
            setPointExtension(*point, QStringLiteral("profile"), profiles.at(i));
        route->points.append(point);
    }
    document->routes.append(route);
    return document;
}

namespace {
struct ExtractedTrack {
    QList<OsmAnd::Ref<Gpx::TrkSegment>> segments;
    QList<QPointF> routePoints;
    bool reverseSaved = false;
    bool routeMode = false;
    bool valid = false;
};

ExtractedTrack extractTrack(const RouteProvider::TrackSelection &selection)
{
    ExtractedTrack result;
    if (!selection.document || selection.segment < -1 || selection.route < -1
        || (selection.segment >= 0 && selection.route >= 0))
        return result;
    const auto &document = *selection.document;
    int index = 0;
    for (const auto &track : document.tracks) {
        if (!track)
            return result;
        for (const auto &segment : track->segments) {
            if (!segment)
                return result;
            if (selection.segment < 0 || index == selection.segment)
                result.segments.append(segment);
            ++index;
        }
    }
    if (selection.segment >= 0 && result.segments.isEmpty())
        return result;
    const bool saved = document.creator == QStringLiteral("OsmAndRouterV2")
        && std::any_of(result.segments.cbegin(), result.segments.cend(),
                       [](const auto &segment) { return !segment->routeSegments.isEmpty(); });
    result.reverseSaved = selection.reverse && selection.recalculateReverseRoute && saved && selection.route < 0;
    if (result.reverseSaved) {
        if (selection.segment >= 0) {
            if (selection.segment < document.routes.size() && document.routes.at(selection.segment))
                result.routePoints = gpxPoints(document.routes.at(selection.segment)->points);
        } else {
            for (const auto &entry : document.routes) {
                if (!entry)
                    return result;
                result.routePoints.append(gpxPoints(entry->points));
            }
        }
    } else if (selection.route >= 0) {
        if (selection.route >= document.routes.size() || !document.routes.at(selection.route))
            return result;
        result.routePoints = gpxPoints(document.routes.at(selection.route)->points);
        result.routeMode = true;
    } else if (selection.segment < 0 && std::none_of(result.segments.cbegin(), result.segments.cend(),
                   [](const auto &segment) { return !segment->points.isEmpty(); })) {
        for (const auto &entry : document.routes) {
            if (!entry)
                return result;
            result.routePoints.append(gpxPoints(entry->points));
        }
        result.routeMode = !result.routePoints.isEmpty();
    }
    if (result.reverseSaved || result.routeMode) {
        if (selection.reverse)
            std::reverse(result.routePoints.begin(), result.routePoints.end());
        result.routePoints.erase(std::unique(result.routePoints.begin(), result.routePoints.end()), result.routePoints.end());
        result.valid = result.routePoints.size() >= 2;
    } else {
        qsizetype count = 0;
        for (const auto &segment : result.segments)
            count += gpxPoints(segment->points).size();
        result.valid = count >= 2;
    }
    return result;
}
}

bool RouteProvider::hasNavigableTrackSelection(const TrackSelection &selection)
{
    return extractTrack(selection).valid;
}

RouteProvider::Route RouteProvider::followTrack(const TrackSelection &selection, const QList<QUrl> &maps,
                                                const QString &profile, const TrackApproach &approach,
                                                const Options &options)
{
    Route route;
    const auto noPath = [] {
        Route result;
        result.error = QCoreApplication::translate("RouteProvider", "The GPX selection has no navigable path.");
        return result;
    };
    auto extracted = extractTrack(selection);
    if (!extracted.valid)
        return noPath();

    const auto location = approach.position.coordinate();
    const auto start = approach.position.isValid()
        ? std::optional(QPointF(location.longitude(), location.latitude())) : std::nullopt;
    const bool wholeTrack = approach.fromBeginning && approach.previousDistanceToFinish < 0;
    const bool routeConnections = approach.routeConnections && usesOfflineRouter(profile);
    const auto startIndex = [&](const QList<QPointF> &points, bool waypoints = false) {
        return wholeTrack ? qsizetype(0)
            : TrackStartPointFinder::find(points, approach.position, approach.previousDistanceToFinish, waypoints);
    };

    const auto &document = *selection.document;
    auto segments = std::move(extracted.segments);
    auto routePoints = std::move(extracted.routePoints);
    if (extracted.reverseSaved) {
        const auto origin = routePoints.takeFirst();
        const auto destination = routePoints.takeLast();
        // Saved route points are recalculated offline, independently of the
        // online routing service selected for ordinary navigation.
        auto recalculated = profile == aircraftProfile || profile == transitProfile
            ? calculate(maps, origin, destination, profile, routePoints, options)
            : calculateRoadRoute(maps, origin, destination, profile, routePoints, options);
        recalculated.stopIndices.clear();
        if (!recalculated.error.isEmpty())
            return recalculated;
        if (recalculated.points.size() < 2)
            return noPath();
        auto skip = startIndex(recalculated.points);
        if (routeConnections && skip > 0) {
            const auto nearest = geoCoordinate(recalculated.points.at(skip));
            for (auto next = skip + 1; next < recalculated.points.size(); ++next) {
                if (nearest.distanceTo(geoCoordinate(recalculated.points.at(next))) >= 300) {
                    skip = next;
                    break;
                }
            }
        }
        if (skip == recalculated.points.size() - 1 && start == recalculated.points.last())
            --skip;
        if (skip > 0) {
            recalculated.points.remove(0, skip);
            recalculated.edgeTimes.remove(0, std::min(skip, recalculated.edgeTimes.size()));
            recalculated.steps.removeIf([skip](const auto &step) { return step.pointIndex < skip; });
            for (auto &step : recalculated.steps)
                step.pointIndex -= skip;
            recalculated.roads.removeIf([skip](const auto &road) { return road.last < skip; });
            for (auto &road : recalculated.roads) {
                road.first = std::max(qsizetype(0), road.first - skip);
                road.last -= skip;
            }
            recalculated.alarms.removeIf([skip](const auto &alarm) { return alarm.last < skip; });
            for (auto &alarm : recalculated.alarms) {
                alarm.first = std::max(qsizetype(0), alarm.first - skip);
                alarm.last -= skip;
            }
            recalculated.trafficLights.removeIf([skip](const auto index) { return index < skip; });
            for (auto &index : recalculated.trafficLights)
                index -= skip;
        }
        Route joined;
        const auto speed = profileSpeed(profile);
        const auto gap = start ? geoCoordinate(*start).distanceTo(geoCoordinate(recalculated.points.constFirst())) : 0;
        if (start && routeConnections && gap > 60) {
            const auto connector = calculateRoadRoute(maps, *start, recalculated.points.constFirst(), profile, {}, options);
            if (connector.error.isEmpty()) {
                appendTrackPart(joined, connector, speed);
            } else {
                joined.warning = QCoreApplication::translate("RouteProvider",
                    "Could not calculate one or more offline track connections; straight lines are used.");
            }
        }
        if (start && joined.points.isEmpty() && gap > 15
            && !(wholeTrack && !routeConnections)) {
            joined.points.append(*start);
        }
        appendTrackPart(joined, recalculated, speed);
        for (qsizetype i = 1; i < joined.points.size(); ++i)
            joined.distance += geoCoordinate(joined.points.at(i - 1)).distanceTo(geoCoordinate(joined.points.at(i)));
        for (const auto seconds : joined.edgeTimes)
            joined.duration += seconds;
        return joined;
    }
    if (extracted.routeMode) {
        // Android's findClosestIntermediate honors passWholeRoute on recalculation too.
        auto first = approach.fromBeginning ? qsizetype(0) : startIndex(routePoints, true);
        if (first == routePoints.size() - 1) {
            if (start && *start != routePoints.constLast())
                return selection.connectRoutePointsStraight
                    ? calculateStraightRoute(*start, routePoints.constLast(), {}, profileSpeed(profile))
                    : calculate(maps, *start, routePoints.constLast(), profile, {}, options);
            --first;
        }
        routePoints.remove(0, first);
        auto destination = routePoints.takeLast();
        auto origin = routePoints.takeFirst();
        if (start && *start != origin) {
            routePoints.prepend(origin);
            origin = *start;
        }
        auto result = selection.connectRoutePointsStraight
            ? calculateStraightRoute(origin, destination, routePoints, profileSpeed(profile))
            : calculate(maps, origin, destination, profile, routePoints, options);
        // Android marks GPX route points as extra intermediates: they shape
        // the route but are not user-selected intermediate destinations.
        result.stopIndices.clear();
        return result;
    }

    QList<Route> parts;
    QList<QPointF> trackPoints;
    bool hasSavedRoute = false;
    const auto speed = profileSpeed(profile);
    if (selection.reverse)
        std::reverse(segments.begin(), segments.end());
    for (const auto &segment : segments) {
        Route part;
        const bool useInstructions = !selection.reverse && document.creator == QStringLiteral("OsmAndRouterV2")
            && !segment->routeSegments.isEmpty();
        QList<qsizetype> indices;
        part.points = gpxPoints(segment->points, useInstructions ? &indices : nullptr);
        if (part.points.isEmpty())
            continue;
        if (selection.reverse)
            std::reverse(part.points.begin(), part.points.end());

        part.edgeTimes.resize(part.points.size() - 1);
        addSegmentTime(part, 0, part.points.size() - 1, 0, speed);
        // GPXRouteParams prefers saved OsmAndRouterV2 turn instructions.
        if (useInstructions) {
            for (const auto &bundle : segment->routeSegments) {
                bool validIndex = false;
                const auto start = bundle->startTrackPointIndex.toLongLong(&validIndex);
                if (!validIndex || start < 0 || start >= indices.size() || indices.at(start) < 0)
                    continue;
                const auto point = indices.at(start);
                if (!bundle->turnType.isEmpty()) {
                    auto turn = TurnType::fromString(bundle->turnType.toStdString(), false);
                    const auto text = instruction(turn);
                    if (!text.isEmpty()) {
                        QString street, ref, exitRef;
                        const auto names = bundle->names.split(QLatin1Char(','), Qt::SkipEmptyParts);
                        for (const auto &name : names) {
                            bool valid = false;
                            const auto index = name.toInt(&valid);
                            if (!valid || index < 0 || index >= segment->routeTypes.size())
                                continue;
                            const auto &type = segment->routeTypes.at(index);
                            if (type->tag == QStringLiteral("name"))
                                street = type->value;
                            else if (type->tag == QStringLiteral("ref"))
                                ref = type->value;
                            else if (type->tag == QStringLiteral("junction:ref"))
                                exitRef = type->value;
                        }
                        part.steps.append({part.points.at(point), text, 0, point, bundle->turnType,
                                           bundle->skipTurn == QStringLiteral("true"),
                                           laneDirections(TurnType::lanesFromString(bundle->turnLanes.toStdString())),
                                           street, ref, exitRef, bundle->turnAngle.toFloat()});
                    }
                }
                const auto length = bundle->length.toLongLong();
                const double seconds = bundle->segmentTime.toDouble();
                if (length > 1 && length <= indices.size() - start) {
                    const auto end = indices.at(start + length - 1);
                    if (end > point) {
                        hasSavedRoute = true;
                        addSegmentTime(part, point, end, seconds, speed);
                    }
                }
            }
        }
        if (part.steps.isEmpty())
            addMissingTurns(part, speed);
        trackPoints.append(part.points);
        parts.append(std::move(part));
    }

    if (trackPoints.size() < 2)
        return noPath();
    auto skip = startIndex(trackPoints);
    // GpxRouteHelper gives the offline router room to join an attached OsmAnd route.
    if (hasSavedRoute && routeConnections && skip > 0) {
        const auto nearest = geoCoordinate(trackPoints.at(skip));
        for (auto next = skip + 1; next < trackPoints.size(); ++next) {
            if (nearest.distanceTo(geoCoordinate(trackPoints.at(next))) >= 300) {
                skip = next;
                break;
            }
        }
    }
    if (skip == trackPoints.size() - 1 && start == trackPoints.last())
        --skip;
    for (auto &part : parts) {
        if (skip >= part.points.size()) {
            skip -= part.points.size();
            continue;
        }
        if (skip > 0) {
            part.points.remove(0, skip);
            part.edgeTimes.remove(0, skip);
            part.steps.removeIf([skip](const auto &step) { return step.pointIndex < skip; });
            for (auto &step : part.steps)
                step.pointIndex -= skip;
            skip = 0;
        }
        const auto endpoint = part.points.constFirst();
        const auto previous = route.points.isEmpty() ? start : std::optional(route.points.constLast());
        const auto gap = previous ? geoCoordinate(*previous).distanceTo(geoCoordinate(endpoint)) : 0;
        if (routeConnections && gap > 60) {
            const auto connector = calculateRoadRoute(maps, *previous, endpoint, profile, {}, options);
            if (connector.error.isEmpty())
                appendTrackPart(route, connector, speed);
            else
                route.warning = QCoreApplication::translate("RouteProvider",
                    "Could not calculate one or more offline track connections; straight lines are used.");
        }
        // RouteCalculationResult adds the actual position for a saved route; a
        // whole saved route with connections disabled is followed as-is.
        const double initialGap = hasSavedRoute ? 15 : 60;
        const bool insertStart = gap > initialGap && !(hasSavedRoute && wholeTrack && !routeConnections);
        if (route.points.isEmpty() && (insertStart || (gap > 0 && part.points.size() == 1)))
            route.points.append(*previous);
        appendTrackPart(route, part, speed);
    }
    if (route.points.size() < 2)
        return noPath();

    QList<double> distances{0};
    distances.reserve(route.points.size());
    for (qsizetype i = 1; i < route.points.size(); ++i)
        distances.append(distances.constLast()
            + geoCoordinate(route.points[i - 1]).distanceTo(geoCoordinate(route.points[i])));
    route.distance = distances.constLast();
    for (const auto seconds : route.edgeTimes)
        route.duration += seconds;
    std::stable_sort(route.steps.begin(), route.steps.end(),
                     [](const Step &left, const Step &right) { return left.pointIndex < right.pointIndex; });
    for (qsizetype i = 0; i < route.steps.size(); ++i) {
        auto &step = route.steps[i];
        const double end = i + 1 < route.steps.size() ? distances.at(route.steps[i + 1].pointIndex) : route.distance;
        step.distance = end - distances.at(step.pointIndex);
    }
    return route;
}

RouteProvider::Route RouteProvider::followTrackWithTargets(const TrackSelection &selection, const QList<QUrl> &maps,
                                                           const QString &profile, const TrackApproach &approach,
                                                           const Options &options, const QPointF &destination,
                                                           const QList<QPointF> &stops)
{
    const auto extracted = extractTrack(selection);
    if (extracted.valid && extracted.routeMode && approach.position.isValid() && profile != transitProfile) {
        if (stops.isEmpty() && destination == extracted.routePoints.constLast())
            return followTrack(selection, maps, profile, approach, options);
        // Android routes to the requested endpoint, substituting explicit user
        // stops for the GPX route points when at least one stop is supplied.
        const auto coordinate = approach.position.coordinate();
        const QPointF start(coordinate.longitude(), coordinate.latitude());
        auto intermediates = stops;
        if (intermediates.isEmpty()) {
            const auto first = approach.fromBeginning ? qsizetype(0)
                : TrackStartPointFinder::find(extracted.routePoints, approach.position,
                                              approach.previousDistanceToFinish, true);
            intermediates = extracted.routePoints.sliced(first);
        }
        // The offline router cannot calculate a zero-length first leg. Keep
        // coincident user stops as ordered progress indices at the origin.
        qsizetype atStart = 0;
        while (!intermediates.isEmpty() && intermediates.constFirst() == start) {
            intermediates.removeFirst();
            ++atStart;
        }
        auto result = selection.connectRoutePointsStraight || profile == aircraftProfile
            ? calculateStraightRoute(start, destination, intermediates, profileSpeed(profile))
            : calculateRoadRoute(maps, start, destination, profile, intermediates, options);
        if (stops.isEmpty()) {
            result.stopIndices.clear(); // GPX route points are extra intermediates.
        } else if (result.error.isEmpty()) {
            while (atStart-- > 0)
                result.stopIndices.prepend(0);
        }
        result.gpx.reset();
        return result;
    }
    auto route = followTrack(selection, maps, profile, approach, options);
    if (!route.error.isEmpty() || route.points.isEmpty())
        return route;
    // GpxRouteHelper chooses the last near-equivalent track point and joins
    // the requested endpoint if it is more than 60 m from that point.
    qsizetype last = route.points.size() - 1;
    double best = std::numeric_limits<double>::max();
    for (qsizetype i = route.points.size(); i-- > 0;) {
        const auto distance = geoCoordinate(route.points.at(i)).distanceTo(geoCoordinate(destination));
        if (distance < best) {
            last = i;
            best = distance - 40;
        }
    }
    const auto join = route.points.at(last);
    if (last + 1 < route.points.size()) {
        route.points.resize(last + 1);
        route.edgeTimes.resize(last);
        route.steps.removeIf([last](const auto &step) { return step.pointIndex > last; });
        route.roads.removeIf([last](const auto &road) { return road.first >= last; });
        for (auto &road : route.roads)
            road.last = std::min(road.last, last);
        route.alarms.removeIf([last](const auto &alarm) { return alarm.first > last; });
        for (auto &alarm : route.alarms)
            alarm.last = std::min(alarm.last, last);
        route.updateTerminalTunnelWarnings();
        route.trafficLights.removeIf([last](const auto index) { return index > last; });
    }
    route.stopIndices.clear();
    const auto finalGap = geoCoordinate(join).distanceTo(geoCoordinate(destination));
    if (finalGap > 60) {
        auto connector = approach.routeConnections && usesOfflineRouter(profile)
            ? calculateRoadRoute(maps, join, destination, profile, {}, options)
            : calculateStraightRoute(join, destination, {}, profileSpeed(profile));
        if (!connector.error.isEmpty()) {
            connector = calculateStraightRoute(join, destination, {}, profileSpeed(profile));
            route.warning = QCoreApplication::translate("RouteProvider",
                "Could not calculate one or more offline track connections; straight lines are used.");
        }
        appendTrackPart(route, connector, profileSpeed(profile));
    }
    if (route.points.size() < 2) {
        Route result;
        result.error = QCoreApplication::translate("RouteProvider", "The GPX selection has no navigable path.");
        return result;
    }
    qsizetype previous = 0;
    for (const auto &stop : stops) {
        qsizetype nearest = previous;
        double distance = std::numeric_limits<double>::max();
        for (qsizetype i = previous; i < route.points.size(); ++i) {
            const auto candidate = geoCoordinate(stop).distanceTo(geoCoordinate(route.points.at(i)));
            if (candidate < distance) {
                nearest = i;
                distance = candidate;
            } else if (candidate > 25 && distance < 25) {
                // Android keeps the first nearby pass on looping routes.
                break;
            }
        }
        route.stopIndices.append(nearest);
        previous = nearest;
    }
    QList<double> distances{0};
    for (qsizetype i = 1; i < route.points.size(); ++i)
        distances.append(distances.constLast()
            + geoCoordinate(route.points.at(i - 1)).distanceTo(geoCoordinate(route.points.at(i))));
    route.distance = distances.constLast();
    for (qsizetype i = 0; i < route.steps.size(); ++i) {
        auto &step = route.steps[i];
        const double end = i + 1 < route.steps.size() ? distances.at(route.steps[i + 1].pointIndex) : route.distance;
        step.distance = end - distances.at(step.pointIndex);
    }
    route.duration = 0;
    for (const auto seconds : route.edgeTimes)
        route.duration += seconds;
    route.gpx.reset();
    return route;
}
