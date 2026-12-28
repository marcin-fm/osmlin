#include <OsmAndCore/QtExtensions.h>
#include "NativeRouteData.h"
#include "routing/RouteGeometry.h"
#include <QDataStream>
#include <QIODevice>
#include <routePlannerFrontEnd.h>

namespace {
// Only the fields consumed by RouteGpxExporter survive a measurement.
// Keep native type IDs local to their original region across mixed legs.
template<class T>
QList<T> toQtList(const std::vector<T> &values)
{
    return {values.begin(), values.end()};
}

template<class T>
void readList(QDataStream &in, std::vector<T> &target)
{
    QList<T> values;
    in >> values;
    target.assign(values.begin(), values.end());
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

void writeRoad(QDataStream &out, RouteDataObject &road)
{
    out << qint64(road.id) << toQtList(road.types) << toQtList(road.pointsX) << toQtList(road.pointsY)
        << toQtList(road.calculateHeightArray());
    for (const auto *rows : {&road.pointTypes, &road.pointNameTypes}) {
        out << quint32(rows->size());
        for (const auto &row : *rows)
            out << toQtList(row);
    }
    out << quint32(road.pointNames.size());
    for (const auto &row : road.pointNames) {
        out << quint32(row.size());
        for (const auto &name : row)
            out << QByteArray::fromStdString(name);
    }
    out << quint32(road.namesIds.size());
    for (const auto &[key, value] : road.namesIds)
        out << key << value;
    out << quint32(road.names.size());
    for (const auto &[key, value] : road.names)
        out << key << QByteArray::fromStdString(value);
}

void readRoad(QDataStream &in, RouteDataObject &road)
{
    qint64 id = 0;
    in >> id;
    road.id = id;
    readList(in, road.types);
    readList(in, road.pointsX);
    readList(in, road.pointsY);
    readList(in, road.heightDistanceArray);
    for (auto *rows : {&road.pointTypes, &road.pointNameTypes})
        for (auto n = count(in); n && !in.status(); --n)
            readList(in, rows->emplace_back());
    QByteArray text;
    for (auto n = count(in); n && !in.status(); --n) {
        auto &row = road.pointNames.emplace_back();
        for (auto m = count(in); m && !in.status(); --m) {
            in >> text;
            row.push_back(text.toStdString());
        }
    }
    for (auto n = count(in); n && !in.status(); --n) {
        auto &entry = road.namesIds.emplace_back();
        in >> entry.first >> entry.second;
    }
    for (auto n = count(in); n && !in.status(); --n) {
        int key = 0;
        in >> key >> text;
        road.names[key] = text.toStdString();
    }
}

std::shared_ptr<RoutingIndex> readRegion(QDataStream &in)
{
    auto region = std::make_shared<RoutingIndex>();
    in >> region->nameTypeRule >> region->refTypeRule;
    for (auto n = count(in); n && !in.status(); --n) {
        QByteArray tag, value;
        in >> tag >> value;
        region->routeEncodingRules.emplace_back(tag.toStdString(), value.toStdString());
    }
    return region;
}
}

void NativeRouteData::writeGeometry(QDataStream &out, const RouteProvider::Route &route)
{
    if (!route.geometry) {
        out << quint32(0);
        return;
    }
    QHash<const RoutingIndex *, int> regions;
    out << quint32(route.geometry->segments.size());
    for (const auto &segment : route.geometry->segments) {
        const auto *region = segment->object->region.get();
        out << regions.value(region, regions.size());
        if (!regions.contains(region)) {
            regions.insert(region, regions.size());
            out << region->nameTypeRule << region->refTypeRule << quint32(region->routeEncodingRules.size());
            for (const auto &rule : region->routeEncodingRules)
                out << QByteArray::fromStdString(rule.getTag()) << QByteArray::fromStdString(rule.getValue());
        }
        writeRoad(out, *segment->object);
        out << segment->getStartPointIndex() << segment->getEndPointIndex()
            << segment->segmentTime << segment->segmentSpeed << bool(segment->turnType);
        if (const auto &turn = segment->turnType)
            out << turn->getValue() << turn->getExitOut() << turn->getTurnAngle()
                << turn->isSkipToSpeak() << toQtList(turn->getLanes());
    }
}

void NativeRouteData::readGeometry(QDataStream &in, RouteProvider::Route &route)
{
    QList<std::shared_ptr<RoutingIndex>> regions;
    auto geometry = std::make_shared<RouteProvider::RouteGeometry>();
    for (auto n = count(in); n && !in.status(); --n) {
        int index = 0, first = 0, last = 0;
        in >> index;
        if (index == regions.size())
            regions.append(readRegion(in));
        if (index < 0 || index >= regions.size()) {
            in.setStatus(QDataStream::ReadCorruptData);
            return;
        }
        auto road = std::make_shared<RouteDataObject>(regions.at(index));
        readRoad(in, *road);
        in >> first >> last;
        if (in.status() || first < 0 || last < 0 || road->pointsX.size() != road->pointsY.size()
            || size_t(std::max(first, last)) >= road->pointsX.size()) {
            in.setStatus(QDataStream::ReadCorruptData);
            return;
        }
        auto segment = std::make_shared<RouteSegmentResult>(road, first, last);
        bool turn = false;
        in >> segment->segmentTime >> segment->segmentSpeed >> turn;
        if (turn) {
            int value = 0, exit = 0;
            float angle = 0;
            bool skip = false;
            std::vector<int> lanes;
            in >> value >> exit >> angle >> skip;
            readList(in, lanes);
            segment->turnType = std::make_shared<TurnType>(value, exit, angle, skip, lanes, false, false);
        }
        geometry->segments.push_back(segment);
    }
    if (!geometry->segments.empty())
        route.geometry = geometry;
}
