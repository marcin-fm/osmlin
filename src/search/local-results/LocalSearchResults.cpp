#include <OsmAndCore/QtExtensions.h>

#include "LocalSearchResults.h"

#include "../category-suggestions/PoiCategorySuggestions.h"
#include "../filters/PoiCatalog.h"
#include "../filters/PoiFilterStore.h"
#include "../filters/PluginPoiFilters.h"
#include "../../places/Favorites.h"
#include "../places/PlaceSearch.h"
#include "../PoiTypePhrase.h"

#include <OsmAndCore/CollatorStringMatcher.h>
#include <OsmAndCore/Utilities.h>

#include <algorithm>

QList<MapSearch::Result> LocalSearchResults::favoriteResults(const Snapshot &snapshot)
{
    const auto query = snapshot.query.simplified();
    if (!snapshot.favorites || snapshot.addressMode != MapSearch::Everywhere || !snapshot.category.isEmpty()
        || (!snapshot.favoriteGroup && query.isEmpty()))
        return {};

    using Mode = OsmAnd::StringMatcherMode;
    const OsmAnd::CollatorStringMatcher nameMatcher(query, Mode::CHECK_CONTAINS);
    const auto firstWord = query.section(QLatin1Char(' '), 0, 0);
    const OsmAnd::CollatorStringMatcher groupMatcher(firstWord, Mode::CHECK_STARTS_FROM_SPACE);
    QMap<QString, QList<Favorites::SearchPoint>> groups;
    for (const auto &point : snapshot.favorites->searchPoints())
        groups[point.group].append(point);

    QList<MapSearch::Result> results;
    for (auto group = groups.cbegin(); group != groups.cend(); ++group) {
        if (snapshot.favoriteGroup && group.key() != *snapshot.favoriteGroup)
            continue;
        const auto title = group.key().isEmpty() ? snapshot.favoritesTitle : group.key();
        const bool groupMatch = !snapshot.favoriteGroup && groupMatcher.matches(title);
        if (groupMatch && group->size() >= 5) {
            MapSearch::Result result{title, snapshot.favoriteGroupDetail, {}, 0, true};
            result.favoriteGroup = group.key();
            results.append(std::move(result));
        }
        for (const auto &point : *group) {
            if (query.size() <= 1 || (groupMatch && group->size() < 5) || nameMatcher.matches(point.name)) {
                MapSearch::Result result{point.name, title, point.location, 0, true};
                result.favorite = true;
                result.shareAddress = point.address;
                results.append(std::move(result));
            }
        }
    }
    return results;
}

QList<MapSearch::Result> LocalSearchResults::build(const Snapshot &snapshot)
{
    QList<MapSearch::Result> results;
    const auto query = snapshot.query.simplified();
    if (snapshot.addressMode == MapSearch::Everywhere && snapshot.category.isEmpty()
        && !snapshot.favoriteGroup && query.size() >= 2) {
        const OsmAnd::CollatorStringMatcher matcher(query, OsmAnd::StringMatcherMode::CHECK_STARTS_FROM_SPACE);
        const auto appendSuggestion = [&](const QString &key, const QString &title) {
            MapSearch::Result result{title, snapshot.poiCategoryDetail, {}, 0, true};
            result.categorySuggestion = key;
            results.append(std::move(result));
        };
        const auto appendMatchingFilters = [&](const auto &filters) {
            for (auto entry = filters.cbegin(); entry != filters.cend(); ++entry) {
                if (matcher.matches(entry->title) || matcher.matches(entry.key()))
                    appendSuggestion(entry.key(), entry->title);
            }
        };
        appendMatchingFilters(snapshot.filters.filters());
        for (const auto &filters : snapshot.pluginFilters.owners())
            appendMatchingFilters(filters);
        const QLocale locale;
        for (const auto &entry : sharedPoiCatalog().filters) {
            const auto phrases = localizedPoiTypePhrases(entry.key, locale).split(u';', Qt::SkipEmptyParts);
            const auto matchesPhrase = [&](const QString &phrase) { return matcher.matches(phrase.trimmed()); };
            if (matcher.matches(entry.title) || matcher.matches(entry.key)
                || matcher.matches(poiTypePhrase(entry.key, QLocale::c()))
                || std::any_of(phrases.cbegin(), phrases.cend(), matchesPhrase))
                appendSuggestion(entry.key, entry.title);
        }
        const auto candidates = PoiCategorySuggestions::catalogCandidates(sharedPoiCatalog(), locale);
        for (const auto &suggestion : PoiCategorySuggestions::matching(candidates, query)) {
            MapSearch::Result result{suggestion.title, snapshot.poiCategoryDetail, {}, 0, true};
            result.categorySuggestion = suggestion.id;
            results.append(std::move(result));
        }
    }
    results.append(favoriteResults(snapshot));
    return results;
}

QList<MapSearch::Result> LocalSearchResults::assemble(const Snapshot &snapshot,
                                                      QList<MapSearch::Result> remoteResults)
{
    if (!remoteResults.isEmpty()
        && remoteResults.constFirst().source == MapSearch::Result::Source::Coordinate)
        return remoteResults;
    auto results = build(snapshot);
    results.append(std::move(remoteResults));
    return results;
}
