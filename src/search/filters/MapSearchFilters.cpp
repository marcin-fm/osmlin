#include <OsmAndCore/QtExtensions.h>

#include "PoiCatalog.h"
#include "PoiFilterStore.h"
#include "PluginPoiFilters.h"
#include "search/MapSearch.h"
#include "search/places/PlaceSearch.h"
#include "search/SearchHistory.h"
#include "search/PoiTypePhrase.h"

#include <QFile>
#include <QJsonArray>
#include <QPointer>
#include <QSettings>
#include <QUrl>
#include <algorithm>

namespace {
QUrl poiOverlayIcon(const QString &key)
{
    const auto path = QStringLiteral("/poi-overlay-icons/mx_%1.png").arg(key);
    if (QFile::exists(u':' + path))
        return QUrl(QStringLiteral("qrc:") + path);
    return QUrl(QStringLiteral("qrc:/poi-overlay-icons/mx_special_custom_category.png"));
}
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
    const auto &rules = sharedPoiCatalog().rules;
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
    return PluginPoiFilters(sharedPoiCatalog().rules, sharedPoiCatalog().rules.conditions).read(owner, items);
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
