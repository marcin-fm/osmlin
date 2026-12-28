#include <OsmAndCore/QtExtensions.h>
#include "NativeRouteData.h"
#include "routing/provider/RouteProviderInternal.h"

#include "routing/provider/RouteGpxExporter.h"
#include <QCoreApplication>
#include <QDataStream>
#include <QIODevice>
#include <turnType.h>

namespace RouteProvider {

static QDataStream &operator<<(QDataStream &out, const Road &road)
{
    return out << road.id << road.location << road.name;
}

static QDataStream &operator>>(QDataStream &in, Road &road)
{
    return in >> road.id >> road.location >> road.name;
}

static QDataStream &operator<<(QDataStream &out, const Route::RoadSpan &span)
{
    return out << span.road << qint64(span.first) << qint64(span.last) << span.maximumSpeed << span.ref;
}

static QDataStream &operator>>(QDataStream &in, Route::RoadSpan &span)
{
    qint64 first = 0, last = 0;
    in >> span.road >> first >> last >> span.maximumSpeed >> span.ref;
    span.first = first;
    span.last = last;
    return in;
}

static QDataStream &operator<<(QDataStream &out, const Lane &lane)
{
    return out << lane.turns << lane.recommended;
}

static QDataStream &operator>>(QDataStream &in, Lane &lane)
{
    return in >> lane.turns >> lane.recommended;
}

static QDataStream &operator<<(QDataStream &out, const Step &step)
{
    return out << step.location << step.distance << qint64(step.pointIndex) << step.turn
               << step.skipSpeech << step.lanes << step.streetName << step.streetRef
               << step.exitRef << step.turnAngle;
}

static QDataStream &operator>>(QDataStream &in, Step &step)
{
    qint64 index = 0;
    in >> step.location >> step.distance >> index >> step.turn >> step.skipSpeech >> step.lanes
       >> step.streetName >> step.streetRef >> step.exitRef >> step.turnAngle;
    step.pointIndex = index;
    if (in.status() == QDataStream::Ok) {
        auto turn = TurnType::fromString(step.turn.toStdString(), false);
        step.instruction = RouteProviderInternal::instruction(turn);
    }
    return in;
}

static QDataStream &operator<<(QDataStream &out, const Alarm &alarm)
{
    return out << alarm.type << qint64(alarm.first) << qint64(alarm.last) << alarm.length
               << alarm.terminalTunnel;
}

static QDataStream &operator>>(QDataStream &in, Alarm &alarm)
{
    qint64 first = 0, last = 0;
    in >> alarm.type >> first >> last >> alarm.length >> alarm.terminalTunnel;
    alarm.first = first;
    alarm.last = last;
    return in;
}

static QDataStream &operator<<(QDataStream &out, const TransitLeg &leg)
{
    return out << leg.start << leg.end << leg.from << leg.to << leg.type << leg.line << leg.stops
               << leg.distance << leg.duration << leg.paths << leg.estimated << leg.colorAttribute
               << leg.stopLocations << leg.interval << leg.transferTime << leg.stopNames;
}

static QDataStream &operator>>(QDataStream &in, TransitLeg &leg)
{
    return in >> leg.start >> leg.end >> leg.from >> leg.to >> leg.type >> leg.line >> leg.stops
              >> leg.distance >> leg.duration >> leg.paths >> leg.estimated >> leg.colorAttribute
              >> leg.stopLocations >> leg.interval >> leg.transferTime >> leg.stopNames;
}

static QDataStream &operator<<(QDataStream &out, const TransitItinerary &trip)
{
    return out << trip.legs << trip.duration << trip.walkingDistance << trip.transfers;
}

static QDataStream &operator>>(QDataStream &in, TransitItinerary &trip)
{
    return in >> trip.legs >> trip.duration >> trip.walkingDistance >> trip.transfers;
}

}

// Only offline inputs cross this boundary. In particular no online credentials,
// network settings or worker-owned pointers belong to the child.
void NativeRouteData::writeOptions(QDataStream &out, const RouteProvider::Options &options)
{
    out << options.switches << options.groups << options.dimensions << options.avoidedRoads
        << options.numericChoices << options.calculationMethod << options.considerTemporaryLimitations
        << bool(options.departureTime) << qint64(options.departureTime.value_or(0));
}

RouteProvider::Options NativeRouteData::readOptions(QDataStream &in)
{
    RouteProvider::Options options;
    bool scheduled = false;
    qint64 time = 0;
    in >> options.switches >> options.groups >> options.dimensions >> options.avoidedRoads
       >> options.numericChoices >> options.calculationMethod >> options.considerTemporaryLimitations
       >> scheduled >> time;
    if (scheduled)
        options.departureTime = time;
    return options;
}

namespace {
using Gpx = OsmAnd::GpxDocument;
using Extension = OsmAnd::GpxExtensions::GpxExtension;

// The offline router emits one track, route bundles, and destination waypoints.
// XML round trips would round positions and discard the raw extension view.
void writeTrack(QDataStream &out, const Gpx &document)
{
    const auto &segments = document.tracks.first()->segments;
    out << document.creator << quint32(segments.size());
    for (const auto &segment : segments) {
        out << quint32(segment->points.size());
        for (const auto &point : segment->points)
            out << point->position.latitude << point->position.longitude << point->speed << point->elevation;
        // The exporter omits both extension groups when the rule set is empty.
        const auto typedOnly = segment->extensions.isEmpty() ? segment->routeSegments.size() : 0;
        out << quint32(typedOnly);
        for (qsizetype i = 0; i < typedOnly; ++i) {
            const auto &saved = segment->routeSegments.at(i);
            out << saved->id << saved->length << saved->startTrackPointIndex
                << saved->segmentTime << saved->speed << saved->turnType
                << saved->skipTurn << saved->turnLanes << saved->turnAngle
                << saved->types << saved->pointTypes << saved->names;
        }
        out << quint32(segment->extensions.size());
        for (const auto &group : segment->extensions) {
            out << group->name << quint32(group->subextensions.size());
            for (const auto &entry : group->subextensions)
                out << entry->name << entry->attributes;
        }
    }
    out << quint32(document.points.size());
    for (const auto &point : document.points)
        out << point->position.latitude << point->position.longitude;
}

quint32 count(QDataStream &in)
{
    quint32 size = 0;
    in >> size;
    if (size > in.device()->bytesAvailable()) {
        in.setStatus(QDataStream::ReadCorruptData);
        return 0;
    }
    return size;
}

void readBundles(QDataStream &in, Gpx::TrkSegment &segment)
{
    for (auto n = count(in); n && !in.status(); --n) {
        auto saved = std::make_shared<Gpx::RouteSegment>();
        in >> saved->id >> saved->length >> saved->startTrackPointIndex
                >> saved->segmentTime >> saved->speed >> saved->turnType
                >> saved->skipTurn >> saved->turnLanes >> saved->turnAngle
                >> saved->types >> saved->pointTypes >> saved->names;
        segment.routeSegments.append(saved);
    }
    for (auto groups = count(in); groups && !in.status(); --groups) {
        auto group = std::make_shared<Extension>();
        in >> group->name;
        for (auto n = count(in); n && !in.status(); --n) {
            auto entry = std::make_shared<Extension>();
            in >> entry->name >> entry->attributes;
            group->subextensions.append(entry);
            if (entry->name == QStringLiteral("segment")) {
                segment.routeSegments.append(RouteGpxExporter::savedSegment(entry->attributes));
            } else {
                auto type = std::make_shared<Gpx::RouteType>();
                type->tag = entry->attributes.value(QStringLiteral("t"));
                type->value = entry->attributes.value(QStringLiteral("v"));
                segment.routeTypes.append(type);
            }
        }
        segment.extensions.append(group);
    }
}

std::shared_ptr<Gpx> readTrack(QDataStream &in)
{
    auto document = std::make_shared<Gpx>();
    auto track = std::make_shared<Gpx::Track>();
    in >> document->creator;
    for (auto groups = count(in); groups && !in.status(); --groups) {
        auto segment = std::make_shared<Gpx::TrkSegment>();
        for (auto n = count(in); n && !in.status(); --n) {
            auto point = std::make_shared<Gpx::WptPt>();
            in >> point->position.latitude >> point->position.longitude >> point->speed >> point->elevation;
            segment->points.append(point);
        }
        readBundles(in, *segment);
        track->segments.append(segment);
    }
    document->tracks.append(track);
    for (auto n = count(in); n && !in.status(); --n) {
        auto point = std::make_shared<Gpx::WptPt>();
        in >> point->position.latitude >> point->position.longitude;
        point->name = n == 1 ? QCoreApplication::translate("RouteProvider", "Destination")
            : QCoreApplication::translate("RouteProvider", "Stop %1").arg(document->points.size() + 1);
        point->description = point->name;
        document->points.append(point);
    }
    return document;
}
}

void NativeRouteData::writeRoute(QDataStream &out, const RouteProvider::Route &route)
{
    out << route.points << route.steps << route.distance << route.duration << route.error
        << route.warning << route.edgeTimes << route.roads << route.alarms << route.transit
        << route.approximationUnmatched;
    for (const auto *indices : {&route.stopIndices, &route.trafficLights, &route.approximationIndices})
        out << QList<qint64>(indices->begin(), indices->end());
    out << bool(route.gpx);
    if (route.gpx)
        writeTrack(out, *route.gpx);
}

RouteProvider::Route NativeRouteData::readRoute(QDataStream &in)
{
    RouteProvider::Route route;
    in >> route.points >> route.steps >> route.distance >> route.duration >> route.error
       >> route.warning >> route.edgeTimes >> route.roads >> route.alarms >> route.transit
       >> route.approximationUnmatched;
    for (auto *indices : {&route.stopIndices, &route.trafficLights, &route.approximationIndices}) {
        QList<qint64> values;
        in >> values;
        *indices = QList<qsizetype>(values.begin(), values.end());
    }
    if (!route.error.isEmpty())
        route.error = QCoreApplication::translate("RouteProvider", route.error.toUtf8().constData());
    bool hasTrack = false;
    in >> hasTrack;
    if (hasTrack)
        route.gpx = readTrack(in);
    return route;
}
