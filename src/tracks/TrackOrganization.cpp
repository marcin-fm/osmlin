#include <OsmAndCore/QtExtensions.h>

#include "TrackOrganization.h"

#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/Data/ObfInfo.h>
#include <OsmAndCore/Data/ObfReader.h>
#include <OsmAndCore/Data/StreetGroup.h>
#include <OsmAndCore/IObfsCollection.h>
#include <OsmAndCore/ObfDataInterface.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <OsmAndCore/Utilities.h>

#include <QCoreApplication>
#include <QHash>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
constexpr TrackOrganization::Range ranges[] = {
    {"LENGTH", "distance", QT_TRANSLATE_NOOP("TrackOrganization", "Length"), "km", .001, 50.5},
    {"DURATION", "duration", QT_TRANSLATE_NOOP("TrackOrganization", "Duration"), "min", 1.0 / 60000, 30.5},
    {"MAX_ALTITUDE", "maxElevation", QT_TRANSLATE_NOOP("TrackOrganization", "Maximum altitude"), "m", 1, 500.5},
    {"TIME_IN_MOTION", "movingMillis", QT_TRANSLATE_NOOP("TrackOrganization", "Moving time"), "min", 1.0 / 60000, 30.5},
    {"MAX_SPEED", "maxSpeed", QT_TRANSLATE_NOOP("TrackOrganization", "Maximum speed"), "km/h", 3.6, 25.5},
    {"AVG_SPEED", "avgSpeed", QT_TRANSLATE_NOOP("TrackOrganization", "Average speed"), "km/h", 3.6, 25.5},
    {"AVG_ALTITUDE", "avgElevation", QT_TRANSLATE_NOOP("TrackOrganization", "Average altitude"), "m", 1, 500.5},
    {"UPHILL", "elevationGain", QT_TRANSLATE_NOOP("TrackOrganization", "Uphill"), "m", 1, 500.5},
    {"DOWNHILL", "elevationLoss", QT_TRANSLATE_NOOP("TrackOrganization", "Downhill"), "m", 1, 500.5},
    {"SENSOR_SPEED_MAX", "maxSensorSpeed", QT_TRANSLATE_NOOP("TrackOrganization", "Maximum sensor speed"), "km/h", 3.6, 25.5},
    {"SENSOR_SPEED_AVG", "avgSensorSpeed", QT_TRANSLATE_NOOP("TrackOrganization", "Average sensor speed"), "km/h", 3.6, 25.5},
    {"HEART_RATE_MAX", "maxHeartRate", QT_TRANSLATE_NOOP("TrackOrganization", "Maximum heart rate"), "bpm", 1, 10.5},
    {"HEART_RATE_AVG", "avgHeartRate", QT_TRANSLATE_NOOP("TrackOrganization", "Average heart rate"), "bpm", 1, 10.5},
    {"CADENCE_MAX", "maxCadence", QT_TRANSLATE_NOOP("TrackOrganization", "Maximum cadence"), "rpm", 1, 15},
    {"CADENCE_AVG", "avgCadence", QT_TRANSLATE_NOOP("TrackOrganization", "Average cadence"), "rpm", 1, 15},
    {"POWER_MAX", "maxPower", QT_TRANSLATE_NOOP("TrackOrganization", "Maximum power"), "W", 1, 55},
    {"POWER_AVG", "avgPower", QT_TRANSLATE_NOOP("TrackOrganization", "Average power"), "W", 1, 55},
    {"TEMP_MAX", "maxTemperature", QT_TRANSLATE_NOOP("TrackOrganization", "Maximum temperature"), "°C", 1, 5.5},
    {"TEMP_AVG", "avgTemperature", QT_TRANSLATE_NOOP("TrackOrganization", "Average temperature"), "°C", 1, 5.5},
};

// City.CityType radii are used in OsmAndContextImpl to weight candidate distance.
struct SettlementType {
    const char *name;
    int radius;
};
constexpr SettlementType settlementTypes[] = {
    {"city", 10000}, {"town", 4000}, {"village", 1300}, {"hamlet", 1000},
    {"suburb", 1500}, {"boundary", 1000}, {"postcode", 500}, {"borough", 2000},
    {"district", 1000}, {"neighbourhood", 500}, {"census", 2000},
};

struct Settlement {
    QString name;
    OsmAnd::PointI position;
    OsmAnd::AreaI bounds;
    int radius;
};

constexpr int settlementSearchRadius = 50'000;

int settlementTileX(double longitude)
{
    const double position = (std::clamp(longitude, -180.0, 180.0) + 180.0) / 360.0;
    return int(std::min(position * (qint64{1} << 31), double(std::numeric_limits<int>::max())));
}

OsmAnd::AreaI addressSearchBox(const QGeoCoordinate &start)
{
    // MapUtils.calculate31BboxUsingRhumb: the corners are 50 km along NW and SE.
    constexpr double mercatorLatitude = 85.0511;
    constexpr double earthRadius = 6'378'137;
    const double latitude = qDegreesToRadians(std::clamp(start.latitude(), -mercatorLatitude, mercatorLatitude));
    const double distance = settlementSearchRadius / earthRadius;
    const auto corner = [&](double azimuth) {
        const double bearing = qDegreesToRadians(azimuth);
        const double deltaLatitude = distance * std::cos(bearing);
        const double nextLatitude = latitude + deltaLatitude;
        const double deltaPsi = std::asinh(std::tan(nextLatitude)) - std::asinh(std::tan(latitude));
        const double q = deltaLatitude / deltaPsi;
        const double longitude = start.longitude() + qRadiansToDegrees(distance * std::sin(bearing) / q);
        return OsmAnd::PointI(settlementTileX(longitude), OsmAnd::Utilities::get31TileNumberY(
            std::clamp(qRadiansToDegrees(nextLatitude), -mercatorLatitude, mercatorLatitude)));
    };
    return {corner(315), corner(135)};
}

QList<Settlement> addressSettlements(const std::shared_ptr<const OsmAnd::ObfReader> &reader,
                                     const std::shared_ptr<OsmAnd::SimpleQueryController> &controller)
{
    QList<Settlement> result;
    OsmAnd::ObfDataInterface address({reader});
    const auto mask = OsmAnd::ObfAddressStreetGroupTypesMask().set(OsmAnd::ObfAddressStreetGroupType::CityOrTown);
    address.loadStreetGroups(nullptr, nullptr, mask, [&](const auto &city) {
        const auto &boundary = city->bbox31;
        const auto bounds = boundary.size() >= 4
            ? OsmAnd::AreaI(boundary[1], boundary[0], boundary[3], boundary[2])
            : OsmAnd::AreaI(city->position31, city->position31);
        const auto type = static_cast<int>(city->type);
        const int radius = type >= 0 && type < static_cast<int>(std::size(settlementTypes))
            ? settlementTypes[type].radius : 1000;
        result.append({city->nativeName, city->position31, bounds, radius});
        return false;
    }, controller);
    return result;
}
}

const TrackOrganization::Range *TrackOrganization::range(const QString &type)
{
    for (const auto &range : ranges) {
        if (type == QLatin1StringView(range.type))
            return &range;
    }
    return nullptr;
}

QString TrackOrganization::unitLabel(const Range &range)
{
    return QCoreApplication::translate("TrackOrganization", range.unit);
}

QVariantList TrackOrganization::options()
{
    QVariantList result;
    const auto append = [&result](const char *type, const char *label, double scale = 0,
                                  double size = 0, const QString &unit = {}) {
        result.append(QVariantMap{
            {"type", QString::fromLatin1(type)},
            {"label", QCoreApplication::translate("TrackOrganization", label)},
            {"scale", scale}, {"size", size}, {"unit", unit}});
    };
    append("", QT_TRANSLATE_NOOP("TrackOrganization", "None"));
    append("ACTIVITY", QT_TRANSLATE_NOOP("TrackOrganization", "Activity"));
    append("YEAR_OF_CREATION", QT_TRANSLATE_NOOP("TrackOrganization", "Year of creation"));
    append("MONTH_AND_YEAR", QT_TRANSLATE_NOOP("TrackOrganization", "Month and year"));
    append("NEAREST_CITY", QT_TRANSLATE_NOOP("TrackOrganization", "Nearest city"));
    for (const auto &range : ranges)
        append(range.type, range.label, range.displayScale, range.defaultStep, unitLabel(range));
    return result;
}

bool TrackOrganization::isSupported(const QJsonObject &parameters)
{
    const auto type = parameters.value(QStringLiteral("type")).toString();
    if (type == u"ACTIVITY" || type == u"YEAR_OF_CREATION" || type == u"MONTH_AND_YEAR"
        || type == u"NEAREST_CITY")
        return true;
    if (!range(type))
        return false;
    const auto step = parameters.value(QStringLiteral("stepSize")).toDouble();
    return std::isfinite(step) && step > 0;
}

QHash<QGeoCoordinate, QString> TrackOrganization::nearestCities(
    const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
    const QSet<QGeoCoordinate> &starts,
    const std::shared_ptr<OsmAnd::SimpleQueryController> &controller)
{
    const auto addresses = OsmAnd::ObfDataTypesMask().set(OsmAnd::ObfDataType::Address);
    const auto pois = OsmAnd::ObfDataTypesMask().set(OsmAnd::ObfDataType::POI);
    const auto addressData = collection->obtainDataInterface(nullptr, OsmAnd::MinZoomLevel,
                                                             OsmAnd::MaxZoomLevel, addresses);
    const auto poiCategories = [] {
        QStringList types;
        for (const auto &type : settlementTypes)
            types.append(QString::fromLatin1(type.name));
        return QHash<QString, QStringList>{{QStringLiteral("administrative"), types}};
    }();
    QHash<const OsmAnd::ObfReader *, QList<Settlement>> cityIndex;
    QHash<QGeoCoordinate, QString> result;
    for (const auto &start : starts) {
        if (controller->isAborted())
            break;
        const auto box = addressSearchBox(start);
        double bestScore = std::numeric_limits<double>::infinity();
        QString bestName;
        const auto consider = [&](const QString &name, const OsmAnd::PointI &point, int radius) {
            if (name.isEmpty())
                return;
            const auto location = OsmAnd::Utilities::convert31ToLatLon(point);
            const double score = start.distanceTo({location.latitude, location.longitude}) / radius;
            if (score < bestScore || (score == bestScore && name < bestName)) {
                bestScore = score;
                bestName = name;
            }
        };
        bool hasAddressCoverage = false;
        if (addressData) {
            for (const auto &reader : addressData->obfReaders) {
                const auto info = reader->obtainInfo();
                if (!info || !info->containsDataFor(&box, OsmAnd::MinZoomLevel, OsmAnd::MaxZoomLevel, addresses))
                    continue;
                hasAddressCoverage = true;
                auto cached = cityIndex.constFind(reader.get());
                if (cached == cityIndex.cend())
                    cached = cityIndex.insert(reader.get(), addressSettlements(reader, controller));
                for (const auto &city : *cached) {
                    if (box.intersects(city.bounds))
                        consider(city.name, city.position, city.radius);
                }
            }
        }
        if (!hasAddressCoverage && !controller->isAborted()) {
            const OsmAnd::PointI origin(settlementTileX(start.longitude()),
                                        OsmAnd::Utilities::get31TileNumberY(start.latitude()));
            const auto area = OsmAnd::Utilities::boundingBox31FromAreaInMeters(settlementSearchRadius, origin);
            const auto clip = [](qint64 value) {
                return int(std::clamp(value, qint64(0), qint64(std::numeric_limits<int>::max())));
            };
            const OsmAnd::AreaI poiBox(clip(area.top()), clip(area.left()), clip(area.bottom()), clip(area.right()));
            const auto data = collection->obtainDataInterface(&poiBox, OsmAnd::MinZoomLevel, OsmAnd::MaxZoomLevel, pois);
            if (data) {
                data->loadAmenities(nullptr, &poiBox, nullptr, OsmAnd::InvalidZoomLevel, &poiCategories,
                                    nullptr, [&](const auto &amenity) {
                    for (const auto &category : amenity->getDecodedCategories()) {
                        if (category.category != u"administrative")
                            continue;
                        const auto type = std::find_if(std::begin(settlementTypes), std::end(settlementTypes),
                            [&](const auto &type) { return category.subcategory == QLatin1StringView(type.name); });
                        if (type != std::end(settlementTypes))
                            consider(amenity->nativeName, amenity->position31, type->radius);
                    }
                    return false;
                }, controller);
            }
        }
        result.insert(start, bestName);
    }
    return result;
}
