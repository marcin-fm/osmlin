#include <OsmAndCore/QtExtensions.h>

#include "OnlineRouteRequest.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QGeoCoordinate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrlQuery>

namespace {

QString translated(const char *text)
{
    return QCoreApplication::translate("RouteProvider", text);
}

OnlineRouteRequest::Response fail(const QString &message)
{
    return {{}, message};
}

OnlineRouteRequest::Response transfer(const QUrl &base, const QJsonArray &requestPoints,
                                      const RouteProvider::Options &options)
{
    QNetworkAccessManager manager;
    QNetworkRequest request(base);
    request.setTransferTimeout(15000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    QNetworkReply *reply;
    if (options.onlineProvider == QLatin1String("ors")) {
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        if (!options.onlineApiKey.isEmpty())
            request.setRawHeader("Authorization", options.onlineApiKey.toUtf8());
        reply = manager.post(request, QJsonDocument(QJsonObject{{QStringLiteral("coordinates"), requestPoints}})
                                           .toJson(QJsonDocument::Compact));
    } else {
        reply = manager.get(request);
    }

    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    // The GUI thread may already be joining us. Abort in the reply's own thread.
    QTimer cancellation;
    if (options.progress) {
        QObject::connect(&cancellation, &QTimer::timeout, &loop, [&] {
            if (options.progress->cancelled)
                reply->abort();
        });
        cancellation.start(20);
    }
    if (!reply->isFinished())
        loop.exec();
    cancellation.stop();
    if (options.progress && options.progress->cancelled)
        return {};
    const auto payload = reply->readAll();
    const auto networkError = reply->error();
    const auto networkMessage = reply->errorString();
    const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    delete reply;
    if (networkError != QNetworkReply::NoError)
        return fail(translated(QT_TRANSLATE_NOOP("RouteProvider", "Online routing failed: %1")).arg(networkMessage));
    if (httpStatus < 200 || httpStatus >= 300)
        return fail(translated(QT_TRANSLATE_NOOP("RouteProvider", "Online routing failed (HTTP %1).")).arg(httpStatus));
    return {payload, {}};
}

} // namespace

OnlineRouteRequest::Response OnlineRouteRequest::fetch(
    const QPointF &start, const QPointF &end, const QList<QPointF> &stops,
    const RouteProvider::Options &options)
{
    if (options.progress && options.progress->cancelled)
        return {};
    QUrl base(options.onlineUrl);
    const auto provider = options.onlineProvider;
    if (!base.isValid() || (base.scheme() != QStringLiteral("http") && base.scheme() != QStringLiteral("https"))
        || base.host().isEmpty() || !base.userInfo().isEmpty() || base.hasFragment()
        || (base.hasQuery() && provider != QLatin1String("gpx")
            && provider != QLatin1String("graphhopper")))
        return fail(translated(QT_TRANSLATE_NOOP("RouteProvider", "Invalid online routing URL.")));

    const auto vehicle = options.onlineVehicle;
    const QStringList vehicles = provider == QLatin1String("ors")
        ? QStringList{"driving-car", "driving-hgv", "cycling-regular", "cycling-road", "cycling-mountain", "cycling-electric", "foot-walking", "foot-hiking", "wheelchair"}
        : provider == QLatin1String("graphhopper")
            ? QStringList{"car", "bike", "foot", "hike", "mtb", "racingbike", "scooter", "truck", "small_truck"}
            : QStringList{"car", "bike", "foot"};
    if (provider != QLatin1String("gpx") && !vehicles.contains(vehicle))
        return fail(translated(QT_TRANSLATE_NOOP("RouteProvider", "Invalid online routing vehicle.")));
    if (provider != QLatin1String("osrm") && provider != QLatin1String("graphhopper")
        && provider != QLatin1String("ors") && provider != QLatin1String("gpx"))
        return fail(translated(QT_TRANSLATE_NOOP("RouteProvider", "Unknown online routing provider.")));

    QList<QPointF> waypoints{start};
    waypoints.append(stops);
    waypoints.append(end);
    QUrlQuery query(base);
    QJsonArray requestPoints;
    QStringList coordinates;
    for (const auto &point : waypoints) {
        if (!QGeoCoordinate(point.y(), point.x()).isValid())
            return fail(translated(QT_TRANSLATE_NOOP("RouteProvider", "Invalid route coordinate.")));
        if (provider == QLatin1String("ors"))
            requestPoints.append(QJsonArray{point.x(), point.y()});
        else if (provider == QLatin1String("osrm"))
            coordinates.append(QString::number(point.x(), 'f', 6) + u',' + QString::number(point.y(), 'f', 6));
        else
            query.addQueryItem(QStringLiteral("point"), QString::number(point.y(), 'f', 6) + u',' + QString::number(point.x(), 'f', 6));
    }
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
    } else if (provider == QLatin1String("graphhopper")) {
        query.addQueryItem(QStringLiteral("profile"), vehicle);
        query.addQueryItem(QStringLiteral("points_encoded"), QStringLiteral("false"));
        if (!options.onlineApiKey.isEmpty())
            query.addQueryItem(QStringLiteral("key"), options.onlineApiKey);
    }
    if (!query.isEmpty())
        base.setQuery(query);

    return transfer(base, requestPoints, options);
}
