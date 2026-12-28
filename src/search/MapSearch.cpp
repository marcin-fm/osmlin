#include <OsmAndCore/QtExtensions.h>

#include "search/filters/PoiCatalog.h"
#include "search/filters/PoiFilterStore.h"
#include "search/filters/PluginPoiFilters.h"
#include "MapSearch.h"
#include "local-results/LocalSearchResults.h"
#include "lifecycle/SearchLifecycle.h"
#include "places/PlaceSearch.h"
#include "AddressSearch.h"
#include "places/Favorites.h"
#include "editing/OsmPoiEdits.h"
#include "CoordinateFormats.h"
#include "CoordinateQueryParser.h"
#include "PlusCodeLocality.h"
#include "SearchHistory.h"
#include "HistoryPoiCategoryTitle.h"
#include "category-suggestions/PoiCategorySuggestions.h"
#include "PoiTypePhrase.h"

#include <OsmAndCore.h>
#include <OsmAndCore/Data/Address.h>
#include <OsmAndCore/Data/Amenity.h>
#include "PoiAdditionalNames.h"
#include <OsmAndCore/Data/ObfAddressSectionInfo.h>
#include <OsmAndCore/Data/StreetGroup.h>
#include <OsmAndCore/ICoreResourcesProvider.h>
#include <OsmAndCore/ObfDataInterface.h>
#include <OsmAndCore/Search/AddressesByNameSearch.h>
#include <OsmAndCore/Search/AmenitiesByNameSearch.h>
#include <OsmAndCore/Search/AmenitiesInAreaSearch.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <OsmAndCore/Utilities.h>

#include <QLocale>
#include <QCollator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSet>
#include <QSettings>
#include <QtConcurrentRun>
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <vector>

namespace {
using AddressSearch::regionFor;

QString searchLanguage()
{
    return QLocale().bcp47Name().section(QLatin1Char('-'), 0, 0);
}

QUrl poiOverlayIcon(const QString &key)
{
    const auto path = QStringLiteral("/poi-overlay-icons/mx_%1.png").arg(key);
    if (QFile::exists(u':' + path))
        return QUrl(QStringLiteral("qrc:") + path);
    return QUrl(QStringLiteral("qrc:/poi-overlay-icons/mx_special_custom_category.png"));
}

QString historyPoiCategoryKey(const QString &categoryKey, const QString &subtypeKey)
{
    const auto &registry = sharedPoiCatalog().registry;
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

const PoiFilterRules &poiFilterRules()
{
    return sharedPoiCatalog().rules;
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

bool MapSearch::Result::mergeDuplicate(const Result &candidate)
{
    if (!sameSourcePlace(candidate.source, candidate.location, candidate.title,
                         candidate.poiCategoryKey, candidate.poiSubtypeKey, candidate.poiObjectId))
        return false;
    if (source == Source::Address && !navigationAddress.isEmpty() && !candidate.navigationAddress.isEmpty()
        && navigationAddress != candidate.navigationAddress)
        return false;

    // Copies of a city in an OBF may contain different streets (or no streets).
    for (const auto &address : candidate.addressSources)
        if (!addressSources.contains(address))
            addressSources.append(address);
    wikipedia |= candidate.wikipedia;
    if (osmPoi.isEmpty())
        osmPoi = candidate.osmPoi;
    if (alternateName.isEmpty())
        alternateName = candidate.alternateName;
    if (poiRawId < 0)
        poiRawId = candidate.poiRawId;
    if (shareAddress.isEmpty() && !candidate.shareAddress.isEmpty())
        shareAddress = candidate.shareAddress;
    if (navigationAddress.isEmpty())
        navigationAddress = candidate.navigationAddress;
    return true;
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

MapSearch::MapSearch(QObject *parent)
    : QAbstractListModel(parent), m_lifecycle(std::make_unique<SearchLifecycle>(*this)),
      m_filterStore(std::make_unique<PoiFilterStore>(poiFilterRules())),
      m_pluginFilters(std::make_unique<PluginPoiFilters>(poiFilterRules(), sharedPoiCatalog().rules.conditions)),
      m_originSessions([this] { return m_mapCenter; },
                       [this](const Origin &previous, const Origin &current) {
                           m_lifecycle->originChanged(previous, current);
                       })
{
    connect(m_filterStore.get(), &PoiFilterStore::errorChanged, this, &MapSearch::filterErrorChanged);
    connect(m_filterStore.get(), &PoiFilterStore::recentChanged, this, &MapSearch::categoriesChanged);
}

MapSearch::~MapSearch()
{
    m_lifecycle.reset();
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
    const auto target = CoordinateQueryParser::parseWithCenter(text, m_mapCenter);
    return target ? QVariant::fromValue(target->location) : QVariant();
}

QVariantMap MapSearch::coordinateMapTarget(const QString &text) const
{
    if (const auto target = CoordinateQueryParser::parseWithCenter(text, m_mapCenter)) {
        return {{QStringLiteral("location"), target->location},
                {QStringLiteral("zoom"), target->zoom}};
    }
    return {};
}

QString MapSearch::incompleteLatitude(const QString &text) const
{
    return CoordinateQueryParser::incompleteLatitude(text);
}

bool MapSearch::busy() const
{
    return m_lifecycle->busy();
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
        && !(coordinatesAllowed() && PlusCodeLocalitySearch::parse(m_query, m_mapCenter))
        && !CoordinateQueryParser::parseWithCenter(m_query, m_mapCenter);
    return m_collection && (!m_category.isEmpty() || namedSearch) && !m_lifecycle->busy() && m_radiusLevel < 7;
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
    for (auto entry = m_filterStore->filters().cbegin(); entry != m_filterStore->filters().cend(); ++entry)
        result.append(QVariantMap{{QStringLiteral("key"), entry.key()}, {QStringLiteral("title"), entry->title},
                                  {QStringLiteral("custom"), true},
                                  {QStringLiteral("overlayIcon"), poiOverlayIcon(entry.key())}});
    for (const auto &filters : m_pluginFilters->owners()) {
        for (auto entry = filters.cbegin(); entry != filters.cend(); ++entry)
            result.append(QVariantMap{{QStringLiteral("key"), entry.key()}, {QStringLiteral("title"), entry->title},
                                      {QStringLiteral("overlayIcon"), poiOverlayIcon(entry.key())}});
    }
    for (const auto &entry : sharedPoiCatalog().filters)
        result.append(QVariantMap{{QStringLiteral("key"), entry.key}, {QStringLiteral("title"), entry.title},
                                  {QStringLiteral("overlayIcon"), poiOverlayIcon(entry.key)}});
    return result;
}

QVariantList MapSearch::recentCategories() const
{
    QVariantList result;
    const auto available = categories();
    for (const auto &key : m_filterStore->recent()) {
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
        const auto &searchableFilters = sharedPoiCatalog().searchableFilters;
        const auto filter = std::find_if(searchableFilters.cbegin(), searchableFilters.cend(),
                                         [&key](const auto &entry) { return entry.key == key; });
        if (filter != searchableFilters.cend()) {
            const auto name = key.section(QLatin1Char('/'), -1);
            result.append(QVariantMap{{QStringLiteral("key"), key},
                                      {QStringLiteral("title"), poiTypePhrase(name)},
                                      {QStringLiteral("overlayIcon"), poiOverlayIcon(name)}});
            continue;
        }
        const auto &searchableCategories = sharedPoiCatalog().searchableCategories;
        const auto category = std::find_if(searchableCategories.cbegin(), searchableCategories.cend(),
                                           [&key](const auto &entry) { return entry.key == key; });
        if (category != searchableCategories.cend()) {
            const auto name = category->categories.cbegin().key();
            result.append(QVariantMap{{QStringLiteral("key"), key},
                                      {QStringLiteral("title"), poiTypePhrase(name)},
                                      {QStringLiteral("overlayIcon"), poiOverlayIcon(name)}});
            continue;
        }
        const auto &types = sharedPoiCatalog().searchableTypes;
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
    for (const auto &entry : sharedPoiCatalog().searchableTypes) {
        if (entry.key == key)
            return poiTypePhrase(entry.categories.cbegin().value().first());
    }
    for (const auto &entry : sharedPoiCatalog().searchableFilters) {
        if (entry.key == key)
            return poiTypePhrase(key.section(QLatin1Char('/'), -1));
    }
    for (const auto &entry : sharedPoiCatalog().searchableCategories) {
        if (entry.key == key)
            return poiTypePhrase(entry.categories.cbegin().key());
    }
    return {};
}

void MapSearch::selectCategory(const QString &category)
{
    const QPointer<MapSearch> self(this);
    const auto binding = m_filterStore->binding();
    setCategory(category);
    if (!self || binding != m_filterStore->binding() || category.isEmpty() || m_category != category
        || (m_settings && !m_settings->value(QStringLiteral("search/historyEnabled"), true).toBool()))
        return;
    auto recent = m_filterStore->recent();
    recent.removeAll(category);
    recent.prepend(category);
    while (recent.size() > 10)
        recent.removeLast();
    saveRecentCategories(recent);
}

void MapSearch::removeRecentCategory(const QString &category)
{
    auto recent = m_filterStore->recent();
    if (!recent.removeAll(category))
        return;
    saveRecentCategories(recent);
}

void MapSearch::clearRecentCategories()
{
    if (m_filterStore->recent().isEmpty())
        return;
    saveRecentCategories({});
}

bool MapSearch::clearSearchHistory(SearchHistory *history)
{
    if (!history)
        return false;
    const QPointer<MapSearch> self(this);
    const QPointer<SearchHistory> target(history);
    const auto previous = m_filterStore->recent();
    if (previous.isEmpty())
        return history->clear();

    // The clear commits once before notifying listeners. Even an edit back
    // to an empty list supersedes our right to restore the previous filters.
    const auto clearedRevision = m_filterStore->recentRevision() + 1;
    if (!saveRecentCategories({}) || !self)
        return false;
    if (target && target->clear())
        return true;
    const auto stillCleared = [self, clearedRevision] {
        return self && self->m_filterStore->recentRevision() == clearedRevision;
    };
    if (stillCleared() && !saveRecentCategories(previous) && stillCleared())
        m_filterStore->setError(tr("Could not restore recent POI filters after clearing history failed."));
    return false;
}

bool MapSearch::saveRecentCategories(const QStringList &categories)
{
    return m_filterStore->saveRecent(categories);
}

QString MapSearch::filterError() const
{
    return m_filterStore->error();
}

QVariantList MapSearch::filterableCategories() const
{
    const auto &catalog = sharedPoiCatalog().rules.types;
    QVariantList result;
    auto keys = catalog.keys();
    std::sort(keys.begin(), keys.end(), [](const auto &a, const auto &b) {
        return PlaceSearch::poiTitle(a).localeAwareCompare(PlaceSearch::poiTitle(b)) < 0;
    });
    for (const auto &key : keys) {
        QVariantList types;
        auto subtypes = catalog.value(key);
        std::sort(subtypes.begin(), subtypes.end(), [](const auto &a, const auto &b) {
            return PlaceSearch::poiTitle(a).localeAwareCompare(PlaceSearch::poiTitle(b)) < 0;
        });
        for (const auto &type : subtypes)
            types.append(QVariantMap{{QStringLiteral("key"), type}, {QStringLiteral("title"), PlaceSearch::poiTitle(type)}});
        result.append(QVariantMap{{QStringLiteral("key"), key}, {QStringLiteral("title"), PlaceSearch::poiTitle(key)},
                                  {QStringLiteral("types"), types}, {QStringLiteral("overlayIcon"), poiOverlayIcon(key)}});
    }
    return result;
}

QVariantList MapSearch::filterableConditions(const QVariantMap &categories) const
{
    QVariantList result;
    const auto &rules = poiFilterRules();
    const auto available = rules.availableConditionGroups(rules.validatedCategories(categories));
    const auto &conditions = sharedPoiCatalog().rules.conditions;
    for (const auto &group : available) {
        QVariantList values;
        const auto groupTitle = PlaceSearch::poiTitle(group);
        for (const auto &value : conditions.value(group)) {
            values.append(QVariantMap{{QStringLiteral("key"), value.key},
                                      {QStringLiteral("title"), PlaceSearch::poiTitle(value.key)}});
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
    return m_filterStore->filter(id);
}

std::optional<QMap<QString, MapSearch::CustomFilter>> MapSearch::readPluginFilters(const QString &owner,
                                                                                   const QJsonArray &items)
{
    return PluginPoiFilters(poiFilterRules(), sharedPoiCatalog().rules.conditions).read(owner, items);
}

void MapSearch::setPluginFilters(const QString &owner, QMap<QString, CustomFilter> filters)
{
    const bool active = m_pluginFilters->replace(owner, std::move(filters), m_category);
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
    const auto key = m_filterStore->save(id, title, name, categories, conditions);
    if (key.isEmpty())
        return {};
    const QPointer<MapSearch> self(this);
    const auto binding = m_filterStore->binding();
    const auto version = m_filterStore->version(key);
    emit categoriesChanged();
    if (self && binding == m_filterStore->binding() && version == m_filterStore->version(key) && m_category == key)
        queueSearch();
    return key;
}

bool MapSearch::removeCustomFilter(const QString &id)
{
    if (!m_filterStore->remove(id))
        return false;
    const QPointer<MapSearch> self(this);
    const auto binding = m_filterStore->binding();
    const auto stillRemoved = [&] {
        return self && binding == m_filterStore->binding() && !m_filterStore->committed().contains(id);
    };
    if (m_category == id)
        setCategory({});
    if (!stillRemoved())
        return true;
    auto recent = m_filterStore->recent();
    recent.removeAll(id);
    if (recent != m_filterStore->recent())
        saveRecentCategories(recent);
    if (stillRemoved())
        emit categoriesChanged();
    return true;
}

QString MapSearch::category() const
{
    return m_category;
}

void MapSearch::setCategory(const QString &category)
{
    const QPointer<MapSearch> self(this);
    if (m_category == category || (!category.isEmpty() && !poiQuery(category)))
        return;
    m_category = category;
    resetSearchRadius();
    if (!category.isEmpty() && m_favoriteGroup) {
        m_favoriteGroup.reset();
        m_favoriteGroupQuery.clear();
        clearQuery();
        if (!self)
            return;
        emit favoriteScopeChanged();
        if (!self)
            return;
    }
    if (!category.isEmpty() && m_addressMode != Everywhere) {
        m_addressMode = Everywhere;
        m_addressPath.clear();
        emit addressScopeChanged();
        if (!self)
            return;
    }
    emit categoryChanged();
    if (!self)
        return;
    emit searchRadiusChanged();
    if (self)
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
            if (m_lastCity.remember(LastCity{result.title, region, address.id.id, result.location}, m_settings)) {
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
    return m_lastCity.city() ? m_lastCity.city()->name : QString();
}

void MapSearch::setSettings(QSettings &settings)
{
    m_settings = &settings;
    const QPointer<MapSearch> self(this);
    const bool hadCustomFilter = m_filterStore->committed().contains(m_category);
    m_filterStore->setSettings(settings);
    const auto binding = m_filterStore->binding();
    QStringList recent;
    const auto savedRecent = settings.value(QStringLiteral("search/recentPoiFilters")).toStringList();
    for (const auto &savedKey : savedRecent) {
        auto key = savedKey;
        if (!poiQuery(key) && !key.startsWith(QStringLiteral("plugin:"))) {
            QString uniqueType;
            bool ambiguous = false;
            for (const auto &entry : sharedPoiCatalog().searchableTypes) {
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
        if (recent.size() >= 10)
            break;
        if (recent.contains(key))
            continue;
        if (!key.isEmpty() && (poiQuery(key) || key.startsWith(QStringLiteral("plugin:"))))
            recent.append(key);
    }
    m_filterStore->setLoadedRecent(recent);
    if (hadCustomFilter && !m_filterStore->filters().contains(m_category))
        setCategory({});
    else if (hadCustomFilter)
        queueSearch();
    if (!self || binding != m_filterStore->binding())
        return;
    emit categoriesChanged();
    if (self && binding == m_filterStore->binding() && m_lastCity.load(settings))
        emit lastCityChanged();
}

void MapSearch::enterLastCity()
{
    if (!m_lastCity.city() || !m_collection || m_addressMode != Address || !m_addressPath.isEmpty())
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
    if (coordinatesAllowed() && (PlusCodeLocalitySearch::parse(m_query, m_mapCenter)
        || CoordinateFormats::recoverShortPlusCode(m_query, m_mapCenter)))
        queueSearch();
}

MapSearch::Origin MapSearch::searchOrigin() const
{
    return m_originSessions.active();
}

void MapSearch::beginOriginSession(QObject *owner, const QPointF &origin, bool mapCenter)
{
    m_originSessions.begin(owner, origin, mapCenter);
}

void MapSearch::searchAround(QObject *owner, const QPointF &origin, bool mapCenter)
{
    m_originSessions.update(owner, origin, mapCenter);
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
    AddressSearch::lookupAddress(this, location, m_collection, std::move(completion));
}

bool PoiQuery::matches(const OsmAnd::Amenity &place) const
{
    bool categoryMatches = false;
    for (const auto &category : place.getDecodedCategories()) {
        const auto it = categories.constFind(category.category);
        if (it != categories.cend() && (it->isEmpty() || it->contains(category.subcategory))) {
            categoryMatches = true;
            break;
        }
    }
    return categoryMatches && PlaceSearch::matchesPoi(place, !name.isEmpty(), name, conditions, QDateTime::currentDateTime());
}

std::optional<MapSearch::PoiQuery> MapSearch::poiQuery(const QString &category) const
{
    const auto &committed = m_filterStore->committed();
    const auto custom = committed.constFind(category);
    if (custom != committed.cend())
        return PoiQuery{m_collection, custom->categories, custom->name, searchLanguage(), custom->conditions};
    if (const auto *filter = m_pluginFilters->find(category))
        return PoiQuery{m_collection, filter->categories, filter->name, searchLanguage(), filter->conditions};

    const auto &filters = sharedPoiCatalog().filters;
    const auto selected = std::find_if(filters.cbegin(), filters.cend(),
                                       [&category](const auto &entry) { return entry.key == category; });
    if (selected != filters.cend())
        return PoiQuery{m_collection, selected->categories, {}, searchLanguage(), {}};
    const auto &searchableFilters = sharedPoiCatalog().searchableFilters;
    const auto filter = std::find_if(searchableFilters.cbegin(), searchableFilters.cend(),
                                     [&category](const auto &entry) { return entry.key == category; });
    if (filter != searchableFilters.cend())
        return PoiQuery{m_collection, filter->categories, {}, searchLanguage(), {}};
    const auto &searchableCategories = sharedPoiCatalog().searchableCategories;
    const auto selectedCategory = std::find_if(searchableCategories.cbegin(), searchableCategories.cend(),
                                               [&category](const auto &entry) { return entry.key == category; });
    if (selectedCategory != searchableCategories.cend())
        return PoiQuery{m_collection, selectedCategory->categories, {}, searchLanguage(), {}};
    const auto &types = sharedPoiCatalog().searchableTypes;
    const auto type = std::find_if(types.cbegin(), types.cend(),
                                   [&category](const auto &entry) { return entry.key == category; });
    if (type != types.cend())
        return PoiQuery{m_collection, type->categories, {}, searchLanguage(), {}};
    return std::nullopt;
}

bool MapSearch::coordinatesAllowed() const
{
    return !m_favoriteGroup && m_category.isEmpty() && m_addressPath.isEmpty()
        && (m_addressMode == Everywhere || m_addressMode == Address);
}

QList<MapSearch::Result> MapSearch::localResults() const
{
    const LocalSearchResults::Snapshot snapshot{
        m_query, m_addressMode, m_category, m_favoriteGroup, *m_filterStore, *m_pluginFilters, m_favorites,
        tr("POI category"), tr("Favorites"), tr("Favorite group")};
    return LocalSearchResults::build(snapshot);
}

QList<MapSearch::Result> MapSearch::assembleResults(QList<Result> results) const
{
    const LocalSearchResults::Snapshot snapshot{
        m_query, m_addressMode, m_category, m_favoriteGroup, *m_filterStore, *m_pluginFilters, m_favorites,
        tr("POI category"), tr("Favorites"), tr("Favorite group")};
    return LocalSearchResults::assemble(snapshot, std::move(results));
}

void MapSearch::queueSearch(bool openingLastCity, bool preserveResults)
{
    m_lifecycle->queue(openingLastCity, preserveResults);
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
