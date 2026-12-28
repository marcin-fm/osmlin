#include <OsmAndCore/QtExtensions.h>

#include "PlaceSearch.h"
#include "search/AddressSearch.h"
#include "search/poi-interpretation/PoiInterpretation.h"
#include "search/PoiAdditionalNames.h"
#include "search/PoiTypePhrase.h"

#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/Search/AmenitiesByNameSearch.h>
#include <OsmAndCore/Search/AmenitiesInAreaSearch.h>
#include <OsmAndCore/CollatorStringMatcher.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <OsmAndCore/Utilities.h>

#include <QCollator>
#include <QDateTime>
#include <algorithm>
#include <cmath>

namespace {
constexpr qsizetype maxResults = 80;
constexpr qsizetype nearestCityLimit = 15;
using AddressSearch::addressSeparators;
using AddressSearch::localBox;
}

namespace PlaceSearch {

QString poiTitle(QString key)
{
    if (key == QStringLiteral("sustenance"))
        return MapSearch::tr("Food and drink");
    if (key == QStringLiteral("shop"))
        return MapSearch::tr("Shopping");
    if (key == QStringLiteral("cafe_and_restaurant"))
        return MapSearch::tr("Cafés and restaurants");
    if (key == QStringLiteral("accomodation"))
        return MapSearch::tr("Accommodation");
    if (key == QStringLiteral("osmwiki") || key == QStringLiteral("wiki_place"))
        return MapSearch::tr("Wikipedia");
    key.replace(QLatin1Char('_'), QLatin1Char(' '));
    if (!key.isEmpty())
        key.front() = key.front().toUpper();
    return key;
}

bool matchesPoi(const OsmAnd::Amenity &poi, bool checkName,
                const QString &name, const PoiConditions &conditions, const QDateTime &now)
{
    const auto remaining = checkName ? poiRemainingName(name, poi.getDecodedValues()) : QString{};
    const auto categories = poi.getDecodedCategories();
    const auto typeName = categories.isEmpty() ? QString() : poiTypePhrase(categories.first().subcategory);
    const bool matchesName = remaining.isEmpty() || PoiInterpretation::matchesName(poi, remaining, typeName);
    return matchesName && conditions.matches(poi, now);
}

namespace {
struct AmenitySearch {
    const std::shared_ptr<const OsmAnd::IObfsCollection> &collection;
    const std::shared_ptr<OsmAnd::SimpleQueryController> &controller;
    const QString &query;
    const OsmAnd::PointI &origin;
    int searchRadius;

    template<typename AddPoi>
    void byName(const OsmAnd::AreaI &box, const PoiCategories *categories, const AddPoi &addPoi) const
    {
        OsmAnd::AmenitiesByNameSearch::Criteria criteria;
        criteria.name = query;
        criteria.xy31 = origin;
        criteria.bbox31 = box;
        criteria.obfInfoAreaFilter = box;
        if (categories)
            criteria.categoriesFilter = *categories;
        OsmAnd::AmenitiesByNameSearch(collection).performSearch(criteria, [&](const auto &, const auto &entry) {
            addPoi(*static_cast<const OsmAnd::AmenitiesByNameSearch::ResultEntry &>(entry).amenity);
        }, controller);
    }

    template<typename AddPoi>
    void byCategory(const PoiCategories &categories, const AddPoi &addPoi) const
    {
        // SearchAmenityByTypeAPI starts with a 10 km search around the map center.
        const auto box = localBox(searchRadius, origin);
        if (!query.isEmpty())
            return byName(box, &categories, addPoi);
        OsmAnd::AmenitiesInAreaSearch::Criteria criteria;
        criteria.bbox31 = box;
        criteria.obfInfoAreaFilter = box;
        criteria.categoriesFilter = categories;
        OsmAnd::AmenitiesInAreaSearch(collection).performSearch(criteria, [&](const auto &, const auto &entry) {
            addPoi(*static_cast<const OsmAnd::AmenitiesInAreaSearch::ResultEntry &>(entry).amenity);
        }, controller);
    }
};
}

QList<MapSearch::Result> find(const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
                              const QString &query, const QPointF &center, const QString &language,
                              const PoiCategories &categoryFilter, const QString &savedName,
                              const PoiConditions &conditions, int searchRadius,
                              MapSearch::AddressMode addressMode,
                              const MapSearch::AddressSources &addressSources,
                              const std::optional<MapSearch::LastCity> &lastCity,
                              bool endsWithWordSeparator,
                              const std::shared_ptr<OsmAnd::SimpleQueryController> &controller)
{
    QList<MapSearch::Result> results;
    const auto location = lastCity ? lastCity->location : center;
    const auto origin = OsmAnd::Utilities::convertLatLonTo31({location.y(), location.x()});
    const auto addressScope = addressSources.isEmpty() ? nullptr : addressSources.constFirst();
    const bool nearestCities = addressMode == MapSearch::Address && query.isEmpty() && !addressScope;
    const auto words = query.split(addressSeparators, Qt::SkipEmptyParts);
    const bool firstWordComplete = words.size() > 1 || endsWithWordSeparator;
    const auto limit = nearestCities ? nearestCityLimit : maxResults;
    QCollator collator;
    collator.setNumericMode(true);
    const bool sortByName = addressScope || addressMode == MapSearch::City || addressMode == MapSearch::Postcode;
    const auto compare = [&](const auto &left, const auto &right) {
        return sortByName ? collator.compare(left.title, right.title) < 0 : left.comesBefore(right);
    };
    const auto add = [&](QString title, QString detail, const OsmAnd::PointI &coordinate,
                         std::shared_ptr<const OsmAnd::Address> address = nullptr, bool wikipedia = false,
                         int addressMatch = 0, QVariantMap osmPoi = {},
                         MapSearch::Result::Source source = MapSearch::Result::Source::Address,
                         int nameMatches = -1, bool buildingAddress = false,
                         QString poiCategoryKey = {}, QString poiSubtypeKey = {}, QString alternateName = {},
                         qint64 poiRawId = -1, std::optional<quint64> poiObjectId = std::nullopt,
                         QString navigationAddress = {}) {
        if (title.isEmpty())
            return;

        const auto placeLocation = OsmAnd::Utilities::convert31ToLatLon(coordinate);
        const QPointF point(placeLocation.longitude, placeLocation.latitude);
        const auto duplicate = std::find_if(results.begin(), results.end(), [&](const auto &result) {
            return result.sameSourcePlace(source, point, title, poiCategoryKey, poiSubtypeKey, poiObjectId)
                && (source != MapSearch::Result::Source::Address || navigationAddress.isEmpty()
                    || result.navigationAddress.isEmpty() || result.navigationAddress == navigationAddress);
        });
        if (duplicate != results.end()) {
            // Copies of a city in an OBF may contain different streets (or no streets).
            if (address && !duplicate->addressSources.contains(address))
                duplicate->addressSources.append(std::move(address));
            duplicate->wikipedia |= wikipedia;
            if (duplicate->osmPoi.isEmpty())
                duplicate->osmPoi = std::move(osmPoi);
            if (duplicate->alternateName.isEmpty())
                duplicate->alternateName = std::move(alternateName);
            if (duplicate->poiRawId < 0)
                duplicate->poiRawId = poiRawId;
            if (buildingAddress && duplicate->shareAddress.isEmpty())
                duplicate->shareAddress = MapSearch::tr("%1 %2").arg(title, detail).trimmed();
            if (duplicate->navigationAddress.isEmpty())
                duplicate->navigationAddress = navigationAddress;
            return;
        }

        const bool prefix = !query.isEmpty() && title.startsWith(query, Qt::CaseInsensitive);
        MapSearch::Result result{std::move(title), std::move(detail), point,
                                 OsmAnd::Utilities::distance31(origin, coordinate), prefix, {}, wikipedia, addressMatch,
                                 std::move(osmPoi)};
        result.source = source;
        result.navigationAddress = std::move(navigationAddress);
        result.poiCategoryKey = std::move(poiCategoryKey);
        result.poiSubtypeKey = std::move(poiSubtypeKey);
        result.alternateName = std::move(alternateName);
        result.poiRawId = poiRawId;
        result.poiObjectId = poiObjectId;
        if (buildingAddress)
            result.shareAddress = MapSearch::tr("%1 %2").arg(result.title, result.detail).trimmed();
        for (const auto &word : words) {
            const OsmAnd::CollatorStringMatcher matcher(word, OsmAnd::StringMatcherMode::CHECK_STARTS_FROM_SPACE);
            if (matcher.matches(result.title) || matcher.matches(result.detail))
                ++result.matchedWords;
        }
        if (nameMatches >= 0)
            result.matchedWords = std::max(result.matchedWords, nameMatches);
        if (address)
            result.addressSources.append(std::move(address));
        const auto position = std::lower_bound(results.begin(), results.end(), result, compare);
        if (position == results.end() && results.size() == limit)
            return;
        results.insert(position, std::move(result));
        if (results.size() > limit)
            results.removeLast();
    };

    // PoiUIFilter matches saved display names with CHECK_STARTS_FROM_SPACE.
    const auto now = QDateTime::currentDateTime();
    const auto addPoi = [&](const OsmAnd::Amenity &poi) {
        if (!matchesPoi(poi, !savedName.isEmpty(), savedName, conditions, now))
            return;
        const auto categories = poi.getDecodedCategories();
        const auto detail = categories.isEmpty() ? MapSearch::tr("Point of interest")
                                                 : poiTitle(categories.first().subcategory);
        auto title = poi.getName(language, false);
        if (title.isEmpty() && query.isEmpty())
            title = detail;
        const auto wikipedia = std::any_of(categories.cbegin(), categories.cend(), [](const auto &category) {
            return category.category == QLatin1String("osmwiki");
        }) || !poi.getDecodedValue(QStringLiteral("wikipedia")).isEmpty();
        int nameMatches = 0;
        for (const auto &word : words)
            if (PoiInterpretation::matchesName(poi, word))
                ++nameMatches;
        const auto alternate = words.isEmpty() ? QString()
            : PoiInterpretation::matchedAlternateName(poi, title, words.first(), firstWordComplete);
        add(title, detail == title ? QString() : detail, poi.position31, nullptr, wikipedia, 0,
             PoiInterpretation::details(poi), MapSearch::Result::Source::Poi, nameMatches, false,
             categories.isEmpty() ? QString{} : categories.first().category,
             categories.isEmpty() ? QString{} : categories.first().subcategory, alternate,
             poi.id.isOsmId() ? static_cast<qint64>(poi.id.id) : -1,
             poi.id.isOsmId() ? std::optional<quint64>(poi.id.id) : std::nullopt);
    };

    const AmenitySearch amenities{collection, controller, query, origin, searchRadius};
    if (!categoryFilter.isEmpty()) {
        amenities.byCategory(categoryFilter, addPoi);
        return results;
    }

    if (addressMode == MapSearch::Everywhere) {
        // Android's name source begins at 500 km and expands with the
        // same radius level as the type and address sources.
        const auto box = localBox(std::min(20'000'000, 500'000 * (searchRadius / 10'000)), origin);
        amenities.byName(box, nullptr, addPoi);
    }

    if (controller->isAborted())
        return {};

    AddressSearch::find(collection, query, language, origin, searchRadius, addressMode, addressSources,
                        lastCity, nearestCities, controller,
                        [&](QString title, QString detail, const OsmAnd::PointI &coordinate,
                            std::shared_ptr<const OsmAnd::Address> address, int rank, int nameMatches,
                            bool buildingAddress, QString navigationAddress) {
        add(std::move(title), std::move(detail), coordinate, std::move(address), false, rank, {},
            MapSearch::Result::Source::Address, nameMatches, buildingAddress, {}, {}, {}, -1, std::nullopt,
            std::move(navigationAddress));
    });
    return results;
}
}
