#include <OsmAndCore/QtExtensions.h>

#include "MeasurementGpx.h"

#include <QGeoCoordinate>
#include <QSet>
#include <utility>

namespace {
using Gpx = OsmAnd::GpxDocument;
QGeoCoordinate coordinate(const QPointF &point)
{
    return QGeoCoordinate(point.y(), point.x());
}

void copyExtensions(const OsmAnd::GpxExtensions &source, OsmAnd::GpxExtensions &target)
{
    target.value = source.value;
    target.attributes = source.attributes;
    target.extensions = source.extensions;
}

std::shared_ptr<Gpx::WptPt> copyPoint(const Gpx::WptPt &source)
{
    auto point = std::make_shared<Gpx::WptPt>();
    point->position = source.position;
    point->name = source.name;
    point->description = source.description;
    point->elevation = source.elevation;
    point->timestamp = source.timestamp;
    point->comment = source.comment;
    point->type = source.type;
    point->links = source.links;
    point->horizontalDilutionOfPrecision = source.horizontalDilutionOfPrecision;
    point->verticalDilutionOfPrecision = source.verticalDilutionOfPrecision;
    point->speed = source.speed;
    point->heading = source.heading;
    copyExtensions(source, *point);
    return point;
}
}

bool MeasurementGpx::load(const Gpx &document, int segment, int route, Loaded &loaded)
{
    MeasurementEditState::State next;
    const auto validSaved = [](const Gpx::TrkSegment &track, const Gpx::Route &controls) {
        if (track.points.size() < 2 || controls.points.size() < 2
            || track.routeSegments.isEmpty() || track.routeTypes.isEmpty())
            return false;
        for (const auto &point : track.points)
            if (!point || !coordinate({point->position.longitude, point->position.latitude}).isValid())
                return false;
        for (const auto &type : track.routeTypes)
            if (!type || type->tag.isEmpty())
                return false;
        qsizetype previous = -1;
        QSet<qsizetype> controlIndices;
        for (const auto &point : controls.points) {
            if (!point || !coordinate({point->position.longitude, point->position.latitude}).isValid())
                return false;
            bool ok = false;
            const auto index = point->getValues().value(QStringLiteral("trkpt_idx")).toLongLong(&ok);
            if (!ok || index < previous || index < 0 || index >= track.points.size())
                return false;
            previous = index;
            controlIndices.insert(index);
        }
        bool ok = false;
        if (controls.points.first()->getValues().value(QStringLiteral("trkpt_idx")).toLongLong(&ok) != 0
            || !ok || previous != track.points.size() - 1)
            return false;
        qsizetype covered = 0;
        bool firstPart = true;
        for (const auto &part : track.routeSegments) {
            if (!part)
                return false;
            bool startOk = false, lengthOk = false;
            const auto start = part->startTrackPointIndex.toLongLong(&startOk);
            const auto length = part->length.toLongLong(&lengthOk);
            if (!part->id.isEmpty()) {
                bool idOk = false;
                part->id.toLongLong(&idOk);
                if (!idOk)
                    return false;
            }
            const auto validTypeIndices = [&track](const QString &value) {
                if (value.isEmpty())
                    return true;
                for (const auto &item : value.split(u',', Qt::SkipEmptyParts)) {
                    bool ok = false;
                    const auto index = item.toLongLong(&ok);
                    if (!ok || index < 0 || index >= track.routeTypes.size())
                        return false;
                }
                return true;
            };
            bool pointTypesOk = true;
            for (const auto &group : part->pointTypes.split(u';'))
                pointTypesOk &= validTypeIndices(group);
            if (!validTypeIndices(part->types) || !validTypeIndices(part->names) || !pointTypesOk)
                return false;
            if (!startOk || !lengthOk || length < 2 || start < 0
                || (firstPart ? start != 0
                    : start != covered && !(start == covered + 1 && controlIndices.contains(start)))
                || start >= track.points.size()
                || length > track.points.size() - start)
                return false;
            const auto end = qsizetype(start + length - 1);
            if (end <= covered)
                return false;
            covered = end;
            firstPart = false;
        }
        return covered == track.points.size() - 1;
    };
    const auto appendPath = [&next](const auto &waypoints, bool routed = false,
                                    std::shared_ptr<const Gpx::TrkSegment> segment = {}) {
        bool first = true;
        for (const auto &waypoint : waypoints) {
            const QPointF point(waypoint->position.longitude, waypoint->position.latitude);
            if (!coordinate(point).isValid())
                continue;
            const auto profile = routed ? waypoint->getValues().value(QStringLiteral("profile")).toString()
                                        : QString();
            next.points.append({point, first, std::make_shared<MeasurementEditState::SourcePoint>(MeasurementEditState::SourcePoint{waypoint.shared_ptr(), segment}),
                                 profile});
            first = false;
        }
    };

    if (route >= 0) {
        if (route >= document.routes.size())
            return false;
        appendPath(document.routes.at(route)->points, true);
    } else {
        int index = 0;
        int routedIndex = 0;
        qsizetype segmentCount = 0;
        for (const auto &track : document.tracks)
            segmentCount += track->segments.size();
        // Our writer includes an empty route for a plain segment in a mixed
        // document. Other GPX producers omit those placeholders.
        const bool alignedRoutes = document.routes.size() == segmentCount;
        for (const auto &track : document.tracks) {
            for (const auto &path : track->segments) {
                const int routeIndex = alignedRoutes ? index : routedIndex;
                if (segment < 0 || segment == index) {
                    const auto previousPoints = next.points.size();
                    if (!path->routeSegments.isEmpty() && routeIndex < document.routes.size()
                        && !document.routes.at(routeIndex)->points.isEmpty()) {
                        appendPath(document.routes.at(routeIndex)->points, true, path.shared_ptr());
                        if (next.points.size() > previousPoints) {
                            if (validSaved(*path, *document.routes.at(routeIndex)))
                                next.savedSegments.append(std::make_shared<MeasurementEditState::SavedSegment>(
                                    MeasurementEditState::SavedSegment{path.shared_ptr(), document.routes.at(routeIndex).shared_ptr()}));
                            else
                                next.savedSegments.append(nullptr);
                        }
                    } else {
                        appendPath(path->points, false, path.shared_ptr());
                        if (next.points.size() > previousPoints)
                            next.savedSegments.append(nullptr);
                    }
                }
                if (!path->routeSegments.isEmpty())
                    ++routedIndex;
                ++index;
            }
        }
        if (segment < 0 && next.points.isEmpty()) {
            for (const auto &path : document.routes)
                appendPath(path->points, true);
        }
    }
    if (next.points.isEmpty())
        return false;
    next.profile = next.points.constLast().profile;

    auto source = std::make_shared<MeasurementEditState::SourceDocument>();
    if (route < 0) {
        int index = 0;
        for (const auto &track : document.tracks) {
            if (segment < 0 || (segment >= index && segment < index + track->segments.size())) {
                source->track = track.shared_ptr();
                break;
            }
            index += track->segments.size();
        }
    }
    source->points = document.points;
    source->pointsGroups = document.pointsGroups;
    source->value = document.value;
    source->attributes = document.attributes;
    source->extensions = document.extensions;
    if (document.metadata) {
        source->metadata = std::make_shared<Gpx::Metadata>();
        auto &metadata = *source->metadata;
        metadata.name = document.metadata->name;
        metadata.description = document.metadata->description;
        metadata.links = document.metadata->links;
        metadata.keywords = document.metadata->keywords;
        metadata.timestamp = document.metadata->timestamp;
        metadata.author = document.metadata->author;
        metadata.copyright = document.metadata->copyright;
        metadata.bounds = document.metadata->bounds;
        copyExtensions(*document.metadata, metadata);
    }

    loaded.state = std::move(next);
    loaded.source = std::move(source);
    return true;
}

std::shared_ptr<Gpx> MeasurementGpx::exportGpx(
    const MeasurementEditState::State &state,
    const std::shared_ptr<const MeasurementEditState::SourceDocument> &source,
    const Resolved &resolved)
{
    auto document = std::make_shared<Gpx>();
    const bool routed = resolved.routed;
    document->creator = routed ? QStringLiteral("OsmAndRouterV2") : QStringLiteral("osmlin");
    if (source) {
        document->metadata = source->metadata;
        document->pointsGroups = source->pointsGroups;
        document->value = source->value;
        document->attributes = source->attributes;
        document->extensions = source->extensions;
        for (const auto &point : std::as_const(source->points))
            document->points.append(copyPoint(*point));
    }

    const auto track = std::make_shared<Gpx::Track>();
    if (source && source->track) {
        track->name = source->track->name;
        track->description = source->track->description;
        copyExtensions(*source->track, *track);
    }
    for (qsizetype first = 0; first < state.points.size();) {
        qsizetype end = first + 1;
        while (end < state.points.size() && !state.points.at(end).startsSegment)
            ++end;
        QList<QPointF> points;
        QList<QString> profiles;
        QList<RouteProvider::Route> legs;
        bool roadGeometry = false;
        for (qsizetype i = first; i < end; ++i) {
            points.append(state.points.at(i).location);
            profiles.append(state.points.at(i).profile);
            if (i + 1 < end) {
                const auto leg = resolved.legs.value(i);
                roadGeometry |= bool(leg.geometry);
                legs.append(leg);
            }
        }

        const auto segmentIndex = track->segments.size();
        const auto saved = segmentIndex < state.savedSegments.size()
            ? state.savedSegments.at(segmentIndex) : nullptr;
        if (saved) {
            const auto segment = std::make_shared<Gpx::TrkSegment>();
            segment->name = saved->segment->name;
            copyExtensions(*saved->segment, *segment);
            for (const auto &point : saved->segment->points)
                segment->points.append(copyPoint(*point));
            segment->routeSegments = saved->segment->routeSegments;
            segment->routeTypes = saved->segment->routeTypes;
            // The core parser reads route/types into typed fields but does not
            // retain those extension nodes. Reconstruct the standard GPX form.
            segment->extensions.removeIf([](const auto &extension) {
                return extension->name == QStringLiteral("route") || extension->name == QStringLiteral("types");
            });
            auto routeExtension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
            routeExtension->name = QStringLiteral("route");
            for (const auto &part : segment->routeSegments) {
                auto entry = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
                entry->name = QStringLiteral("segment");
                const auto add = [&entry](const QString &key, const QString &value) {
                    if (!value.isEmpty())
                        entry->attributes.insert(key, value);
                };
                add(QStringLiteral("id"), part->id);
                add(QStringLiteral("length"), part->length);
                add(QStringLiteral("startTrkptIdx"), part->startTrackPointIndex);
                add(QStringLiteral("segmentTime"), part->segmentTime);
                add(QStringLiteral("speed"), part->speed);
                add(QStringLiteral("turnType"), part->turnType);
                add(QStringLiteral("turnAngle"), part->turnAngle);
                add(QStringLiteral("skipTurn"), part->skipTurn);
                add(QStringLiteral("turnLanes"), part->turnLanes);
                add(QStringLiteral("types"), part->types);
                add(QStringLiteral("pointTypes"), part->pointTypes);
                add(QStringLiteral("names"), part->names);
                routeExtension->subextensions.append(entry);
            }
            auto typesExtension = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
            typesExtension->name = QStringLiteral("types");
            for (const auto &type : segment->routeTypes) {
                auto entry = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
                entry->name = QStringLiteral("type");
                entry->attributes.insert(QStringLiteral("t"), type->tag);
                entry->attributes.insert(QStringLiteral("v"), type->value);
                typesExtension->subextensions.append(entry);
            }
            segment->extensions.append(routeExtension);
            segment->extensions.append(typesExtension);
            auto controls = std::make_shared<Gpx::Route>();
            controls->name = saved->controls->name;
            controls->description = saved->controls->description;
            copyExtensions(*saved->controls, *controls);
            for (const auto &point : saved->controls->points)
                controls->points.append(copyPoint(*point));
            track->segments.append(segment);
            document->routes.append(controls);
            first = end;
            continue;
        }
        const auto *matched = segmentIndex < resolved.matchedSegments.size()
            && resolved.matchedSegments.at(segmentIndex).geometry
            ? &resolved.matchedSegments.at(segmentIndex) : nullptr;
        if (matched) {
            points = {points.first(), points.last()};
            profiles = {profiles.first(), profiles.last()};
            legs = {*matched};
        }
        QDateTime approximationStart;
        if (matched && state.points.at(first).source && state.points.at(first).source->waypoint)
            approximationStart = state.points.at(first).source->waypoint->timestamp;
        const auto output = (roadGeometry || matched)
            ? RouteProvider::exportMeasurement(points, profiles, legs, approximationStart) : nullptr;
        const auto segment = output ? output->tracks.first()->segments.first().shared_ptr()
                                     : std::make_shared<Gpx::TrkSegment>();
        std::shared_ptr<const Gpx::TrkSegment> original;
        for (qsizetype i = first; i < end && !original; ++i)
            if (state.points.at(i).source)
                original = state.points.at(i).source->segment;
        if (original) {
            segment->name = original->name;
            if (!output) {
                copyExtensions(*original, *segment);
                segment->extensions.removeIf([](const auto &extension) {
                    return extension->name == QStringLiteral("route") || extension->name == QStringLiteral("types");
                });
            } else {
                for (const auto &extension : original->extensions)
                    if (extension->name != QStringLiteral("route") && extension->name != QStringLiteral("types"))
                        segment->extensions.append(extension);
                segment->attributes = original->attributes;
                segment->value = original->value;
            }
        }
        const auto controls = output ? output->routes.first().shared_ptr() : std::make_shared<Gpx::Route>();
        if (matched)
            controls->points.clear();
        for (qsizetype i = first; i < end; ++i) {
            const auto &point = state.points.at(i);
            // The native writer normalizes point extensions, so give it a separate copy.
            auto waypoint = point.source ? copyPoint(*point.source->waypoint) : std::make_shared<Gpx::WptPt>();
            waypoint->position = {point.location.y(), point.location.x()};
            if (!output) {
                segment->points.append(waypoint);
                continue;
            }
            if (matched) {
                const auto &indices = matched->approximationIndices;
                if (indices.size() != end - first || indices.at(i - first) >= segment->points.size())
                    return {};
                waypoint->removeExtension(QStringLiteral("profile"));
                waypoint->removeExtension(QStringLiteral("trkpt_idx"));
                auto index = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
                index->name = QStringLiteral("trkpt_idx");
                index->value = QString::number(indices.at(i - first));
                waypoint->addExtension(index);
                auto profile = std::make_shared<OsmAnd::GpxExtensions::GpxExtension>();
                profile->name = QStringLiteral("profile");
                profile->value = point.profile;
                waypoint->addExtension(profile);
                controls->points.append(waypoint);
                continue;
            }
            auto &control = controls->points[i - first];
            waypoint->removeExtension(QStringLiteral("profile"));
            waypoint->removeExtension(QStringLiteral("trkpt_idx"));
            waypoint->extensions.append(control->extensions);
            control = waypoint;
        }
        track->segments.append(segment);
        if (routed || matched)
            document->routes.append(controls);
        first = end;
    }
    document->tracks.append(track);
    return document;
}
