#include <OsmAndCore/QtExtensions.h>

#include "AddressSearch.h"

#include <OsmAndCore/Data/Building.h>
#include <OsmAndCore/Data/ObfAddressSectionInfo.h>
#include <OsmAndCore/Data/Road.h>
#include <OsmAndCore/Data/Street.h>
#include <OsmAndCore/Data/StreetGroup.h>
#include <OsmAndCore/IObfsCollection.h>
#include <OsmAndCore/ObfDataInterface.h>
#include <OsmAndCore/RoadLocator.h>
#include <OsmAndCore/Search/AddressesByNameSearch.h>
#include <OsmAndCore/Search/ReverseGeocoder.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <OsmAndCore/Utilities.h>

#include <QCoreApplication>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QLocale>
#include <QSet>
#include <QtConcurrentRun>
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace AddressSearch {
const QRegularExpression addressSeparators(QStringLiteral(R"([\s,;]+)"));

OsmAnd::AreaI localBox(int radius, const OsmAnd::PointI &origin)
{
    constexpr auto edge = qint64(std::numeric_limits<int>::max());
    // The core helper narrows the *diameter* to int32, which overflows at
    // expanded radii (and sooner at high latitudes). Keep the arithmetic wide.
    const auto metersPerUnit = OsmAnd::Utilities::getMetersPerTileUnit(
        OsmAnd::ZoomLevel31, origin.y, 1);
    const auto halfSize = qint64(std::min(double(edge), radius / metersPerUnit));
    const auto clip = [edge](qint64 value) { return int(std::clamp(value, qint64(0), edge)); };
    return {clip(qint64(origin.y) - halfSize), clip(qint64(origin.x) - halfSize),
            clip(qint64(origin.y) + halfSize), clip(qint64(origin.x) + halfSize)};
}

QString regionFor(const OsmAnd::Address &address, const QList<std::shared_ptr<const OsmAnd::ObfFile>> &files)
{
    const auto info = address.obfSection->container.lock();
    if (!info)
        return {};
    for (const auto &file : files) {
        if (file->obfInfo == info)
            return QFileInfo(file->filePath).fileName();
    }
    return {};
}

namespace {
enum class HouseMatch { None, Interpolation, Partial, Exact };

struct MatchedHouse {
    HouseMatch match = HouseMatch::None;
    QString title;
    OsmAnd::PointI position;
};

MatchedHouse matchHouse(const OsmAnd::Building &building, const QString &number, const QString &language)
{
    const auto title = building.getName(language, false);
    if (number.compare(building.nativeName, Qt::CaseInsensitive) == 0
        || number.compare(title, Qt::CaseInsensitive) == 0)
        return {HouseMatch::Exact, title, building.position31};

    const auto integer = OsmAnd::Utilities::extractFirstInteger(number);
    if (integer > 0 && integer == OsmAnd::Utilities::extractFirstInteger(building.nativeName)
        && (number.startsWith(building.nativeName, Qt::CaseInsensitive)
            || building.nativeName.startsWith(number, Qt::CaseInsensitive)))
        return {HouseMatch::Partial, title, building.position31};

    const auto fraction = building.evaluateInterpolation(number);
    if (fraction >= 0) {
        const auto &start = building.position31;
        const auto &end = building.interpolationPosition31;
        const OsmAnd::PointI position(qRound(start.x + (double(end.x) - start.x) * fraction),
                                      qRound(start.y + (double(end.y) - start.y) * fraction));
        return {HouseMatch::Interpolation, number, position};
    }

    return {};
}

bool matchesAddressWord(const OsmAnd::Address &address, const OsmAnd::CollatorStringMatcher &matcher)
{
    return matcher.matches(address.nativeName)
        || std::any_of(address.localizedNames.cbegin(), address.localizedNames.cend(),
                       [&](const auto &name) { return matcher.matches(name); });
}

// SpatialTextSearch combines street tokens, their parent settlement, and an optional house number.
// The native index supplies the street candidates; each OBF street also carries its settlement.
template <typename AddResult>
void findStructuredAddresses(OsmAnd::ObfDataInterface &data, const QString &query, const QString &language,
                             const OsmAnd::AreaI &box, const OsmAnd::PointI &origin,
                             const std::shared_ptr<OsmAnd::SimpleQueryController> &controller,
                             const AddResult &add)
{
    static const QRegularExpression housePattern(QStringLiteral(R"(^\d+\p{L}?(?:-\d+\p{L}?)?$)"),
                                                  QRegularExpression::UseUnicodePropertiesOption);
    auto words = query.split(addressSeparators, Qt::SkipEmptyParts);
    if (words.size() < 2)
        return;

    QString number;
    const auto house = std::find_if(words.begin(), words.end(), [](const auto &word) {
        return housePattern.match(word).hasMatch();
    });
    if (house != words.end()) {
        number = *house;
        words.erase(house);
    }

    using Mode = OsmAnd::StringMatcherMode;
    words.removeDuplicates();
    std::vector<std::unique_ptr<const OsmAnd::CollatorStringMatcher>> matchers;
    for (const auto &word : words)
        matchers.push_back(std::make_unique<const OsmAnd::CollatorStringMatcher>(word, Mode::CHECK_STARTS_FROM_SPACE));

    QList<std::shared_ptr<const OsmAnd::Street>> streets;
    QSet<std::pair<const OsmAnd::ObfAddressSectionInfo *, uint32_t>> seen;
    const auto visit = [&](const std::shared_ptr<const OsmAnd::Address> &address) {
        if (address->addressType != OsmAnd::AddressType::Street)
            return false;
        auto street = std::static_pointer_cast<const OsmAnd::Street>(address);
        const auto key = std::pair(street->obfSection.get(), street->offset);
        if (seen.contains(key))
            return false;
        seen.insert(key);

        bool matchesStreet = false;
        bool matchesSettlement = false;
        for (const auto &matcher : matchers) {
            if (matchesAddressWord(*street, *matcher))
                matchesStreet = true;
            else if (matchesAddressWord(*street->streetGroup, *matcher))
                matchesSettlement = true;
            else
                return false;
        }
        if (!matchesStreet)
            return false;

        const auto title = street->getName(language, false);
        const auto settlement = street->streetGroup->getName(language, false);
        add(title, settlement, street->position31, street, matchesSettlement ? 1 : 0, false, QString{});
        if (!number.isEmpty())
            streets.append(std::move(street));
        return false;
    };

    for (const auto &word : words) {
        if (controller->isAborted())
            return;
        data.scanAddressesByName(word, Mode::CHECK_STARTS_FROM_SPACE, nullptr, &box,
                                 OsmAnd::fullObfAddressStreetGroupTypesMask(), true, false, visit, controller);
    }
    if (streets.isEmpty() || controller->isAborted())
        return;

    QHash<const OsmAnd::Street *, MatchedHouse> houses;
    data.loadBuildingsFromStreets(streets, nullptr, nullptr, [&](const auto &building) {
        auto match = matchHouse(*building, number, language);
        if (match.match == HouseMatch::None)
            return false;

        auto &best = houses[building->street.get()];
        if (match.match > best.match || (match.match == best.match
                && OsmAnd::Utilities::distance31(origin, match.position)
                    < OsmAnd::Utilities::distance31(origin, best.position)))
            best = std::move(match);
        return false;
    }, controller);

    for (const auto &street : streets) {
        const auto houseMatch = houses.constFind(street.get());
        if (houseMatch == houses.cend())
            continue;
        const auto streetName = street->getName(language, false);
        const auto settlement = street->streetGroup->getName(language, false);
        const auto identity = MapSearch::structuredHouseIdentity(streetName, houseMatch->title, settlement);
        add(houseMatch->title, MapSearch::tr("%1, %2").arg(streetName, settlement),
            houseMatch->position, nullptr, 1 + int(houseMatch->match), true, identity);
    }
}

}

namespace {
struct AddressPasses {
    const std::shared_ptr<const OsmAnd::IObfsCollection> &collection;
    const QString &query;
    const QString &language;
    const OsmAnd::PointI &origin;
    int searchRadius;
    const std::shared_ptr<OsmAnd::SimpleQueryController> &controller;
    const Add &add;

    template<typename AddAddress>
    void citiesByName(const std::optional<MapSearch::LastCity> &lastCity, const AddAddress &addAddress) const
    {
        const auto cities = OsmAnd::ObfAddressStreetGroupTypesMask().set(OsmAnd::ObfAddressStreetGroupType::CityOrTown);
        // SearchAddressByNameAPI searches for city/town blocks within five address radii.
        const auto box = localBox(std::min(20'000'000, 200'000 * (searchRadius / 10'000)), origin);
        const auto data = collection->obtainDataInterface(&box, OsmAnd::MinZoomLevel, OsmAnd::MaxZoomLevel,
                                                          OsmAnd::ObfDataTypesMask().set(OsmAnd::ObfDataType::Address));
        const auto files = lastCity ? collection->getObfFiles() : QList<std::shared_ptr<const OsmAnd::ObfFile>>{};
        const OsmAnd::CollatorStringMatcher nameMatcher(query, OsmAnd::StringMatcherMode::CHECK_STARTS_FROM_SPACE);
        data->loadStreetGroups(nullptr, &box, cities, [&](const auto &group) {
            if (lastCity) {
                if (group->id.id == lastCity->id && regionFor(*group, files) == lastCity->region)
                    addAddress(group);
            } else if (query.isEmpty() || nameMatcher.matches(group->nativeName)
                || std::any_of(group->localizedNames.cbegin(), group->localizedNames.cend(),
                               [&](const auto &name) { return nameMatcher.matches(name); }))
                addAddress(group);
            return false;
        }, controller);
    }

    template<typename AddAddress>
    void buildings(const MapSearch::AddressSources &addressSources,
                   const OsmAnd::AddressesByNameSearch::Criteria &criteria, const AddAddress &addAddress) const
    {
        const auto addressScope = addressSources.constFirst();
        QList<std::shared_ptr<const OsmAnd::Street>> streets;
        for (const auto &address : addressSources)
            streets.append(std::static_pointer_cast<const OsmAnd::Street>(address));
        const auto data = collection->obtainDataInterface(nullptr, OsmAnd::MinZoomLevel, OsmAnd::MaxZoomLevel,
                                                          OsmAnd::ObfDataTypesMask().set(OsmAnd::ObfDataType::Address));
        const OsmAnd::CollatorStringMatcher nameMatcher(query, criteria.matcherMode);
        const auto streetName = addressScope->getName(language, false);
        data->loadBuildingsFromStreets(streets, nullptr, nullptr, [&](const auto &building) {
            const auto match = matchHouse(*building, query, language);
            if (match.match != HouseMatch::None) {
                const auto settlement = building->street && building->street->streetGroup
                    ? building->street->streetGroup->getName(language, false) : QString{};
                const auto identity = MapSearch::structuredHouseIdentity(streetName, match.title, settlement);
                add(match.title, streetName, match.position, nullptr, 0, -1, true, identity);
            } else if (matchesAddressWord(*building, nameMatcher))
                addAddress(building);
            return false;
        }, controller);
    }
};
}

void find(const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
          const QString &query, const QString &language, const OsmAnd::PointI &origin,
          int searchRadius, MapSearch::AddressMode addressMode,
          const MapSearch::AddressSources &addressSources,
          const std::optional<MapSearch::LastCity> &lastCity, bool nearestCities,
          const std::shared_ptr<OsmAnd::SimpleQueryController> &controller, const Add &add)
{
    const auto addressScope = addressSources.isEmpty() ? nullptr : addressSources.constFirst();
    const auto addAddress = [&](const std::shared_ptr<const OsmAnd::Address> &address) {
        QString detail = MapSearch::tr("Place");
        std::shared_ptr<const OsmAnd::Address> next;
        if (address->addressType == OsmAnd::AddressType::StreetGroup) {
            const auto &group = static_cast<const OsmAnd::StreetGroup &>(*address);
            detail = group.type == OsmAnd::ObfAddressStreetGroupSubtype::Postcode
                ? MapSearch::tr("Postcode") : MapSearch::tr("Settlement");
            if (addressMode != MapSearch::Everywhere)
                next = address;
        } else if (address->addressType == OsmAnd::AddressType::Street) {
            const auto &street = static_cast<const OsmAnd::Street &>(*address);
            detail = street.streetGroup->getName(language, false);
            if (addressScope && addressScope->addressType == OsmAnd::AddressType::Street)
                detail = MapSearch::tr("Intersection with %1").arg(addressScope->getName(language, false));
            else if (addressMode != MapSearch::Everywhere)
                next = address;
        } else if (address->addressType == OsmAnd::AddressType::Building) {
            const auto &building = static_cast<const OsmAnd::Building &>(*address);
            if (building.street)
                detail = building.street->getName(language, false);
        }
        int nameMatches = 0;
        for (const auto &word : query.split(addressSeparators, Qt::SkipEmptyParts)) {
            const OsmAnd::CollatorStringMatcher matcher(word, OsmAnd::StringMatcherMode::CHECK_STARTS_FROM_SPACE);
            if (matchesAddressWord(*address, matcher))
                ++nameMatches;
        }
        add(address->getName(language, false), detail, address->position31, std::move(next),
            0, nameMatches,
            address->addressType == OsmAnd::AddressType::Building
                && static_cast<const OsmAnd::Building &>(*address).street != nullptr, {});
    };

    using GroupType = OsmAnd::ObfAddressStreetGroupType;
    const AddressPasses passes{collection, query, language, origin, searchRadius, controller, add};
    if (!addressScope && (nearestCities || addressMode == MapSearch::City || lastCity)) {
        passes.citiesByName(lastCity, addAddress);
        return;
    }

    OsmAnd::AddressesByNameSearch::Criteria criteria;
    criteria.name = query;
    if (!addressScope) {
        const auto box = localBox(std::min(20'000'000, 200'000 * (searchRadius / 10'000)), origin);
        criteria.bbox31 = box;
        criteria.obfInfoAreaFilter = box;
    }
    if (!addressScope && query.contains(addressSeparators)
        && (addressMode == MapSearch::Everywhere || addressMode == MapSearch::Address)) {
        const auto box = localBox(std::min(20'000'000, 400'000 * (searchRadius / 10'000)), origin);
        const auto data = collection->obtainDataInterface(&box, OsmAnd::MinZoomLevel, OsmAnd::MaxZoomLevel,
                                                          OsmAnd::ObfDataTypesMask().set(OsmAnd::ObfDataType::Address));
        findStructuredAddresses(*data, query, language, box, origin, controller,
                                [&](QString title, QString detail, const auto &position,
                                    const std::shared_ptr<const OsmAnd::Address> &street, int rank,
                                    bool buildingAddress, const QString &navigationAddress) {
            add(std::move(title), std::move(detail), position,
                addressMode == MapSearch::Address ? street : nullptr, rank, -1, buildingAddress,
                navigationAddress);
        });
    }
    if (addressScope && addressScope->addressType == OsmAnd::AddressType::Street
        && !query.isEmpty() && query.front().isDigit()) {
        passes.buildings(addressSources, criteria, addAddress);
        return;
    }

    if (!addressScope && addressMode == MapSearch::Postcode) {
        criteria.streetGroupTypesMask = OsmAnd::ObfAddressStreetGroupTypesMask().set(GroupType::Postcode);
        criteria.includeStreets = false;
    }
    const OsmAnd::AddressesByNameSearch search(collection);
    const auto run = [&] {
        search.performSearch(criteria, [&](const auto &, const auto &entry) {
            addAddress(static_cast<const OsmAnd::AddressesByNameSearch::ResultEntry &>(entry).address);
        }, controller);
    };
    if (addressSources.isEmpty()) {
        run();
    } else {
        for (const auto &address : addressSources) {
            if (controller->isAborted())
                break;
            criteria.addressFilter = address;
            run();
        }
    }
}

namespace {
QString reverseGeocodedAddress(const QPointF &location,
                               const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
                               const QString &language)
{
    if (!collection || !std::isfinite(location.x()) || !std::isfinite(location.y())
        || qAbs(location.x()) > 180 || qAbs(location.y()) > 90)
        return {};
    OsmAnd::ReverseGeocoder geocoder(collection, std::make_shared<OsmAnd::RoadLocator>(collection));
    OsmAnd::ReverseGeocoder::Criteria criteria;
    criteria.latLon = OsmAnd::LatLon(location.y(), location.x());
    const auto result = geocoder.performSearch(criteria);
    if (!result)
        return {};
    QStringList parts;
    auto street = result->street ? result->street->getName(language, true) : result->streetName;
    if (result->building) {
        const auto building = result->buildingInterpolation.isEmpty()
            ? result->building->getName(language, true) : result->buildingInterpolation;
        if (!building.isEmpty())
            street = (street + QLatin1Char(' ') + building).trimmed();
    }
    if (!street.isEmpty())
        parts.append(street);
    if (result->streetGroup) {
        const auto city = result->streetGroup->getName(language, true);
        if (!city.isEmpty())
            parts.append(city);
    }
    if (parts.isEmpty() && result->road) {
        const auto roadName = result->road->getName(language, true);
        const auto roadRef = result->road->getRef(language, true);
        if (!roadName.isEmpty())
            parts.append(roadName);
        if (!roadRef.isEmpty())
            parts.append(roadRef);
    }
    auto address = parts.join(QStringLiteral(", "));
    if (!address.isEmpty() && result->getDistance() > 100)
        address = QCoreApplication::translate("MapSearch", "Near %1").arg(address);
    return address;
}
}

void lookupAddress(QObject *owner, const QPointF &location,
                   const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
                   std::function<void(const QString &)> completion)
{
    const auto language = QLocale().bcp47Name().section(QLatin1Char('-'), 0, 0);
    auto *watcher = new QFutureWatcher<QString>(owner);
    QObject::connect(watcher, &QFutureWatcherBase::finished, owner,
                     [watcher, completion = std::move(completion)] {
        const auto address = watcher->result();
        watcher->deleteLater();
        completion(address);
    });
    watcher->setFuture(QtConcurrent::run([collection, location, language] {
        return reverseGeocodedAddress(location, collection, language);
    }));
}
}
