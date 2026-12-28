#pragma once

#include "RouteAlarm.h"

#include <QGeoPositionInfo>
#include <QHash>
#include <QList>
#include <QMap>
#include <QPointF>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>

#include <memory>
#include <functional>
#include <atomic>
#include <optional>
#include <ctime>

namespace OsmAnd { class GpxDocument; }

namespace RouteProvider {

inline const QString transitProfile = QStringLiteral("public_transport");
inline const QString aircraftProfile = QStringLiteral("aircraft");

QVariantList profiles();
bool supportsProfile(const QString &profile);
bool usesOfflineRouter(const QString &profile);
bool supportsFastRouting(const QString &profile);
bool validatePluginRouters(const QMap<QString, QByteArray> &files);
void setPluginRouters(const QString &owner, const QMap<QString, QByteArray> &files);
QString pluginRouterId(const QString &owner, const QString &reference);
quint64 pluginRouterGeneration();

enum class CalculationMethod { Automatic, StandardOnly, FastOnly };

struct Road {
    qint64 id = 0;
    QPointF location;
    QString name;
};

struct RoadSpeed {
    QList<QPointF> points;
    double forwardBearing = 0;
    double forward = 0;
    double backward = 0;

    double distanceTo(const QPointF &point) const;
    double forBearing(double bearing) const;
};

struct ApproximationProgress;
using WorkerProgress = std::shared_ptr<ApproximationProgress>;

struct Options {
    QHash<QString, bool> switches;
    QHash<QString, QString> groups;
    QHash<QString, double> dimensions;
    QList<Road> avoidedRoads;
    QHash<QString, QString> numericChoices;
    CalculationMethod calculationMethod = CalculationMethod::Automatic;
    bool considerTemporaryLimitations = true;
    std::optional<std::time_t> departureTime;
    bool onlineRouting = false;
    QString onlineProvider = QStringLiteral("osrm");
    QString onlineUrl;
    QString onlineVehicle;
    QString onlineApiKey;
    bool onlineGpxApproximate = false;
    QString onlineGpxApproximationProfile;
    bool onlineGpxTimestamps = false;
    bool onlineGpxFallback = false;
    WorkerProgress progress;
};

struct Parameter {
    struct Choice {
        QString id;
        QString name;
    };

    QString id;
    QString name;
    QString group;
    bool enabledByDefault = false;
    std::optional<double> dimensionDefault;
    QList<Choice> choices;
    QString defaultChoice;
};

QList<Parameter> availableParameters(const QString &profile);

struct Lane {
    QStringList turns;
    bool recommended = false;
};

QStringList laneInstructions(const Lane &lane);

struct Step {
    QPointF location;
    QString instruction;
    double distance;
    qsizetype pointIndex;
    QString turn;
    bool skipSpeech = false;
    QList<Lane> lanes;
    QString streetName;
    QString streetRef;
    QString exitRef;
    double turnAngle = 0;
};

struct TransitLeg {
    QPointF start;
    QPointF end;
    QString from;
    QString to;
    QString type;
    QString line;
    int stops = 0;
    double distance = 0;
    double duration = 0;
    QList<QList<QPointF>> paths;
    bool estimated = false; // Walking connector or transit geometry is a straight-line fallback.
    QString colorAttribute;
    QList<QPointF> stopLocations;
    QString interval;
    double transferTime = 0; // Estimated change time before this ride, in seconds.
    QStringList stopNames; // Parallel to stopLocations when supplied by the native route.

    bool walking() const { return type.isEmpty(); }
};

struct TransitItinerary {
    QList<TransitLeg> legs;
    double duration = 0;
    double walkingDistance = 0;
    int transfers = 0;
};

struct RouteGeometry;

struct Route {
    struct RoadSpan {
        Road road;
        qsizetype first;
        qsizetype last;
        double maximumSpeed = 0; // m/s; the native reader uses 40 for an unlimited road.
        QString ref;
    };

    QList<QPointF> points;
    QList<Step> steps;
    double distance = 0;
    double duration = 0;
    QString error;
    QString warning; // A usable route may contain straight fallback connections.
    QList<qsizetype> stopIndices;
    std::shared_ptr<OsmAnd::GpxDocument> gpx;
    QList<double> edgeTimes; // Seconds between consecutive route points.
    QList<RoadSpan> roads;
    QList<Alarm> alarms;
    QList<qsizetype> trafficLights; // Point indices used by realistic simulation.
    QList<TransitItinerary> transit;
    std::shared_ptr<const RouteGeometry> geometry;
    // Original GPX control index -> exported matched track point index.
    QList<qsizetype> approximationIndices;
    bool approximationUnmatched = false;
    QList<Route> alternatives;

    double maximumSpeedAt(qsizetype edge) const;
    void updateTerminalTunnelWarnings();
};

double profileSpeed(const QString &profile);
std::optional<Road> roadOnRoute(const Route &route, const QPointF &point, double radius);
std::optional<Road> nearbyRoad(const QList<QUrl> &maps, const QPointF &point, const QString &profile,
                               const WorkerProgress &progress = {});
RoadSpeed nearbyRoadSpeed(const QList<QUrl> &maps, const QPointF &point, const QString &profile,
                          const WorkerProgress &progress = {});
Route calculate(const QList<QUrl> &maps, const QPointF &start, const QPointF &end,
                const QString &profile, const QList<QPointF> &stops = {},
                const Options &options = {}, const Options &walkingOptions = {});

// A guidance-only copy: direction indices correspond to stops in their original order.
// The route and its geometry remain unchanged.
struct IntermediateDirections {
    QList<Step> directions;
    QList<qsizetype> stopDirections;
};
bool shouldSplitIntermediateDirection(qsizetype directionPoint, qsizetype stopPoint, double targetDistance);
std::optional<IntermediateDirections> associateIntermediateDirections(
    const Route &route, const QList<QPointF> &stops);
struct ApproximationProgress {
    std::atomic_bool cancelled{false};
    std::atomic<float> fraction{0};
    std::atomic<float> segmentOffset{0};
    std::atomic<float> segmentScale{1};
    std::function<void(float)> publish;
};
Route snapMeasurementLeg(const QList<QUrl> &maps, const QPointF &start, const QPointF &end,
                         const QString &profile, const Options &options,
                         const std::shared_ptr<ApproximationProgress> &progress = {});
Route approximateTrack(const QList<QUrl> &maps, const QList<QPointF> &points,
                        const QString &profile, double distance, const Options &options,
                        const std::shared_ptr<ApproximationProgress> &progress = {});
std::shared_ptr<OsmAnd::GpxDocument> exportMeasurement(
    const QList<QPointF> &points, const QList<QString> &profiles, const QList<Route> &legs,
    const QDateTime &approximationStart = {});

struct TrackSelection {
    std::shared_ptr<const OsmAnd::GpxDocument> document;
    int segment = -1;
    int route = -1;
    bool reverse = false;
    bool connectRoutePointsStraight = false;
    bool recalculateReverseRoute = true;

    bool usesRoutePoints() const;
    bool hasSavedRoute() const;
};

struct TrackApproach {
    QGeoPositionInfo position;
    double previousDistanceToFinish = -1;
    bool fromBeginning = false;
    bool routeConnections = true;
};

bool hasNavigableTrackSelection(const TrackSelection &selection);
Route followTrack(const TrackSelection &selection, const QList<QUrl> &maps, const QString &profile,
                  const TrackApproach &approach = {}, const Options &options = {});
Route followTrackWithTargets(const TrackSelection &selection, const QList<QUrl> &maps, const QString &profile,
                             const TrackApproach &approach, const Options &options,
                             const QPointF &destination, const QList<QPointF> &stops);

}
