#pragma once

#include "imagery/StreetImageryTile.h"
#include "map/marker-artwork/MarkerArtwork.h"
#include "tracks/Tracks.h"
#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Map/MapMarkerBuilder.h>
#include <OsmAndCore/Map/MapMarkersCollection.h>
#include <OsmAndCore/SingleSkImage.h>
#include <OsmAndCore/Utilities.h>
#include <algorithm>
#include <cmath>
#include <memory>

namespace OsmAnd { class VectorLinesCollection; }

namespace MapRenderPrimitives {
// Core's Top alignment moves the image above its position. The painted
// place-pin point is two logical pixels above the bottom of its canvas.
inline OsmAnd::MapMarkerBuilder &anchorPlacePin(OsmAnd::MapMarkerBuilder &builder, qreal scale)
{
    return builder.setPinIconVerticalAlignment(OsmAnd::MapMarker::Top)
        .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
        .setPinIconOffset({0, qRound(2 * scale)});
}

template <typename Provider>
void removeSymbolsProvider(OsmAnd::IMapRenderer &renderer, std::shared_ptr<Provider> &provider)
{
    if (provider) {
        renderer.removeSymbolsProvider(provider);
        provider.reset();
    }
}

template <typename Pin>
OsmAnd::LatLon pinLocation(const Pin &pin)
{
    return {pin.location.y(), pin.location.x()};
}

inline OsmAnd::LatLon pinLocation(const StreetImagery::Picture &picture)
{
    return {picture.coordinate.latitude(), picture.coordinate.longitude()};
}

inline double pinHitDistanceSquared(const OsmAnd::PointI &position, const OsmAnd::PointI &tap,
                                    qreal scale, bool pointed)
{
    const double x = double(tap.x) - position.x;
    const double y = double(tap.y) - position.y;
    const double tipDistance = x * x + y * y;
    if (!pointed)
        return tipDistance;
    const double headY = y + (MarkerArtwork::PlacePinTipY - MarkerArtwork::PlacePinHeadY) * scale;
    return std::min(tipDistance, x * x + headY * headY);
}

template <typename Pin>
QList<Pin> pinsAt(OsmAnd::IMapRenderer &renderer, qreal scale,
                  const OsmAnd::PointI &point, const QList<Pin> &items, bool pointed = false)
{
    QList<Pin> matches;
    for (const auto &pin : items) {
        OsmAnd::PointI pixel;
        if (renderer.obtainScreenPointFromPosition(
                OsmAnd::Utilities::convertLatLonTo31(pinLocation(pin)), pixel, true)
            && pinHitDistanceSquared(pixel, point, scale, pointed) < std::pow(18 * scale, 2))
            matches.append(pin);
    }
    return matches;
}

template <typename Pin>
const Pin *nearestPin(OsmAnd::IMapRenderer &renderer, qreal scale,
                      const OsmAnd::PointI &point, const QList<Pin> &items, bool pointed = false)
{
    const Pin *closest = nullptr;
    auto nearestDistance = std::pow(18 * scale, 2);
    for (const auto &note : items) {
        OsmAnd::PointI pixel;
        if (!renderer.obtainScreenPointFromPosition(
                OsmAnd::Utilities::convertLatLonTo31(pinLocation(note)), pixel, true))
            continue;
        const double distance = pinHitDistanceSquared(pixel, point, scale, pointed);
        if (distance < nearestDistance) {
            nearestDistance = distance;
            closest = &note;
        }
    }
    return closest;
}

inline auto addBottomPin(const std::shared_ptr<OsmAnd::MapMarkersCollection> &collection,
                         int id, const QPointF &location, int order, const OsmAnd::SingleSkImage &icon,
                         qreal scale)
{
    const auto latitude = std::clamp(location.y(), -85.05112878, 85.05112878);
    OsmAnd::MapMarkerBuilder builder;
    anchorPlacePin(builder, scale);
    return builder.setMarkerId(id)
        .setPosition(OsmAnd::Utilities::convertLatLonTo31({latitude, location.x()}))
        .setBaseOrder(order)
        .setPinIcon(icon)
        .buildAndAddToCollection(collection);
}

template <typename Icon>
auto addCenteredPin(const std::shared_ptr<OsmAnd::MapMarkersCollection> &collection,
                    int id, const OsmAnd::PointI &position, int order, const Icon &icon,
                    bool updateAfterCreated = false)
{
    return OsmAnd::MapMarkerBuilder()
        .setMarkerId(id)
        .setPosition(position)
        .setBaseOrder(order)
        .setUpdateAfterCreated(updateAfterCreated)
        .setPinIcon(icon)
        .setPinIconVerticalAlignment(OsmAnd::MapMarker::CenterVertical)
        .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
        .buildAndAddToCollection(collection);
}

void addLine(qreal scale, const std::shared_ptr<OsmAnd::VectorLinesCollection> &collection,
             const QList<QPointF> &path, quint32 fill, quint32 outline, double width, int order,
             bool dashed = false, const QList<quint32> &colors = {}, bool arrows = false,
             const Tracks::Segment *track = nullptr, bool solidColors = false);
}
