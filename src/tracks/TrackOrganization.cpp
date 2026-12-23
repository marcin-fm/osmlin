#include <OsmAndCore/QtExtensions.h>

#include "TrackOrganization.h"
#include "TrackActivity.h"

#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/Data/ObfInfo.h>
#include <OsmAndCore/Data/ObfReader.h>
#include <OsmAndCore/Data/StreetGroup.h>
#include <OsmAndCore/IObfsCollection.h>
#include <OsmAndCore/ObfDataInterface.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <OsmAndCore/Utilities.h>

#include <QHash>
#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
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

TrackOrganization::Group TrackOrganization::groupFor(const QVariantMap &organization,
                                                       const QString &activity, const QString &city,
                                                       qint64 created, qint64 modified,
                                                       const QVariantMap &overview)
{
    const auto type = organization.value(QStringLiteral("type")).toString();
    if (type == u"ACTIVITY") {
        const auto label = TrackActivity::label(activity);
        return label.isEmpty() ? Group{QStringLiteral("-"), QCoreApplication::translate("TrackList", "None")} : Group{activity, label};
    }
    if (type == u"NEAREST_CITY")
        return city.isEmpty() ? Group{QStringLiteral("-"), QCoreApplication::translate("TrackList", "None")} : Group{city, city};
    if (type == u"YEAR_OF_CREATION" || type == u"MONTH_AND_YEAR") {
        const auto date = QDateTime::fromMSecsSinceEpoch(created > 0 ? created : modified).date();
        const auto start = QDate(date.year(), type == u"YEAR_OF_CREATION" ? 1 : date.month(), 1);
        if (!start.isValid())
            return {QStringLiteral("-"), QCoreApplication::translate("TrackList", "No date")};
        const auto label = type == u"YEAR_OF_CREATION" ? QString::number(start.year())
            : QLocale().toString(start, QStringLiteral("MMMM yyyy"));
        return {start.toString(Qt::ISODate), label, double(start.toJulianDay())};
    }
    const auto *selectedRange = range(type);
    if (!selectedRange)
        return {};
    double value = overview.value(QString::fromLatin1(selectedRange->field)).toDouble();
    if (type == u"DURATION")
        value *= 1000;
    if (type == u"MAX_ALTITUDE")
        value = std::max(-100.0, value);
    const double step = organization.value(QStringLiteral("stepSize")).toDouble();
    const double start = std::floor(value / step) * step;
    const double end = start + step;
    if (!std::isfinite(start) || !std::isfinite(end) || end <= start)
        return {};
    const QLocale locale;
    return {QString::number(start, 'g', 17), QCoreApplication::translate("TrackList", "%1–%2 %3").arg(
        locale.toString(start * selectedRange->displayScale, 'g', 8),
        locale.toString(end * selectedRange->displayScale, 'g', 8),
        unitLabel(*selectedRange)), start};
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
