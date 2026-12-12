#include <OsmAndCore/QtExtensions.h>

#include "MapSearch.h"
#include "places/Favorites.h"
#include "desktop/GeoLink.h"
#include "editing/OsmPoiEdits.h"
#include "CoordinateFormats.h"
#include "ProjectedCoordinates.h"
#include "routing/RoutePoiCorridor.h"
#include "SearchHistory.h"
#include "HistoryPoiCategoryTitle.h"
#include "PoiTypePhrase.h"

#include <OsmAndCore.h>
#include <OsmAndCore/Data/Amenity.h>
#include "PoiAdditionalNames.h"
#include <OsmAndCore/Data/Building.h>
#include <OsmAndCore/Data/ObfAddressSectionInfo.h>
#include <OsmAndCore/Data/Road.h>
#include <OsmAndCore/Data/Street.h>
#include <OsmAndCore/Data/StreetGroup.h>
#include <OsmAndCore/ICoreResourcesProvider.h>
#include <OsmAndCore/ObfDataInterface.h>
#include <OsmAndCore/Search/AddressesByNameSearch.h>
#include <OsmAndCore/Search/AmenitiesByNameSearch.h>
#include <OsmAndCore/Search/AmenitiesInAreaSearch.h>
#include <OsmAndCore/Search/ReverseGeocoder.h>
#include <OsmAndCore/RoadLocator.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <OsmAndCore/Utilities.h>
#include <GeographicLib/DMS.hpp>
#include <GeographicLib/GeoCoords.hpp>

#include <QLocale>
#include <QCollator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QUrlQuery>
#include <QXmlStreamReader>
#include <QtConcurrentRun>
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <vector>

namespace {
constexpr qsizetype maxResults = 80;
constexpr qsizetype nearestCityLimit = 15;
const QRegularExpression addressSeparators(QStringLiteral(R"([\s,;]+)"));

struct PlusCodeLocality {
    QString code;
    QString name;
    QPointF fallback;
};

std::optional<PlusCodeLocality> shortPlusCodeLocality(const QString &query, const QPointF &center)
{
    const auto text = query.simplified();
    const auto separator = text.indexOf(u' ');
    if (separator < 0)
        return {};
    const auto code = text.first(separator);
    const auto fallback = CoordinateFormats::recoverShortPlusCode(code, center);
    if (!fallback)
        return {};
    const auto words = text.sliced(separator + 1).split(addressSeparators, Qt::SkipEmptyParts);
    return PlusCodeLocality{code, words.value(0), *fallback};
}

struct CoordinateTarget {
    QPointF location;
    int zoom = 0;
};

MapSearch::Result coordinateResult(const QPointF &point, int zoom = 0)
{
    MapSearch::Result result{QStringLiteral("%1, %2").arg(point.y(), 0, 'f', 6)
                                .arg(point.x(), 0, 'f', 6),
                            MapSearch::tr("Coordinates"), point, 0, true};
    result.source = MapSearch::Result::Source::Coordinate;
    result.preferredZoom = zoom;
    return result;
}

class LocalityQueryController final : public OsmAnd::IQueryController {
public:
    explicit LocalityQueryController(std::shared_ptr<const OsmAnd::IQueryController> parent)
        : m_parent(std::move(parent)) {}

    bool isAborted() const override
    {
        return m_accepted >= 501 || m_parent->isAborted();
    }

    void accept() { ++m_accepted; }

private:
    std::shared_ptr<const OsmAnd::IQueryController> m_parent;
    int m_accepted = 0;
};

QList<MapSearch::Result> findPlusCodeLocation(
    const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
    const PlusCodeLocality &locality, const QPointF &center, const QString &language,
    const std::shared_ptr<OsmAnd::SimpleQueryController> &controller)
{
    static const QStringList settlementTypes{QStringLiteral("village"), QStringLiteral("town"),
                                             QStringLiteral("city")};
    OsmAnd::AmenitiesByNameSearch::Criteria criteria;
    criteria.name = locality.name;
    criteria.xy31 = OsmAnd::Utilities::convertLatLonTo31({center.y(), center.x()});
    const OsmAnd::CollatorStringMatcher prefix(locality.name, OsmAnd::StringMatcherMode::CHECK_STARTS_FROM_SPACE);
    const OsmAnd::CollatorStringMatcher exact(locality.name, OsmAnd::StringMatcherMode::CHECK_EQUALS);
    auto limit = std::make_shared<LocalityQueryController>(controller);
    std::optional<QPointF> bestLocation;
    std::pair<qsizetype, qint64> bestRank{-1, -1};
    OsmAnd::AmenitiesByNameSearch(collection).performSearch(criteria, [&](const auto &, const auto &entry) {
        if (limit->isAborted())
            return;
        const auto &poi = *static_cast<const OsmAnd::AmenitiesByNameSearch::ResultEntry &>(entry).amenity;
        const auto type = settlementTypes.indexOf(poi.subType);
        if (type < 0)
            return;
        const auto localizedName = poi.getName(language, false);
        const auto otherNames = poi.getOtherNames(false, {});
        const auto matches = [&](const auto &matcher) {
            return std::any_of(otherNames.cbegin(), otherNames.cend(),
                               [&](const auto &name) { return matcher.matches(name); });
        };
        if (!prefix.matches(localizedName) && !matches(prefix))
            return;

        limit->accept();
        bool populationValid = false;
        const auto population = poi.getDecodedValue(QStringLiteral("population")).toLongLong(&populationValid);
        // Android prefers an exact name before comparing settlement type and population.
        const bool exactName = exact.matches(poi.nativeName) || matches(exact);
        const std::pair<qsizetype, qint64> rank{type + (exactName ? 8 : 0), populationValid ? population : -1};
        if (rank > bestRank) {
            bestRank = rank;
            const auto point = OsmAnd::Utilities::convert31ToLatLon(poi.position31);
            bestLocation = QPointF(point.longitude, point.latitude);
        }
    }, limit);
    if (controller->isAborted())
        return {};
    const auto location = bestLocation
        ? CoordinateFormats::recoverShortPlusCode(locality.code, *bestLocation) : std::nullopt;
    return {coordinateResult(location.value_or(locality.fallback))};
}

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

QString searchLanguage()
{
    return QLocale().bcp47Name().section(QLatin1Char('-'), 0, 0);
}

using PoiCategories = QHash<QString, QStringList>;

QString poiTitle(QString key);

QUrl poiOverlayIcon(const QString &key)
{
    const auto path = QStringLiteral("/poi-overlay-icons/mx_%1.png").arg(key);
    if (QFile::exists(u':' + path))
        return QUrl(QStringLiteral("qrc:") + path);
    return QUrl(QStringLiteral("qrc:/poi-overlay-icons/mx_special_custom_category.png"));
}

bool matchesPoi(const OsmAnd::Amenity &poi, bool checkName,
                const QString &name,
                const PoiConditions &conditions, const QDateTime &now)
{
    const auto remaining = checkName ? poiRemainingName(name, poi.getDecodedValues()) : QString{};
    const auto categories = poi.getDecodedCategories();
    const auto typeName = categories.isEmpty() ? QString() : poiTypePhrase(categories.first().subcategory);
    const bool matchesName = remaining.isEmpty() || OsmPoiEdits::matchesName(poi, remaining, typeName);
    return matchesName && conditions.matches(poi, now);
}
struct PoiFilter {
    QString key;
    QString title;
    PoiCategories categories;
};

QString poiTypeId(const QString &category, const QString &type)
{
    return QStringLiteral("poi-type:") + category + QLatin1Char('/') + type;
}

QString poiFilterId(const QString &category, const QString &filter)
{
    return QStringLiteral("poi-filter:") + category + QLatin1Char('/') + filter;
}

QString poiCategoryId(const QString &category)
{
    return QStringLiteral("poi-category:") + category;
}

struct PoiCatalog {
    QList<PoiFilter> filters;
    QList<PoiFilter> searchableFilters;
    QList<PoiFilter> searchableCategories;
    QList<PoiFilter> searchableTypes;
    PoiCategories types;
    struct RegistryCategory {
        QString key;
        QStringList filters;
        QStringList types;
    };
    QList<RegistryCategory> registry;
    QSet<QString> globalGroups;
    QHash<QString, QStringList> excludedGroups;
    QHash<QString, QHash<QString, QSet<QString>>> groupsByType;
    QHash<QString, QList<PoiCondition>> conditions;
};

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

// MapPoiTypes.getTopVisibleFilters() lists top categories, filters and types.
const PoiCatalog &poiCatalog()
{
    static const auto catalog = [] {
        PoiCatalog result;
        auto &filters = result.filters;
        const auto resources = OsmAnd::getCoreResourcesProvider();
        if (!resources)
            return result;
        QXmlStreamReader xml(resources->getResource(QStringLiteral("poi/poi_types.xml")));
        QString category;
        QString type;
        QString additionalGroup;
        QSet<QString> categoryGroups;
        QSet<QString> filterGroups;
        bool inFilter = false;
        std::optional<qsizetype> filter;
        std::optional<qsizetype> searchableFilter;
        QHash<QString, QString> typeCategories;
        QHash<QString, QStringList> references;
        QSet<QString> textAdditionalKeys;
        const auto attributes = [&](QStringView name) {
            return xml.attributes().value(name).toString().split(u',', Qt::SkipEmptyParts);
        };
        const auto groups = [&](QSet<QString> inherited) {
            for (const auto &name : attributes(u"poi_additional_category"))
                inherited.insert(name);
            for (const auto &name : attributes(u"excluded_poi_additional_category"))
                inherited.remove(name);
            return inherited;
        };
        while (!xml.atEnd()) {
            xml.readNext();
            const auto element = xml.name();
            if (xml.isEndElement()) {
                if (element == u"poi_category") {
                    category.clear();
                    categoryGroups.clear();
                    filterGroups.clear();
                } else if (element == u"poi_filter") {
                    filter.reset();
                    searchableFilter.reset();
                    inFilter = false;
                    filterGroups = categoryGroups;
                } else if (element == u"poi_type") {
                    type.clear();
                } else if (element == u"poi_additional_category") {
                    additionalGroup.clear();
                }
                continue;
            }
            if (!xml.isStartElement())
                continue;
            const auto name = xml.attributes().value(u"name").toString();
            if (element == u"poi_additional" && xml.attributes().value(u"type") == u"text")
                textAdditionalKeys.insert(name);
            const bool top = xml.attributes().value(u"top") == u"true";
            if (element == u"poi_category") {
                category = name;
                result.registry.append({name, {}, {}});
                categoryGroups = groups({});
                filterGroups = categoryGroups;
                result.excludedGroups.insert(category, attributes(u"excluded_poi_additional_category"));
                if (top || category == QStringLiteral("osmwiki"))
                    filters.append({category, poiTitle(category), {{category, {}}}});
                else if (!category.isEmpty() && category != QStringLiteral("other"))
                    result.searchableCategories.append(
                        {poiCategoryId(category), poiTitle(category), {{category, {}}}});
            } else if (element == u"poi_filter") {
                inFilter = true;
                if (!result.registry.isEmpty() && !category.isEmpty())
                    result.registry.last().filters.append(name);
                filterGroups = groups(categoryGroups);
                if (top) {
                    filter = filters.size();
                    filters.append({name, poiTitle(name), {}});
                } else if (!category.isEmpty() && category != QStringLiteral("other")) {
                    searchableFilter = result.searchableFilters.size();
                    result.searchableFilters.append({poiFilterId(category, name), poiTitle(name), {}});
                }
            } else if (element == u"poi_type" && !category.isEmpty()) {
                type = name;
                if (!result.registry.isEmpty())
                    result.registry.last().types.append(name);
                typeCategories.insert(name, category);
                result.groupsByType[category].insert(type, groups(filterGroups));
                const bool hidden = xml.attributes().value(u"hidden") == u"true";
                if (!hidden && !xml.attributes().hasAttribute(u"deprecated_of"))
                    result.types[category].append(name);
                if (!hidden && !xml.attributes().hasAttribute(u"deprecated_of")
                    && category != QStringLiteral("other")) {
                    const auto id = poiTypeId(category, name);
                    if (std::none_of(result.searchableTypes.cbegin(), result.searchableTypes.cend(),
                                     [&](const auto &entry) { return entry.key == id; }))
                        result.searchableTypes.append({id, poiTitle(name), {{category, {name}}}});
                }
                if (filter)
                    filters[*filter].categories[category].append(name);
                if (searchableFilter)
                    result.searchableFilters[*searchableFilter].categories[category].append(name);
                // Android's destination-reached action opens the standard parking filter.
                if ((top || name == QStringLiteral("parking")) && !hidden)
                    filters.append({name, poiTitle(name), {{category, {name}}}});
            } else if (element == u"poi_reference" && !category.isEmpty()) {
                references[category].append(name);
                if (filter)
                    references[filters[*filter].key].append(name);
                if (searchableFilter)
                    references[result.searchableFilters[*searchableFilter].key].append(name);
            } else if (element == u"poi_additional_category") {
                additionalGroup = name;
                if (category.isEmpty())
                    result.globalGroups.insert(name);
                else if (!type.isEmpty())
                    result.groupsByType[category][type].insert(name);
                else {
                    if (!inFilter)
                        categoryGroups.insert(name);
                    filterGroups.insert(name);
                }
            } else if (element == u"poi_additional" && !additionalGroup.isEmpty()
                       && xml.attributes().value(u"hidden") != u"true") {
                const auto tag = xml.attributes().value(u"tag").toString();
                const auto value = xml.attributes().value(u"value").toString().trimmed();
                if (!name.isEmpty() && !tag.isEmpty() && !value.isEmpty())
                    result.conditions[additionalGroup].append({name, tag, value});
            }
        }
        if (xml.hasError())
            return PoiCatalog{};
        for (auto &conditions : result.conditions) {
            for (auto &condition : conditions) {
                condition.textFallback = condition.tag.size() < condition.key.size()
                    && textAdditionalKeys.contains(condition.tag);
            }
        }
        for (auto &types : result.types) {
            types.removeDuplicates();
            std::sort(types.begin(), types.end());
        }
        for (auto it = result.types.cbegin(); it != result.types.cend(); ++it) {
            for (const auto &reference : references.value(it.key())) {
                const auto source = typeCategories.value(reference);
                if (!source.isEmpty() && source != it.key())
                    result.groupsByType[it.key()][reference] = result.groupsByType.value(source).value(reference);
            }
        }
        const auto resolveReferences = [&](auto &entries) {
            for (auto &entry : entries) {
                for (const auto &name : references.value(entry.key)) {
                    const auto categoryKey = typeCategories.value(name);
                    if (categoryKey.isEmpty())
                        continue;
                    auto types = entry.categories.find(categoryKey);
                    if (types == entry.categories.end())
                        entry.categories.insert(categoryKey, {name});
                    else if (!types->isEmpty() && !types->contains(name))
                        types->append(name);
                }
            }
        };
        resolveReferences(filters);
        resolveReferences(result.searchableFilters);
        result.searchableFilters.erase(std::remove_if(result.searchableFilters.begin(), result.searchableFilters.end(),
            [](const auto &entry) { return entry.categories.isEmpty(); }), result.searchableFilters.end());
        filters.erase(std::remove_if(filters.begin(), filters.end(), [](const auto &entry) {
            return entry.categories.isEmpty();
        }), filters.end());
        std::stable_sort(filters.begin(), filters.end(), [](const auto &a, const auto &b) {
            return a.title.localeAwareCompare(b.title) < 0;
        });
        return result;
    }();
    return catalog;
}

QString historyPoiCategoryKey(const QString &categoryKey, const QString &subtypeKey)
{
    const auto &registry = poiCatalog().registry;
    for (const auto &category : registry) {
        if (!categoryKey.isEmpty() && category.key == categoryKey)
            return category.key;
    }
    if (subtypeKey.isEmpty())
        return {};
    for (const auto &category : registry) {
        if (category.key == subtypeKey)
            return category.key;
        // Android resolves filters before types but does not classify a filter
        // itself as a category in QuickSearchHistoryFragment.
        if (category.filters.contains(subtypeKey))
            return {};
        if (category.types.contains(subtypeKey))
            return category.key;
    }
    return {};
}

QVariantMap exportCategories(const PoiCategories &categories)
{
    QVariantMap result;
    for (auto entry = categories.cbegin(); entry != categories.cend(); ++entry)
        result.insert(entry.key(), entry.value().isEmpty() ? QVariant::fromValue(nullptr) : QVariant(entry.value()));
    return result;
}

PoiCategories validatedCategories(const QVariantMap &categories)
{
    PoiCategories result;
    const auto &available = poiCatalog().types;
    for (auto entry = categories.cbegin(); entry != categories.cend(); ++entry) {
        const auto all = available.constFind(entry.key());
        if (all == available.cend())
            continue;
        if (!entry.value().isValid() || entry.value().isNull()) {
            result.insert(entry.key(), {});
            continue;
        }
        auto types = entry.value().toStringList();
        types.removeIf([&](const QString &type) { return !all->contains(type); });
        types.removeDuplicates();
        if (types.isEmpty())
            continue;
        std::sort(types.begin(), types.end());
        result.insert(entry.key(), types == *all ? QStringList{} : types);
    }
    return result;
}

QSet<QString> availableConditionGroups(const PoiCategories &categories)
{
    const auto &catalog = poiCatalog();
    QSet<QString> result;
    for (auto category = categories.cbegin(); category != categories.cend(); ++category) {
        auto available = catalog.globalGroups;
        const auto groupsByType = catalog.groupsByType.constFind(category.key());
        if (groupsByType != catalog.groupsByType.cend()) {
            if (category->isEmpty()) {
                for (const auto &groups : *groupsByType)
                    available.unite(groups);
            } else {
                for (const auto &type : category.value())
                    available.unite(groupsByType->value(type));
            }
        }
        for (const auto &group : catalog.excludedGroups.value(category.key()))
            available.remove(group);
        result.unite(available);
    }
    return result;
}

PoiConditions validatedConditions(const PoiCategories &categories, const QVariantMap &conditions)
{
    PoiConditions result;
    result.openNow = conditions.value(QStringLiteral("openNow")).toBool();
    result.openAlways = conditions.value(QStringLiteral("openAlways")).toBool();
    const auto selected = conditions.value(QStringLiteral("attributes")).toMap();
    const auto available = availableConditionGroups(categories);
    const auto &catalog = poiCatalog().conditions;
    for (auto entry = selected.cbegin(); entry != selected.cend(); ++entry) {
        if (!available.contains(entry.key()))
            continue;
        const auto keys = entry.value().toStringList();
        for (const auto &condition : catalog.value(entry.key())) {
            if (keys.contains(condition.key))
                result.groups[entry.key()].append(condition);
        }
    }
    return result;
}

QVariantMap exportConditions(const PoiConditions &conditions)
{
    QVariantMap attributes;
    for (auto group = conditions.groups.cbegin(); group != conditions.groups.cend(); ++group) {
        QStringList keys;
        for (const auto &value : group.value())
            keys.append(value.key);
        attributes.insert(group.key(), keys);
    }
    return {{QStringLiteral("openNow"), conditions.openNow}, {QStringLiteral("openAlways"), conditions.openAlways},
            {QStringLiteral("attributes"), attributes}};
}

std::optional<int> parseLinkZoom(const QString &text)
{
    bool ok = false;
    const double zoom = text.toDouble(&ok);
    if (!ok || !std::isfinite(zoom) || zoom < 0 || zoom > 31)
        return {};
    // Zero denotes an unspecified zoom in the map handoff.
    return std::max(1, int(zoom));
}

bool hasRouteParameters(const QUrlQuery &query)
{
    return query.hasQueryItem(QStringLiteral("route")) || query.hasQueryItem(QStringLiteral("from"))
        || query.hasQueryItem(QStringLiteral("to")) || query.hasQueryItem(QStringLiteral("end"));
}

bool validMapFragmentPosition(const QStringList &parts)
{
    if (parts.size() != 3)
        return false;
    bool latitudeOk = false, longitudeOk = false;
    const double latitude = parts[1].toDouble(&latitudeOk);
    const double longitude = parts[2].toDouble(&longitudeOk);
    return latitudeOk && longitudeOk && std::abs(latitude) <= 90 && std::abs(longitude) <= 180;
}

std::optional<CoordinateTarget> parseOpenStreetMapLink(const QString &text)
{
    const QUrl url(text, QUrl::StrictMode);
    const auto host = url.host().toLower();
    if (!url.isValid() || (url.scheme() != u"http" && url.scheme() != u"https")
        || (host != u"osm.org" && host != u"openstreetmap.org" && host != u"www.openstreetmap.org")
        || !url.userInfo().isEmpty())
        return {};
    const QUrlQuery query(url);
    const bool routeLink = hasRouteParameters(query);
    if (url.path().startsWith(QStringLiteral("/go/"))) {
        // MapUtils.decodeShortLinkString interleaves longitude and latitude bits.
        static const QRegularExpression codePattern(QStringLiteral(R"(\A/go/([A-Za-z0-9_@~]{1,10})(-{0,2})/?\z)"));
        const auto match = codePattern.match(url.path());
        if (!match.hasMatch())
            return {};
        const auto code = match.capturedView(1);
        constexpr QLatin1StringView alphabet("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_~");
        quint64 longitude = 0;
        quint64 latitude = 0;
        for (const auto character : code) {
            const auto digit = alphabet.indexOf(character == u'@' ? u'~' : character);
            longitude <<= 3;
            latitude <<= 3;
            for (int bit = 2; bit >= 0; --bit) {
                longitude |= quint64((digit >> (2 * bit + 1)) & 1) << bit;
                latitude |= quint64((digit >> (2 * bit)) & 1) << bit;
            }
        }
        const auto scale = std::ldexp(1.0, -3 * int(code.size()));
        const int dashes = int(match.capturedLength(2));
        const int zoom = 3 * int(code.size()) - 8 - (dashes == 0 ? 0 : 3 - dashes);
        return CoordinateTarget{QPointF(double(longitude) * 360.0 * scale - 180.0,
                                        double(latitude) * 180.0 * scale - 90.0),
                                routeLink ? 0 : std::max(1, zoom)};
    }
    const auto markerLatitudes = query.allQueryItemValues(QStringLiteral("mlat"), QUrl::FullyDecoded);
    const auto markerLongitudes = query.allQueryItemValues(QStringLiteral("mlon"), QUrl::FullyDecoded);
    bool latitudeOk = false, longitudeOk = false;
    double latitude = 0, longitude = 0;
    const auto fragment = url.fragment();
    const auto parts = fragment.startsWith(QStringLiteral("map="))
        ? fragment.sliced(4).section(u'&', 0, 0).split(u'/') : QStringList{};
    auto zoom = parts.size() == 3 ? parseLinkZoom(parts[0]) : std::nullopt;
    if (!markerLatitudes.isEmpty() || !markerLongitudes.isEmpty()) {
        if (markerLatitudes.size() != 1 || markerLongitudes.size() != 1)
            return {};
        latitude = markerLatitudes.first().toDouble(&latitudeOk);
        longitude = markerLongitudes.first().toDouble(&longitudeOk);
        if (zoom && !validMapFragmentPosition(parts))
            zoom.reset();
    } else if (zoom) {
        latitude = parts[1].toDouble(&latitudeOk);
        longitude = parts[2].toDouble(&longitudeOk);
    } else if (!url.hasFragment() && !routeLink) {
        const auto values = query.allQueryItemValues(QStringLiteral("query"), QUrl::FullyEncoded);
        if (values.size() != 1)
            return {};
        // A form-encoded '+' separates coordinates; an escaped '+' can be a sign.
        const auto coordinates = QUrl::fromPercentEncoding(values.first().toLatin1().replace('+', ' '));
        static const QRegularExpression separator(QStringLiteral("\\s*,\\s*|\\s+"));
        const auto pair = coordinates.trimmed().split(separator);
        if (pair.size() != 2)
            return {};
        latitude = pair[0].toDouble(&latitudeOk);
        longitude = pair[1].toDouble(&longitudeOk);
    }
    if (!latitudeOk || !longitudeOk || !std::isfinite(latitude) || !std::isfinite(longitude)
        || std::abs(latitude) > 90 || std::abs(longitude) > 180)
        return {};
    return CoordinateTarget{QPointF(longitude, latitude), routeLink ? 0 : zoom.value_or(0)};
}

std::optional<CoordinateTarget> parseOsmAndMapLink(const QString &text)
{
    const QUrl url(text, QUrl::StrictMode);
    const auto host = url.host().toLower();
    if (!url.isValid() || (url.scheme() != u"http" && url.scheme() != u"https")
        || (host != u"osmand.net" && host != u"www.osmand.net"
            && host != u"test.osmand.net" && host != u"download.osmand.net")
        || !url.userInfo().isEmpty() || (url.path() != u"/map" && !url.path().startsWith(u"/map/")))
        return {};
    const QUrlQuery query(url);
    const auto latitudes = query.allQueryItemValues(QStringLiteral("lat"), QUrl::FullyDecoded);
    const auto longitudes = query.allQueryItemValues(QStringLiteral("lon"), QUrl::FullyDecoded);
    if (!latitudes.isEmpty() || !longitudes.isEmpty()) {
        if (latitudes.size() != 1 || longitudes.size() != 1)
            return {};
        bool latitudeOk = false, longitudeOk = false;
        const double latitude = latitudes.first().toDouble(&latitudeOk);
        const double longitude = longitudes.first().toDouble(&longitudeOk);
        if (!latitudeOk || !longitudeOk || !std::isfinite(latitude) || !std::isfinite(longitude)
            || std::abs(latitude) > 90 || std::abs(longitude) > 180)
            return {};
        auto zooms = query.allQueryItemValues(QStringLiteral("z"), QUrl::FullyDecoded);
        zooms.append(query.allQueryItemValues(QStringLiteral("zoom"), QUrl::FullyDecoded));
        const int zoom = zooms.size() == 1 && !hasRouteParameters(query)
            ? parseLinkZoom(zooms.first()).value_or(0) : 0;
        return CoordinateTarget{QPointF(longitude, latitude), zoom};
    }
    const auto pins = query.allQueryItemValues(QStringLiteral("pin"), QUrl::FullyDecoded);
    if (pins.size() != 1)
        return {};
    const auto coordinates = pins.first().split(u',');
    if (coordinates.size() != 2)
        return {};
    bool latitudeOk = false, longitudeOk = false;
    const double latitude = coordinates[0].toDouble(&latitudeOk);
    const double longitude = coordinates[1].toDouble(&longitudeOk);
    if (!latitudeOk || !longitudeOk || !std::isfinite(latitude) || !std::isfinite(longitude)
        || std::abs(latitude) > 90 || std::abs(longitude) > 180)
        return {};
    const auto parts = url.fragment().split(u'/');
    const int zoom = !hasRouteParameters(query) && (parts.size() == 1 || validMapFragmentPosition(parts))
        ? parseLinkZoom(parts.first()).value_or(0) : 0;
    return CoordinateTarget{QPointF(longitude, latitude), zoom};
}

std::optional<CoordinateTarget> parseGeoLocation(const QString &text)
{
    const auto link = GeoLink::parse(text);
    if (!link || !link->query.isEmpty())
        return {};
    const QUrlQuery query{QUrl(text)};
    const int zoom = query.allQueryItemValues(QStringLiteral("z")).size() == 1 ? link->zoom : 0;
    return CoordinateTarget{QPointF(link->position.longitude(), link->position.latitude()), zoom};
}

// LocationParser normalizes decimal commas and rejects out-of-range points.
// GeographicLib supplies the DMS, UTM and MGRS decoding used by the native core.
std::optional<CoordinateTarget> parseLocation(QString query)
{
    static const QRegularExpression directionMarks(QStringLiteral("[\u200e\u200f\u202c\u061c]"));
    static const QRegularExpression labelledDecimals(QStringLiteral(
        "\\A\\p{L}{2,}:? (-?[0-9]+\\.[0-9]+) \\p{L}{2,}:? (-?[0-9]+\\.[0-9]+)\\z"));
    static const QRegularExpression decimalComma(QStringLiteral("(?<=\\d),(?=\\d{3})"));
    static const QRegularExpression separator(QStringLiteral("[,;\\s]+"));
    static const QRegularExpression whitespace(QStringLiteral("\\s+"));
    // GeographicLib's fractional component check accepts exactly 60.0.
    static const QRegularExpression sixtySubdegrees(
        QStringLiteral("(?<![\\d.])60\\.0*\\s*['′’\"″”]"));
    query.remove(directionMarks);
    query = query.trimmed();
    if (query.contains(u'\n')) {
        const auto lines = query.split(u'\n');
        for (const auto &line : lines) {
            const auto candidate = line.trimmed();
            if (const auto point = parseOpenStreetMapLink(candidate))
                return point;
            if (const auto point = parseOsmAndMapLink(candidate))
                return point;
            if (!candidate.startsWith(QStringLiteral("geo:"), Qt::CaseInsensitive))
                continue;
            if (const auto target = parseGeoLocation(candidate))
                return target;
        }
        return std::nullopt;
    }
    if (const auto point = parseOpenStreetMapLink(query))
        return point;
    if (const auto point = parseOsmAndMapLink(query))
        return point;
    if (query.startsWith(QLatin1Char('(')) && query.endsWith(QLatin1Char(')')))
        query = query.sliced(1, query.size() - 2).trimmed();
    if (query.startsWith(QStringLiteral("geo:"), Qt::CaseInsensitive))
        return parseGeoLocation(query);
    if (query.startsWith(QStringLiteral("epsg:"), Qt::CaseInsensitive)) {
        const auto location = ProjectedCoordinates::parse(query);
        if (location)
            return CoordinateTarget{*location};
        return {};
    }
    if (const auto grid = CoordinateFormats::parseGrid(query))
        return CoordinateTarget{*grid};
    // A pasted labelled pair gives latitude first, as in Android's LocationParser fallback.
    const auto labelled = labelledDecimals.match(query);
    if (labelled.hasMatch())
        query = labelled.captured(1) + u' ' + labelled.captured(2);
    if (query.isEmpty() || !std::any_of(query.cbegin(), query.cend(), [](QChar c) { return c.isDigit(); }))
        return std::nullopt;
    if (query.contains(sixtySubdegrees))
        return std::nullopt;

    auto commas = decimalComma.globalMatch(query);
    if (commas.hasNext()) {
        const auto first = commas.next().capturedStart();
        if (commas.hasNext()) {
            const auto second = commas.next().capturedStart();
            query[first] = query[second] = QLatin1Char('.');
        }
    }

    const auto parts = query.split(separator, Qt::SkipEmptyParts);
    double latitude;
    double longitude;
    try {
        if (parts.size() == 2) {
            // GeoCoords normalizes longitude. Decode the angles directly so 181° is invalid.
            GeographicLib::DMS::DecodeLatLon(parts[0].toStdString(), parts[1].toStdString(), latitude, longitude);
        } else {
            const auto coordinate = GeographicLib::GeoCoords(query.simplified().toStdString());
            latitude = coordinate.Latitude();
            longitude = coordinate.Longitude();
        }
    } catch (const GeographicLib::GeographicErr &) {
        // Android also accepts spaces inside each angle, e.g. 56° 57' N, 24° 6' E.
        const auto angles = query.split(QLatin1Char(','));
        if (angles.size() != 2)
            return std::nullopt;
        try {
            auto first = angles[0];
            auto second = angles[1];
            GeographicLib::DMS::DecodeLatLon(first.remove(whitespace).toStdString(),
                                             second.remove(whitespace).toStdString(), latitude, longitude);
        } catch (const GeographicLib::GeographicErr &) {
            return std::nullopt;
        }
    }
    if (!std::isfinite(latitude) || !std::isfinite(longitude)
        || std::abs(latitude) > 90 || std::abs(longitude) > 180)
        return std::nullopt;
    return CoordinateTarget{QPointF(longitude, latitude)};
}

std::optional<CoordinateTarget> coordinateTarget(const QString &text, const QPointF &center)
{
    if (const auto location = CoordinateFormats::recoverShortPlusCode(text, center))
        return CoordinateTarget{*location};
    return parseLocation(text);
}

qint64 firstIntegerNumber(const QString &name)
{
    constexpr quint32 maxPositive = std::numeric_limits<qint32>::max();
    quint32 value = 0;
    // Match Android's ASCII digit parsing and Java's 32-bit integer wrap.
    for (const auto ch : name) {
        if (ch >= QLatin1Char('0') && ch <= QLatin1Char('9'))
            value = value * 10u + quint32(ch.unicode() - '0');
        else if (ch.isLetter() || (value != 0 && value <= maxPositive))
            break;
    }
    return value <= maxPositive ? qint64(value) : qint64(value) - (qint64(1) << 32);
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

QList<MapSearch::Result> findPlaces(const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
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

        const auto location = OsmAnd::Utilities::convert31ToLatLon(coordinate);
        const QPointF point(location.longitude, location.latitude);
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
            if (OsmPoiEdits::matchesName(poi, word))
                ++nameMatches;
        const auto alternate = words.isEmpty() ? QString()
            : OsmPoiEdits::matchedAlternateName(poi, title, words.first(), firstWordComplete);
        add(title, detail == title ? QString() : detail, poi.position31, nullptr, wikipedia, 0,
             OsmPoiEdits::details(poi), MapSearch::Result::Source::Poi, nameMatches, false,
             categories.isEmpty() ? QString{} : categories.first().category,
             categories.isEmpty() ? QString{} : categories.first().subcategory, alternate,
             poi.id.isOsmId() ? static_cast<qint64>(poi.id.id) : -1,
             poi.id.isOsmId() ? std::optional<quint64>(poi.id.id) : std::nullopt);
    };

    if (!categoryFilter.isEmpty()) {
        // SearchAmenityByTypeAPI starts with a 10 km search around the map center.
        const auto box = localBox(searchRadius, origin);
        if (query.isEmpty()) {
            OsmAnd::AmenitiesInAreaSearch::Criteria criteria;
            criteria.bbox31 = box;
            criteria.obfInfoAreaFilter = box;
            criteria.categoriesFilter = categoryFilter;
            OsmAnd::AmenitiesInAreaSearch(collection).performSearch(criteria, [&](const auto &, const auto &entry) {
                addPoi(*static_cast<const OsmAnd::AmenitiesInAreaSearch::ResultEntry &>(entry).amenity);
            }, controller);
        } else {
            OsmAnd::AmenitiesByNameSearch::Criteria criteria;
            criteria.name = query;
            criteria.xy31 = origin;
            criteria.bbox31 = box;
            criteria.obfInfoAreaFilter = box;
            criteria.categoriesFilter = categoryFilter;
            OsmAnd::AmenitiesByNameSearch(collection).performSearch(criteria, [&](const auto &, const auto &entry) {
                addPoi(*static_cast<const OsmAnd::AmenitiesByNameSearch::ResultEntry &>(entry).amenity);
            }, controller);
        }
        return results;
    }

    // The POI-by-name and address-by-name sources used by Android quick search.
    if (addressMode == MapSearch::Everywhere) {
        OsmAnd::AmenitiesByNameSearch::Criteria poiCriteria;
        poiCriteria.name = query;
        poiCriteria.xy31 = origin;
        // Android's name source begins at 500 km and expands with the
        // same radius level as the type and address sources.
        const auto box = localBox(std::min(20'000'000, 500'000 * (searchRadius / 10'000)), origin);
        poiCriteria.bbox31 = box;
        poiCriteria.obfInfoAreaFilter = box;
        OsmAnd::AmenitiesByNameSearch(collection).performSearch(poiCriteria, [&](const auto &, const auto &entry) {
            addPoi(*static_cast<const OsmAnd::AmenitiesByNameSearch::ResultEntry &>(entry).amenity);
        }, controller);
    }

    if (controller->isAborted())
        return {};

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
            false, 0, {}, MapSearch::Result::Source::Address, nameMatches,
            address->addressType == OsmAnd::AddressType::Building
                && static_cast<const OsmAnd::Building &>(*address).street != nullptr);
    };

    using GroupType = OsmAnd::ObfAddressStreetGroupType;
    const auto cities = OsmAnd::ObfAddressStreetGroupTypesMask().set(GroupType::CityOrTown);
    if (!addressScope && (nearestCities || addressMode == MapSearch::City || lastCity)) {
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
        return results;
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
                addressMode == MapSearch::Address ? street : nullptr, false, rank, {},
                MapSearch::Result::Source::Address, -1, buildingAddress, {}, {}, {}, -1, std::nullopt,
                navigationAddress);
        });
    }
    if (addressScope && addressScope->addressType == OsmAnd::AddressType::Street
        && !query.isEmpty() && query.front().isDigit()) {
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
                add(match.title, streetName, match.position, nullptr, false, 0, {},
                    MapSearch::Result::Source::Address, -1, true, {}, {}, {}, -1, std::nullopt, identity);
            } else if (matchesAddressWord(*building, nameMatcher))
                addAddress(building);
            return false;
        }, controller);
        return results;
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
    return results;
}
}

QList<RouteProximity::Match> MapSearch::PoiQuery::alongRoute(const QList<QPointF> &route, int radius,
    const std::shared_ptr<OsmAnd::SimpleQueryController> &controller) const
{
    if (!collection || categories.isEmpty() || route.size() < 2)
        return {};

    const RoutePoiCorridor corridor(route, radius);
    const auto now = QDateTime::currentDateTime();
    QList<RouteProximity::Place> places;
    QSet<quint64> seen;
    OsmAnd::AmenitiesInAreaSearch::Criteria criteria;
    criteria.categoriesFilter = categories;
    criteria.tileFilter = [&corridor](const OsmAnd::TileId &tile, OsmAnd::ZoomLevel zoom) {
        return corridor.containsTile(tile.x, tile.y, zoom);
    };
    OsmAnd::AmenitiesInAreaSearch(collection).performSearch(criteria, [&](const auto &, const auto &entry) {
        const auto &poi = *static_cast<const OsmAnd::AmenitiesInAreaSearch::ResultEntry &>(entry).amenity;
        if (controller->isAborted() || !matchesPoi(poi, !name.isEmpty(), name, conditions, now))
            return;
        const auto types = poi.getDecodedCategories();
        const auto detail = types.isEmpty() ? MapSearch::tr("Point of interest") : poiTitle(types.first().subcategory);
        const auto title = poi.getName(language, false);
        const auto location = OsmAnd::Utilities::convert31ToLatLon(poi.position31);
        // Generated IDs may be file-local, so do not deduplicate them across maps.
        if (poi.id.isOsmId()) {
            if (seen.contains(poi.id.id))
                return;
            seen.insert(poi.id.id);
        }
        places.append({title.isEmpty() ? detail : title, detail, {location.longitude, location.latitude}});
    }, controller);
    return controller->isAborted() ? QList<RouteProximity::Match>{}
                                   : RouteProximity::find(route, places, radius);
}

bool MapSearch::Result::comesBefore(const Result &other) const
{
    if (matchedWords != other.matchedWords)
        return matchedWords > other.matchedWords;
    if (addressMatch != other.addressMatch)
        return addressMatch > other.addressMatch;
    if (prefix != other.prefix)
        return prefix;
    const auto leftDistance = std::isnan(distance) ? std::numeric_limits<double>::infinity() : distance;
    const auto rightDistance = std::isnan(other.distance) ? std::numeric_limits<double>::infinity() : other.distance;
    if (leftDistance != rightDistance)
        return leftDistance < rightDistance;
    const auto number = firstIntegerNumber(title);
    const auto otherNumber = firstIntegerNumber(other.title);
    if (number != otherNumber)
        return number < otherNumber;
    return title.localeAwareCompare(other.title) < 0;
}

bool MapSearch::Result::sameSourcePlace(Source otherSource, const QPointF &point, const QString &name,
                                       const QString &otherCategory, const QString &otherSubtype,
                                       std::optional<quint64> otherId) const
{
    if (source != otherSource || location != point || title.compare(name, Qt::CaseInsensitive) != 0)
        return false;
    if (source != Source::Poi || poiCategoryKey.isEmpty() || otherCategory.isEmpty()
        || poiCategoryKey == otherCategory)
        return true;

    const auto duplicateSubtype = [](const QString &subtype) {
        return subtype == QLatin1String("building") || subtype == QLatin1String("historic_building")
            || subtype == QLatin1String("internet_access_yes");
    };
    // Merge the special representations only when their shared OBF identity is known.
    return poiObjectId && poiObjectId == otherId
        && (duplicateSubtype(poiSubtypeKey) || duplicateSubtype(otherSubtype));
}

QString MapSearch::historyPoiCategory(const QString &categoryKey, const QString &subtypeKey) const
{
    return historyPoiCategoryKey(categoryKey, subtypeKey);
}

QString MapSearch::historyPoiCategoryTitle(const QString &category) const
{
    if (category == QLatin1String("administrative"))
        return tr("Address");
    return ::historyPoiCategoryTitle(category);
}

QString MapSearch::structuredHouseIdentity(const QString &street, const QString &number, const QString &settlement)
{
    if (street.isEmpty() || number.isEmpty() || settlement.isEmpty())
        return {};
    return tr("%1 %2, %3").arg(street, number, settlement);
}

MapSearch::MapSearch(QObject *parent) : QAbstractListModel(parent)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(250);
    connect(&m_debounce, &QTimer::timeout, this, &MapSearch::startSearch);
    connect(&m_worker, &QFutureWatcherBase::finished, this, [this] {
        const bool finishedCurrentQuery = !m_controller->isAborted();
        m_controller.reset();
        if (finishedCurrentQuery) {
            if (m_openingLastCity) {
                const auto results = m_worker.result();
                if (!results.isEmpty()) {
                    enterAddressSources(results.constFirst().addressSources);
                } else {
                    browseAddresses(City);
                    setQuery(m_lastCity->name);
                }
                return;
            }
            const auto generation = m_queryGeneration;
            auto results = m_worker.result();
            if (results.isEmpty() || results.constFirst().source != Result::Source::Coordinate) {
                auto local = localResults();
                local.append(results);
                results = std::move(local);
            }
            setResults(std::move(results), m_runningOrigin);
            if (generation != m_queryGeneration)
                return;
            setBusy(false);
        }
        if (m_queued && !m_debounce.isActive())
            startSearch();
    });
}

MapSearch::~MapSearch()
{
    if (m_controller)
        m_controller->abort();
    m_worker.waitForFinished();
}

int MapSearch::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_results.size();
}

QVariant MapSearch::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid))
        return {};
    const auto &result = m_results.at(index.row());
    switch (role) {
    case Title: return result.title;
    case Detail: return result.detail;
    case Location: return result.location;
    case CanEnterAddress: return !result.addressSources.isEmpty();
    case FavoriteGroupResult: return result.favoriteGroup.has_value();
    case CategorySuggestion: return !result.categorySuggestion.isEmpty();
    case CoordinateResult: return result.source == Result::Source::Coordinate;
    case NavigationAddress: return result.navigationAddress;
    default: return {};
    }
}

QHash<int, QByteArray> MapSearch::roleNames() const
{
    return {{Title, "placeTitle"}, {Detail, "placeDetail"}, {Location, "placeLocation"},
            {CanEnterAddress, "canEnterAddress"}, {FavoriteGroupResult, "favoriteGroupResult"},
            {CategorySuggestion, "categorySuggestion"}, {CoordinateResult, "coordinateResult"},
            {NavigationAddress, "navigationAddress"}};
}

QString MapSearch::query() const
{
    return m_query;
}

bool MapSearch::hasWikipedia(int row) const
{
    return row >= 0 && row < m_results.size() && m_results.at(row).wikipedia;
}

QVariantMap MapSearch::osmPoi(int row) const
{
    return row >= 0 && row < m_results.size() ? m_results.at(row).osmPoi : QVariantMap{};
}

QVariantMap MapSearch::historyPoiMetadata(int row) const
{
    if (row < 0 || row >= m_results.size() || m_results.at(row).source != Result::Source::Poi)
        return {};
    const auto &result = m_results.at(row);
    QVariantMap metadata{{QStringLiteral("poiCategoryKey"), result.poiCategoryKey},
                         {QStringLiteral("poiSubtypeKey"), result.poiSubtypeKey},
                         {QStringLiteral("alternateName"), result.alternateName},
                         {QStringLiteral("openingHours"), result.osmPoi.value(QStringLiteral("openingHours"))}};
    // Keep the full identifier when the metadata passes through QML.
    if (result.poiRawId > 0)
        metadata.insert(QStringLiteral("osmId"), QString::number(result.poiRawId));
    return metadata;
}

QString MapSearch::resultAddress(int row) const
{
    if (row < 0 || row >= m_results.size())
        return {};
    return m_results.at(row).shareAddress;
}

bool MapSearch::resultFavorite(int row) const
{
    return row >= 0 && row < m_results.size() && m_results.at(row).favorite;
}

int MapSearch::resultPreferredZoom(int row) const
{
    return row >= 0 && row < m_results.size() ? m_results.at(row).preferredZoom : 0;
}

void MapSearch::setQuery(const QString &query)
{
    if (m_query == query)
        return;
    m_query = query;
    resetSearchRadius();
    emit queryChanged();
    emit searchRadiusChanged();
    queueSearch();
}

QVariant MapSearch::coordinateLocation(const QString &text) const
{
    const auto target = coordinateTarget(text, m_mapCenter);
    return target ? QVariant::fromValue(target->location) : QVariant();
}

QVariantMap MapSearch::coordinateMapTarget(const QString &text) const
{
    if (const auto target = coordinateTarget(text, m_mapCenter)) {
        return {{QStringLiteral("location"), target->location},
                {QStringLiteral("zoom"), target->zoom}};
    }
    return {};
}

QString MapSearch::incompleteLatitude(const QString &text) const
{
    // A single leading latitude is a cue to complete the pair, not a map result.
    static const QRegularExpression latitudePattern(QStringLiteral(
        "\\A(?:([NS])\\s*)?(-?[0-9]+(?:\\.[0-9]*)?)[\\s,;]*\\z"),
        QRegularExpression::CaseInsensitiveOption);
    const auto match = latitudePattern.match(text.trimmed());
    if (!match.hasMatch())
        return {};

    auto latitude = match.captured(2);
    const auto hemisphere = match.captured(1);
    bool ok = false;
    const double value = latitude.toDouble(&ok);
    if (!ok || std::abs(value) > 90 || (!hemisphere.isEmpty() && latitude.startsWith(u'-')))
        return {};
    if (hemisphere.compare(QLatin1String("S"), Qt::CaseInsensitive) == 0)
        latitude.prepend(u'-');
    return latitude;
}

bool MapSearch::busy() const
{
    return m_busy;
}

int MapSearch::searchRadius() const
{
    int radius = 10000;
    for (int i = 0; i < m_radiusLevel - 1; ++i)
        radius *= i % 2 == 0 ? 2 : 3;
    return radius;
}

bool MapSearch::canSearchMore() const
{
    const auto querySize = m_query.trimmed().size();
    const bool namedSearch = !m_favoriteGroup && m_addressPath.isEmpty()
        && (m_addressMode == Postcode ? querySize > 0 : querySize >= 2)
        && !(coordinatesAllowed() && shortPlusCodeLocality(m_query, m_mapCenter))
        && !CoordinateFormats::recoverShortPlusCode(m_query, m_mapCenter) && !parseLocation(m_query);
    return m_collection && (!m_category.isEmpty() || namedSearch) && !m_busy && m_radiusLevel < 7;
}

void MapSearch::searchMore()
{
    if (!canSearchMore())
        return;
    ++m_radiusLevel;
    emit searchRadiusChanged();
    queueSearch(false, true);
}

void MapSearch::enterCategorySuggestion(int row)
{
    if (row < 0 || row >= m_results.size() || m_results.at(row).categorySuggestion.isEmpty())
        return;
    const auto category = m_results.at(row).categorySuggestion;
    if (!poiQuery(category))
        return;
    clearQuery();
    selectCategory(category);
}

void MapSearch::resetSearchRadius()
{
    if (m_radiusLevel == 1)
        return;
    m_radiusLevel = 1;
    emit searchRadiusChanged();
}

QVariantList MapSearch::categories() const
{
    QVariantList result;
    for (auto entry = m_customFilters.cbegin(); entry != m_customFilters.cend(); ++entry)
        result.append(QVariantMap{{QStringLiteral("key"), entry.key()}, {QStringLiteral("title"), entry->title},
                                  {QStringLiteral("custom"), true},
                                  {QStringLiteral("overlayIcon"), poiOverlayIcon(entry.key())}});
    for (const auto &filters : m_pluginFilters) {
        for (auto entry = filters.cbegin(); entry != filters.cend(); ++entry)
            result.append(QVariantMap{{QStringLiteral("key"), entry.key()}, {QStringLiteral("title"), entry->title},
                                      {QStringLiteral("overlayIcon"), poiOverlayIcon(entry.key())}});
    }
    for (const auto &entry : poiCatalog().filters)
        result.append(QVariantMap{{QStringLiteral("key"), entry.key}, {QStringLiteral("title"), entry.title},
                                  {QStringLiteral("overlayIcon"), poiOverlayIcon(entry.key)}});
    return result;
}

QVariantList MapSearch::recentCategories() const
{
    QVariantList result;
    const auto available = categories();
    for (const auto &key : m_recentCategories) {
        bool found = false;
        for (const auto &value : available) {
            if (value.toMap().value(QStringLiteral("key")).toString() == key) {
                result.append(value);
                found = true;
                break;
            }
        }
        if (found)
            continue;
        const auto &searchableFilters = poiCatalog().searchableFilters;
        const auto filter = std::find_if(searchableFilters.cbegin(), searchableFilters.cend(),
                                         [&key](const auto &entry) { return entry.key == key; });
        if (filter != searchableFilters.cend()) {
            const auto name = key.section(QLatin1Char('/'), -1);
            result.append(QVariantMap{{QStringLiteral("key"), key},
                                      {QStringLiteral("title"), poiTypePhrase(name)},
                                      {QStringLiteral("overlayIcon"), poiOverlayIcon(name)}});
            continue;
        }
        const auto &searchableCategories = poiCatalog().searchableCategories;
        const auto category = std::find_if(searchableCategories.cbegin(), searchableCategories.cend(),
                                           [&key](const auto &entry) { return entry.key == key; });
        if (category != searchableCategories.cend()) {
            const auto name = category->categories.cbegin().key();
            result.append(QVariantMap{{QStringLiteral("key"), key},
                                      {QStringLiteral("title"), poiTypePhrase(name)},
                                      {QStringLiteral("overlayIcon"), poiOverlayIcon(name)}});
            continue;
        }
        const auto &types = poiCatalog().searchableTypes;
        const auto type = std::find_if(types.cbegin(), types.cend(),
                                       [&key](const auto &entry) { return entry.key == key; });
        if (type != types.cend()) {
            const auto &name = type->categories.cbegin().value().first();
            result.append(QVariantMap{{QStringLiteral("key"), key},
                                      {QStringLiteral("title"), poiTypePhrase(name)},
                                      {QStringLiteral("overlayIcon"), poiOverlayIcon(name)}});
        }
    }
    return result;
}

QString MapSearch::categoryTitle(const QString &key) const
{
    for (const auto &item : categories()) {
        const auto entry = item.toMap();
        if (entry.value(QStringLiteral("key")).toString() == key)
            return entry.value(QStringLiteral("title")).toString();
    }
    for (const auto &entry : poiCatalog().searchableTypes) {
        if (entry.key == key)
            return poiTypePhrase(entry.categories.cbegin().value().first());
    }
    for (const auto &entry : poiCatalog().searchableFilters) {
        if (entry.key == key)
            return poiTypePhrase(key.section(QLatin1Char('/'), -1));
    }
    for (const auto &entry : poiCatalog().searchableCategories) {
        if (entry.key == key)
            return poiTypePhrase(entry.categories.cbegin().key());
    }
    return {};
}

void MapSearch::selectCategory(const QString &category)
{
    setCategory(category);
    if (category.isEmpty() || m_category != category
        || (m_settings && !m_settings->value(QStringLiteral("search/historyEnabled"), true).toBool()))
        return;
    auto recent = m_recentCategories;
    recent.removeAll(category);
    recent.prepend(category);
    while (recent.size() > 10)
        recent.removeLast();
    saveRecentCategories(recent);
}

void MapSearch::removeRecentCategory(const QString &category)
{
    auto recent = m_recentCategories;
    if (!recent.removeAll(category))
        return;
    saveRecentCategories(recent);
}

void MapSearch::clearRecentCategories()
{
    if (m_recentCategories.isEmpty())
        return;
    saveRecentCategories({});
}

bool MapSearch::clearSearchHistory(SearchHistory *history)
{
    if (!history)
        return false;
    const auto previous = m_recentCategories;
    if (!previous.isEmpty() && !saveRecentCategories({}))
        return false;
    if (history->clear())
        return true;
    if (!previous.isEmpty() && !saveRecentCategories(previous))
        setFilterError(tr("Could not restore recent POI filters after clearing history failed."));
    return false;
}

bool MapSearch::saveRecentCategories(const QStringList &categories)
{
    setFilterError({});
    if (m_settings) {
        const auto key = QStringLiteral("search/recentPoiFilters");
        const auto previous = m_settings->value(key);
        const bool existed = m_settings->contains(key);
        m_settings->setValue(key, categories);
        m_settings->sync();
        if (m_settings->status() != QSettings::NoError) {
            if (existed)
                m_settings->setValue(key, previous);
            else
                m_settings->remove(key);
            setFilterError(tr("Could not save recent POI filters."));
            return false;
        }
    }
    m_recentCategories = categories;
    emit categoriesChanged();
    return true;
}

QVariantList MapSearch::filterableCategories() const
{
    const auto &catalog = poiCatalog().types;
    QVariantList result;
    auto keys = catalog.keys();
    std::sort(keys.begin(), keys.end(), [](const auto &a, const auto &b) {
        return poiTitle(a).localeAwareCompare(poiTitle(b)) < 0;
    });
    for (const auto &key : keys) {
        QVariantList types;
        auto subtypes = catalog.value(key);
        std::sort(subtypes.begin(), subtypes.end(), [](const auto &a, const auto &b) {
            return poiTitle(a).localeAwareCompare(poiTitle(b)) < 0;
        });
        for (const auto &type : subtypes)
            types.append(QVariantMap{{QStringLiteral("key"), type}, {QStringLiteral("title"), poiTitle(type)}});
        result.append(QVariantMap{{QStringLiteral("key"), key}, {QStringLiteral("title"), poiTitle(key)},
                                  {QStringLiteral("types"), types}, {QStringLiteral("overlayIcon"), poiOverlayIcon(key)}});
    }
    return result;
}

QVariantList MapSearch::filterableConditions(const QVariantMap &categories) const
{
    QVariantList result;
    const auto available = availableConditionGroups(validatedCategories(categories));
    const auto &conditions = poiCatalog().conditions;
    for (const auto &group : available) {
        QVariantList values;
        const auto groupTitle = poiTitle(group);
        for (const auto &value : conditions.value(group)) {
            values.append(QVariantMap{{QStringLiteral("key"), value.key},
                                      {QStringLiteral("title"), poiTitle(value.key)}});
        }
        if (!values.isEmpty())
            result.append(QVariantMap{{QStringLiteral("key"), group}, {QStringLiteral("title"), groupTitle},
                                     {QStringLiteral("values"), values}});
    }
    std::sort(result.begin(), result.end(), [](const QVariant &left, const QVariant &right) {
        const auto title = QStringLiteral("title");
        return left.toMap().value(title).toString().localeAwareCompare(right.toMap().value(title).toString()) < 0;
    });
    return result;
}

QVariantMap MapSearch::customFilter(const QString &id) const
{
    const auto filter = m_customFilters.constFind(id);
    if (filter == m_customFilters.cend())
        return {};
    return {{QStringLiteral("title"), filter->title}, {QStringLiteral("name"), filter->name},
            {QStringLiteral("categories"), exportCategories(filter->categories)},
            {QStringLiteral("conditions"), exportConditions(filter->conditions)}};
}

std::optional<QMap<QString, MapSearch::CustomFilter>> MapSearch::readPluginFilters(const QString &owner,
                                                                                 const QJsonArray &items)
{
    // Android derives these tokens from the current locale's resource strings.
    // Keep recognizing them for locales without an osmlin translation catalog.
    const struct {
        QLocale::Language language;
        const char *openNow;
        const char *openAlways;
    } androidTokens[] = {
        {QLocale::Spanish, "abierto_ahora", "abierto_24/7"},
        {QLocale::Italian, "aperto_adesso", "aperto_24/7"},
        {QLocale::Polish, "otwarte_teraz", "otwarte_24/7"},
        {QLocale::Czech, "otevřeno_nyní", "otevřeno_non-stop"},
        {QLocale::Swedish, "öppna", "öppet_24/7"},
        {QLocale::Finnish, "avoinna_nyt", "avoinna_24/7"},
        {QLocale::Dutch, "nu_geopend", "24/7_geopend"},
    };
    auto openToken = QCoreApplication::translate("PluginPoiTokens", "Open now").toLower().replace(u' ', u'_');
    auto alwaysToken = QCoreApplication::translate("PluginPoiTokens", "Open 24/7").toLower().replace(u' ', u'_');
    const auto language = QLocale().language();
    for (const auto &tokens : androidTokens) {
        if (tokens.language == language) {
            openToken = QString::fromUtf8(tokens.openNow);
            alwaysToken = QString::fromUtf8(tokens.openAlways);
            break;
        }
    }
    // Both Android Portuguese resource variants use the same open-now token.
    // Their 24-hour tokens differ by territory and need separate handling.
    if (language == QLocale::Portuguese)
        openToken = QStringLiteral("aberto_agora");

    QMap<QString, CustomFilter> filters;
    for (const auto &value : items) {
        const auto item = value.toObject();
        const auto id = item.value(QStringLiteral("filterId")).toString();
        const auto title = item.value(QStringLiteral("name")).toString().simplified();
        const auto key = QStringLiteral("plugin:%1/%2").arg(owner, id);
        if (id.isEmpty() || id.size() > 256 || title.isEmpty() || filters.contains(key))
            continue;
        const auto accepted = QJsonDocument::fromJson(item.value(QStringLiteral("acceptedTypes")).toString().toUtf8());
        const auto categories = validatedCategories(accepted.object().toVariantMap());
        if (categories.isEmpty())
            continue;
        PoiConditions conditions;
        QStringList nameWords;
        const auto available = availableConditionGroups(categories);
        const auto words = item.value(QStringLiteral("filterByName")).toString().simplified().split(u' ', Qt::SkipEmptyParts);
        for (const auto &word : words) {
            if (word.compare(QLatin1String("open_now"), Qt::CaseInsensitive) == 0
                || word.compare(openToken, Qt::CaseInsensitive) == 0)
                conditions.openNow = true;
            else if (word.compare(QLatin1String("open_24/7"), Qt::CaseInsensitive) == 0
                     || word.compare(alwaysToken, Qt::CaseInsensitive) == 0)
                conditions.openAlways = true;
            else {
                // Android's stable additional key spelling replaces underscores
                // with colons. Only consume unambiguous, applicable keys.
                QList<QPair<QString, PoiCondition>> matches;
                for (const auto &group : available) {
                    for (const auto &condition : poiCatalog().conditions.value(group)) {
                        auto token = condition.key;
                        token.replace(u'_', u':');
                        if (word.contains(u':') && word.compare(token, Qt::CaseInsensitive) == 0)
                            matches.append({group, condition});
                    }
                }
                if (matches.size() == 1)
                    conditions.groups[matches.first().first].append(matches.first().second);
                else
                    nameWords.append(word);
            }
        }
        filters.insert(key, {title, nameWords.join(u' '), categories, conditions});
    }
    return filters;
}

void MapSearch::setPluginFilters(const QString &owner, QMap<QString, CustomFilter> filters)
{
    const bool active = m_pluginFilters.value(owner).contains(m_category);
    if (filters.isEmpty())
        m_pluginFilters.remove(owner);
    else
        m_pluginFilters.insert(owner, std::move(filters));
    if (active) {
        if (poiQuery(m_category))
            queueSearch();
        else
            setCategory({});
    } else if (m_addressMode == Everywhere && m_category.isEmpty() && !m_query.trimmed().isEmpty())
        queueSearch();
    emit categoriesChanged();
}

QString MapSearch::saveCustomFilter(const QString &id, const QString &title, const QString &name,
                                    const QVariantMap &categories, const QVariantMap &conditions)
{
    setFilterError({});
    const auto checked = validatedCategories(categories);
    if (checked.isEmpty()) {
        setFilterError(tr("Select at least one POI category or type."));
        return {};
    }
    const auto label = title.simplified();
    if (label.isEmpty()) {
        setFilterError(tr("Enter a name for the filter."));
        return {};
    }
    if (!id.isEmpty() && !m_customFilters.contains(id)) {
        setFilterError(tr("This POI filter no longer exists."));
        return {};
    }
    // PoiUIFilter derives the ID when creating a filter and keeps it when editing.
    const auto key = id.isEmpty() ? QStringLiteral("user_") + QString(label).replace(u' ', u'_').toLower() : id;
    if (key == QStringLiteral("user_custom_id") || key == QStringLiteral("user_by_name")) {
        setFilterError(tr("Choose another filter name."));
        return {};
    }
    if (id.isEmpty() && m_customFilters.contains(key)) {
        setFilterError(tr("A POI filter with this name already exists."));
        return {};
    }
    const auto previous = m_customFilters;
    m_customFilters.insert(key, {label, name.simplified(), checked, validatedConditions(checked, conditions)});
    if (!saveCustomFilters()) {
        m_customFilters = previous;
        return {};
    }
    emit categoriesChanged();
    if (m_category == key)
        queueSearch();
    return key;
}

bool MapSearch::removeCustomFilter(const QString &id)
{
    setFilterError({});
    const auto filter = m_customFilters.constFind(id);
    if (filter == m_customFilters.cend())
        return false;
    const auto previous = *filter;
    m_customFilters.remove(id);
    if (!saveCustomFilters()) {
        m_customFilters.insert(id, previous);
        return false;
    }
    if (m_category == id)
        setCategory({});
    auto recent = m_recentCategories;
    recent.removeAll(id);
    if (recent != m_recentCategories)
        saveRecentCategories(recent);
    emit categoriesChanged();
    return true;
}

void MapSearch::setFilterError(const QString &error)
{
    if (m_filterError == error)
        return;
    m_filterError = error;
    emit filterErrorChanged();
}

bool MapSearch::saveCustomFilters()
{
    if (!m_settings)
        return true;
    QVariantMap saved;
    for (auto entry = m_customFilters.cbegin(); entry != m_customFilters.cend(); ++entry)
        saved.insert(entry.key(), customFilter(entry.key()));
    const auto key = QStringLiteral("search/poiFilters");
    const auto previous = m_settings->value(key);
    const bool existed = m_settings->contains(key);
    m_settings->setValue(key, saved);
    m_settings->sync();
    if (m_settings->status() == QSettings::NoError)
        return true;
    if (existed)
        m_settings->setValue(key, previous);
    else
        m_settings->remove(key);
    setFilterError(tr("Could not save POI filters."));
    return false;
}

QString MapSearch::category() const
{
    return m_category;
}

void MapSearch::setCategory(const QString &category)
{
    if (m_category == category || (!category.isEmpty() && !poiQuery(category)))
        return;
    m_category = category;
    resetSearchRadius();
    if (!category.isEmpty() && m_favoriteGroup) {
        m_favoriteGroup.reset();
        m_favoriteGroupQuery.clear();
        clearQuery();
        emit favoriteScopeChanged();
    }
    if (!category.isEmpty() && m_addressMode != Everywhere) {
        m_addressMode = Everywhere;
        m_addressPath.clear();
        emit addressScopeChanged();
    }
    emit categoryChanged();
    emit searchRadiusChanged();
    queueSearch();
}

QString MapSearch::addressScope() const
{
    return m_addressPath.isEmpty() ? QString()
        : m_addressPath.constLast().constFirst()->getName(searchLanguage(), false);
}

void MapSearch::clearQuery()
{
    resetSearchRadius();
    if (m_query.isEmpty())
        return;
    m_query.clear();
    emit queryChanged();
}

void MapSearch::browseAddresses(AddressMode mode)
{
    if (m_addressMode == mode && m_addressPath.isEmpty() && m_category.isEmpty() && !m_favoriteGroup)
        return;
    resetSearchRadius();
    if (m_favoriteGroup) {
        m_favoriteGroup.reset();
        m_favoriteGroupQuery.clear();
        clearQuery();
        emit favoriteScopeChanged();
    }
    m_addressMode = mode;
    m_addressPath.clear();
    if (!m_category.isEmpty()) {
        m_category.clear();
        emit categoryChanged();
    }
    if (mode != Everywhere)
        clearQuery();
    emit addressScopeChanged();
    queueSearch();
}

bool MapSearch::enterAddress(int row)
{
    if (row < 0 || row >= m_results.size() || m_results.at(row).addressSources.isEmpty())
        return false;
    const auto &result = m_results.at(row);
    const auto &address = *result.addressSources.constFirst();
    if (address.addressType == OsmAnd::AddressType::StreetGroup) {
        const auto type = static_cast<const OsmAnd::StreetGroup &>(address).type;
        if (type == OsmAnd::ObfAddressStreetGroupSubtype::City || type == OsmAnd::ObfAddressStreetGroupSubtype::Town) {
            const auto region = regionFor(address, m_collection->getObfFiles());
            if (!region.isEmpty() && (!m_lastCity || m_lastCity->region != region || m_lastCity->id != address.id.id)) {
                m_lastCity = LastCity{result.title, region, address.id.id, result.location};
                if (m_settings) {
                    m_settings->setValue(QStringLiteral("search/lastCity"), QVariantMap{
                        {QStringLiteral("name"), result.title}, {QStringLiteral("region"), region},
                        {QStringLiteral("id"), QVariant::fromValue(m_lastCity->id)},
                        {QStringLiteral("location"), result.location}});
                }
                emit lastCityChanged();
            }
        }
    }
    enterAddressSources(result.addressSources);
    return true;
}

QString MapSearch::favoriteScope() const
{
    if (!m_favoriteGroup)
        return {};
    return m_favoriteGroup->isEmpty() ? tr("Favorites") : *m_favoriteGroup;
}

bool MapSearch::canEnterFavoriteGroup(int row) const
{
    return row >= 0 && row < m_results.size() && m_results.at(row).favoriteGroup.has_value();
}

bool MapSearch::enterFavoriteGroup(int row)
{
    if (!canEnterFavoriteGroup(row))
        return false;
    m_favoriteGroup = m_results.at(row).favoriteGroup;
    m_favoriteGroupQuery = m_query;
    clearQuery();
    emit favoriteScopeChanged();
    queueSearch();
    return true;
}

void MapSearch::leaveFavoriteGroup()
{
    if (!m_favoriteGroup)
        return;
    m_favoriteGroup.reset();
    emit favoriteScopeChanged();
    const auto query = std::exchange(m_favoriteGroupQuery, {});
    if (m_query != query)
        setQuery(query);
    else
        queueSearch();
}

void MapSearch::enterAddressSources(AddressSources sources)
{
    m_addressPath.append(std::move(sources));
    clearQuery();
    emit addressScopeChanged();
    queueSearch();
}

QString MapSearch::lastCityName() const
{
    return m_lastCity ? m_lastCity->name : QString();
}

void MapSearch::setSettings(QSettings &settings)
{
    m_settings = &settings;
    const auto filters = settings.value(QStringLiteral("search/poiFilters")).toMap();
    const bool hadCustomFilter = m_customFilters.contains(m_category);
    m_customFilters.clear();
    for (auto entry = filters.cbegin(); entry != filters.cend(); ++entry) {
        const auto filter = entry.value().toMap();
        const auto title = filter.value(QStringLiteral("title")).toString().simplified();
        const auto categories = validatedCategories(filter.value(QStringLiteral("categories")).toMap());
        if (entry.key().startsWith(QStringLiteral("user_")) && entry.key() != QStringLiteral("user_custom_id")
            && entry.key() != QStringLiteral("user_by_name") && !title.isEmpty() && !categories.isEmpty()) {
            const auto conditions = validatedConditions(categories, filter.value(QStringLiteral("conditions")).toMap());
            m_customFilters.insert(entry.key(), {title, filter.value(QStringLiteral("name")).toString().simplified(),
                                                categories, conditions});
        }
    }
    m_recentCategories.clear();
    const auto savedRecent = settings.value(QStringLiteral("search/recentPoiFilters")).toStringList();
    for (const auto &savedKey : savedRecent) {
        auto key = savedKey;
        if (!poiQuery(key) && !key.startsWith(QStringLiteral("plugin:"))) {
            QString uniqueType;
            bool ambiguous = false;
            for (const auto &entry : poiCatalog().searchableTypes) {
                if (entry.categories.cbegin().value().first() != key)
                    continue;
                if (!uniqueType.isEmpty()) {
                    ambiguous = true;
                    break;
                }
                uniqueType = entry.key;
            }
            if (!ambiguous && !uniqueType.isEmpty())
                key = uniqueType;
        }
        if (m_recentCategories.size() >= 10)
            break;
        if (m_recentCategories.contains(key))
            continue;
        if (!key.isEmpty() && (poiQuery(key) || key.startsWith(QStringLiteral("plugin:"))))
            m_recentCategories.append(key);
    }
    if (hadCustomFilter && !m_customFilters.contains(m_category))
        setCategory({});
    else if (hadCustomFilter)
        queueSearch();
    emit categoriesChanged();
    const auto saved = settings.value(QStringLiteral("search/lastCity")).toMap();
    const auto previousCity = m_lastCity;
    m_lastCity.reset();
    if (!saved.value(QStringLiteral("name")).toString().isEmpty()) {
        m_lastCity = LastCity{saved.value(QStringLiteral("name")).toString(), saved.value(QStringLiteral("region")).toString(),
                             saved.value(QStringLiteral("id")).toULongLong(), saved.value(QStringLiteral("location")).toPointF()};
        emit lastCityChanged();
    } else if (previousCity)
        emit lastCityChanged();
}

void MapSearch::enterLastCity()
{
    if (!m_lastCity || !m_collection || m_addressMode != Address || !m_addressPath.isEmpty())
        return;
    clearQuery();
    queueSearch(true);
}

void MapSearch::leaveAddress()
{
    if (m_addressPath.isEmpty()) {
        browseAddresses(Address);
        return;
    }
    m_addressPath.removeLast();
    clearQuery();
    emit addressScopeChanged();
    queueSearch();
}

void MapSearch::setCenter(const QPointF &center)
{
    if (m_mapCenter == center)
        return;
    m_mapCenter = center;
    if (coordinatesAllowed() && (shortPlusCodeLocality(m_query, m_mapCenter)
        || CoordinateFormats::recoverShortPlusCode(m_query, m_mapCenter)))
        queueSearch();
}

MapSearch::Origin MapSearch::searchOrigin() const
{
    return m_originSessions.isEmpty() ? Origin{m_mapCenter, true} : m_originSessions.last().origin;
}

void MapSearch::beginOriginSession(QObject *owner, const QPointF &origin, bool mapCenter)
{
    if (!owner || std::any_of(m_originSessions.cbegin(), m_originSessions.cend(),
            [owner](const auto &session) { return session.owner == owner; }))
        return;
    const auto previous = searchOrigin();
    connect(owner, &QObject::destroyed, this, [this, owner] { endOriginSession(owner); });
    m_originSessions.append({owner, {origin, mapCenter}});
    refreshSearchOrigin(previous);
}

void MapSearch::endOriginSession(QObject *owner)
{
    const auto previous = searchOrigin();
    const auto removed = m_originSessions.removeIf([owner](const auto &session) { return session.owner == owner; });
    if (removed)
        refreshSearchOrigin(previous);
}

void MapSearch::searchAround(QObject *owner, const QPointF &origin, bool mapCenter)
{
    if (m_originSessions.isEmpty() || m_originSessions.last().owner != owner)
        return;
    const auto previous = searchOrigin();
    m_originSessions.last().origin = {origin, mapCenter};
    refreshSearchOrigin(previous);
}

void MapSearch::refreshSearchOrigin(const Origin &previous)
{
    const auto current = searchOrigin();
    if (current == previous)
        return;
    resetSearchRadius();
    queueSearch(m_openingLastCity, true);
    if (previous.mapCenter != current.mapCenter)
        emit searchOriginChanged();
}

void MapSearch::setFavorites(Favorites *favorites)
{
    if (m_favorites == favorites)
        return;
    if (m_favorites)
        disconnect(m_favorites, nullptr, this, nullptr);
    m_favorites = favorites;
    if (favorites) {
        connect(favorites, &Favorites::locationsChanged, this, [this] { queueSearch(); });
        connect(favorites, &QObject::destroyed, this, [this] { queueSearch(); });
    }
    queueSearch();
}

void MapSearch::setCollection(std::shared_ptr<const OsmAnd::IObfsCollection> collection)
{
    const bool changed = m_collection != collection;
    if (changed) {
        m_radiusLevel = 1;
        if (!m_addressPath.isEmpty()) {
            m_addressPath.clear();
            clearQuery();
            emit addressScopeChanged();
        }
    }
    m_collection = std::move(collection);
    queueSearch();
    if (changed) {
        emit collectionChanged();
        emit searchRadiusChanged();
    }
}

void MapSearch::lookupQuickActionAddress(const QPointF &location, int requestId)
{
    lookupAddress(location, [this, requestId](const QString &address) {
        emit quickActionAddressReady(requestId, address);
    });
}

void MapSearch::lookupAddress(const QPointF &location, std::function<void(const QString &)> completion)
{
    const auto collection = m_collection;
    const auto language = searchLanguage();
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [watcher, completion = std::move(completion)] {
        const auto address = watcher->result();
        watcher->deleteLater();
        completion(address);
    });
    watcher->setFuture(QtConcurrent::run([collection, location, language] {
        if (!collection || !std::isfinite(location.x()) || !std::isfinite(location.y())
            || qAbs(location.x()) > 180 || qAbs(location.y()) > 90)
            return QString();
        OsmAnd::ReverseGeocoder geocoder(collection, std::make_shared<OsmAnd::RoadLocator>(collection));
        OsmAnd::ReverseGeocoder::Criteria criteria;
        criteria.latLon = OsmAnd::LatLon(location.y(), location.x());
        const auto result = geocoder.performSearch(criteria);
        if (!result)
            return QString();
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
            address = tr("Near %1").arg(address);
        return address;
    }));
}

bool MapSearch::PoiQuery::matches(const OsmAnd::Amenity &place) const
{
    bool categoryMatches = false;
    for (const auto &category : place.getDecodedCategories()) {
        const auto it = categories.constFind(category.category);
        if (it != categories.cend() && (it->isEmpty() || it->contains(category.subcategory))) {
            categoryMatches = true;
            break;
        }
    }
    return categoryMatches && matchesPoi(place, !name.isEmpty(), name, conditions, QDateTime::currentDateTime());
}

std::optional<MapSearch::PoiQuery> MapSearch::poiQuery(const QString &category) const
{
    const auto custom = m_customFilters.constFind(category);
    if (custom != m_customFilters.cend())
        return PoiQuery{m_collection, custom->categories, custom->name, searchLanguage(), custom->conditions};
    for (const auto &filters : m_pluginFilters) {
        const auto filter = filters.constFind(category);
        if (filter != filters.cend())
            return PoiQuery{m_collection, filter->categories, filter->name, searchLanguage(), filter->conditions};
    }

    const auto &filters = poiCatalog().filters;
    const auto selected = std::find_if(filters.cbegin(), filters.cend(),
                                       [&category](const auto &entry) { return entry.key == category; });
    if (selected != filters.cend())
        return PoiQuery{m_collection, selected->categories, {}, searchLanguage(), {}};
    const auto &searchableFilters = poiCatalog().searchableFilters;
    const auto filter = std::find_if(searchableFilters.cbegin(), searchableFilters.cend(),
                                     [&category](const auto &entry) { return entry.key == category; });
    if (filter != searchableFilters.cend())
        return PoiQuery{m_collection, filter->categories, {}, searchLanguage(), {}};
    const auto &searchableCategories = poiCatalog().searchableCategories;
    const auto selectedCategory = std::find_if(searchableCategories.cbegin(), searchableCategories.cend(),
                                               [&category](const auto &entry) { return entry.key == category; });
    if (selectedCategory != searchableCategories.cend())
        return PoiQuery{m_collection, selectedCategory->categories, {}, searchLanguage(), {}};
    const auto &types = poiCatalog().searchableTypes;
    const auto type = std::find_if(types.cbegin(), types.cend(),
                                   [&category](const auto &entry) { return entry.key == category; });
    if (type != types.cend())
        return PoiQuery{m_collection, type->categories, {}, searchLanguage(), {}};
    return std::nullopt;
}

QList<MapSearch::Result> MapSearch::favoriteResults() const
{
    const auto query = m_query.simplified();
    if (!m_favorites || m_addressMode != Everywhere || !m_category.isEmpty()
        || (!m_favoriteGroup && query.isEmpty()))
        return {};

    using Mode = OsmAnd::StringMatcherMode;
    const OsmAnd::CollatorStringMatcher nameMatcher(query, Mode::CHECK_CONTAINS);
    const auto firstWord = query.section(QLatin1Char(' '), 0, 0);
    const OsmAnd::CollatorStringMatcher groupMatcher(firstWord, Mode::CHECK_STARTS_FROM_SPACE);
    QMap<QString, QList<Favorites::SearchPoint>> groups;
    for (const auto &point : m_favorites->searchPoints())
        groups[point.group].append(point);

    QList<Result> results;
    for (auto group = groups.cbegin(); group != groups.cend(); ++group) {
        if (m_favoriteGroup && group.key() != *m_favoriteGroup)
            continue;
        const auto title = group.key().isEmpty() ? tr("Favorites") : group.key();
        const bool groupMatch = !m_favoriteGroup && groupMatcher.matches(title);
        if (groupMatch && group->size() >= 5) {
            Result result{title, tr("Favorite group"), {}, 0, true};
            result.favoriteGroup = group.key();
            results.append(std::move(result));
        }
        for (const auto &point : *group) {
            if (query.size() <= 1 || (groupMatch && group->size() < 5) || nameMatcher.matches(point.name)) {
                Result result{point.name, title, point.location, 0, true};
                result.favorite = true;
                result.shareAddress = point.address;
                results.append(std::move(result));
            }
        }
    }
    return results;
}

QList<MapSearch::Result> MapSearch::matchingPoiSuggestions(const QList<PoiSuggestionCandidate> &candidates,
                                                          const QString &query)
{
    const OsmAnd::CollatorStringMatcher matcher(query, OsmAnd::StringMatcherMode::CHECK_STARTS_FROM_SPACE);
    QList<Result> matches;
    QHash<QString, qsizetype> positions;
    for (const auto &candidate : candidates) {
        if (!std::any_of(candidate.names.cbegin(), candidate.names.cend(),
                         [&](const auto &name) { return matcher.matches(name.trimmed()); }))
            continue;
        Result result{candidate.title, tr("POI category"), {}, 0, true};
        result.categorySuggestion = candidate.id;
        const auto found = positions.constFind(candidate.rawKey);
        if (found == positions.cend()) {
            positions.insert(candidate.rawKey, matches.size());
            matches.append(std::move(result));
        } else {
            matches[*found] = std::move(result);
        }
    }
    return matches;
}

QList<MapSearch::Result> MapSearch::localResults() const
{
    QList<Result> results;
    const auto query = m_query.simplified();
    if (m_addressMode == Everywhere && m_category.isEmpty() && !m_favoriteGroup && query.size() >= 2) {
        const OsmAnd::CollatorStringMatcher matcher(query, OsmAnd::StringMatcherMode::CHECK_STARTS_FROM_SPACE);
        const auto appendSuggestion = [&](const QString &key, const QString &title) {
            Result result{title, tr("POI category"), {}, 0, true};
            result.categorySuggestion = key;
            results.append(std::move(result));
        };
        const auto appendMatchingFilters = [&](const auto &filters) {
            for (auto entry = filters.cbegin(); entry != filters.cend(); ++entry) {
                if (matcher.matches(entry->title) || matcher.matches(entry.key()))
                    appendSuggestion(entry.key(), entry->title);
            }
        };
        appendMatchingFilters(m_customFilters);
        for (const auto &filters : m_pluginFilters)
            appendMatchingFilters(filters);
        const QLocale locale;
        for (const auto &entry : poiCatalog().filters) {
            const auto phrases = localizedPoiTypePhrases(entry.key, locale).split(u';', Qt::SkipEmptyParts);
            const auto matchesPhrase = [&](const QString &phrase) { return matcher.matches(phrase.trimmed()); };
            if (matcher.matches(entry.title) || matcher.matches(entry.key)
                || matcher.matches(poiTypePhrase(entry.key, QLocale::c()))
                || std::any_of(phrases.cbegin(), phrases.cend(), matchesPhrase))
                appendSuggestion(entry.key, entry.title);
        }
        QList<PoiSuggestionCandidate> candidates;
        for (const auto &entry : poiCatalog().searchableCategories) {
            const auto name = entry.categories.cbegin().key();
            auto names = localizedPoiTypePhrases(name, locale).split(u';', Qt::SkipEmptyParts);
            names << entry.title << name << poiTypePhrase(name, QLocale::c());
            candidates.append({name, entry.key, poiTypePhrase(name, locale), names});
        }
        for (const auto &entry : poiCatalog().searchableFilters) {
            const auto name = entry.key.section(QLatin1Char('/'), -1);
            auto names = localizedPoiTypePhrases(name, locale).split(u';', Qt::SkipEmptyParts);
            names << entry.title << name << poiTypePhrase(name, QLocale::c());
            candidates.append({name, entry.key, poiTypePhrase(name, locale), names});
        }
        for (const auto &entry : poiCatalog().searchableTypes) {
            const auto typeName = entry.categories.cbegin().value().first();
            const auto &filters = poiCatalog().filters;
            if (std::any_of(filters.cbegin(), filters.cend(), [&](const auto &filter) {
                    return filter.key == typeName && filter.categories == entry.categories;
                }))
                continue;
            auto names = localizedPoiTypePhrases(typeName, locale).split(u';', Qt::SkipEmptyParts);
            names << entry.title << typeName << poiTypePhrase(typeName, QLocale::c());
            candidates.append({typeName, entry.key, poiTypePhrase(typeName, locale), names});
        }
        results.append(matchingPoiSuggestions(candidates, query));
    }
    results.append(favoriteResults());
    return results;
}

bool MapSearch::coordinatesAllowed() const
{
    return !m_favoriteGroup && m_category.isEmpty() && m_addressPath.isEmpty()
        && (m_addressMode == Everywhere || m_addressMode == Address);
}

void MapSearch::queueSearch(bool openingLastCity, bool preserveResults)
{
    ++m_queryGeneration;
    m_openingLastCity = openingLastCity;
    if (m_controller)
        m_controller->abort();
    // SearchLocationAndUrlAPI gives a complete coordinate priority over names.
    const bool allowCoordinates = coordinatesAllowed();
    const auto locality = allowCoordinates ? shortPlusCodeLocality(m_query, m_mapCenter) : std::nullopt;
    const bool lookUpLocality = locality && !locality->name.isEmpty() && m_collection;
    std::optional<CoordinateTarget> target;
    if (locality && !lookUpLocality)
        target = CoordinateTarget{locality->fallback};
    else if (!locality && allowCoordinates)
        target = coordinateTarget(m_query, m_mapCenter);
    if (target) {
        m_queued = false;
        m_debounce.stop();
        setResults({coordinateResult(target->location, target->zoom)}, searchOrigin());
        setBusy(false);
        return;
    }
    const auto querySize = m_query.trimmed().size();
    m_queued = !m_favoriteGroup && m_collection
        && (!m_category.isEmpty() || !m_addressPath.isEmpty() || m_addressMode == Address
        || m_addressMode == City || (m_addressMode == Postcode ? querySize > 0 : querySize >= 2));
    if (!preserveResults || !m_queued)
        setResults(lookUpLocality ? QList<Result>{} : localResults(), searchOrigin());
    setBusy(m_queued);
    if (m_queued)
        m_debounce.start();
    else
        m_debounce.stop();
}

void MapSearch::startSearch()
{
    if (m_controller || !m_queued)
        return;
    m_queued = false;
    m_runningOrigin = searchOrigin();
    if (coordinatesAllowed()) {
        if (const auto locality = shortPlusCodeLocality(m_query, m_mapCenter)) {
            m_controller = std::make_shared<OsmAnd::SimpleQueryController>();
            m_worker.setFuture(QtConcurrent::run(findPlusCodeLocation, m_collection, *locality,
                                                 m_mapCenter, searchLanguage(), m_controller));
            return;
        }
    }
    PoiCategories categoryFilter;
    QString savedName;
    PoiConditions conditions;
    if (!m_category.isEmpty()) {
        const auto filter = poiQuery(m_category);
        if (!filter) {
            setBusy(false);
            return;
        }
        categoryFilter = filter->categories;
        savedName = filter->name;
        conditions = filter->conditions;
    }
    m_controller = std::make_shared<OsmAnd::SimpleQueryController>();
    const auto scope = m_addressPath.isEmpty() ? AddressSources{} : m_addressPath.constLast();
    const bool endsWithWordSeparator = !m_query.isEmpty()
        && (m_query.back().isSpace() || m_query.back() == QLatin1Char(',') || m_query.back() == QLatin1Char(';'));
    m_worker.setFuture(QtConcurrent::run(findPlaces, m_collection, m_query.simplified(), m_runningOrigin.point,
         searchLanguage(), categoryFilter, savedName, conditions, searchRadius(), m_addressMode, scope,
         m_openingLastCity ? m_lastCity : std::nullopt, endsWithWordSeparator, m_controller));
}

void MapSearch::setBusy(bool busy)
{
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit busyChanged();
    emit searchRadiusChanged();
}

void MapSearch::setResults(QList<Result> results, const Origin &origin)
{
    const bool originChanged = !(m_resultOrigin == origin);
    if (!m_results.isEmpty() || !results.isEmpty()) {
        beginResetModel();
        m_results = std::move(results);
        m_resultOrigin = origin;
        endResetModel();
    } else {
        m_resultOrigin = origin;
    }
    if (originChanged)
        emit resultOriginChanged();
}
