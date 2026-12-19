#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/CollatorStringMatcher.h>

#include "PoiCategorySuggestions.h"
#include "../PoiTypePhrase.h"

#include <OsmAndCore/Utilities.h>

#include <QHash>
#include <QLocale>

#include <algorithm>

QVector<PoiCategorySuggestions::Candidate> PoiCategorySuggestions::catalogCandidates(
    const PoiCatalog &catalog, const QLocale &locale)
{
    QVector<Candidate> candidates;
    const auto append = [&](const PoiFilter &entry, const QString &name) {
        auto names = localizedPoiTypePhrases(name, locale).split(u';', Qt::SkipEmptyParts);
        names << entry.title << name << poiTypePhrase(name, QLocale::c());
        candidates.append({name, entry.key, poiTypePhrase(name, locale), names});
    };

    for (const auto &entry : catalog.searchableCategories) {
        const auto name = entry.categories.cbegin().key();
        append(entry, name);
    }
    for (const auto &entry : catalog.searchableFilters) {
        const auto name = entry.key.section(QLatin1Char('/'), -1);
        append(entry, name);
    }
    for (const auto &entry : catalog.searchableTypes) {
        const auto typeName = entry.categories.cbegin().value().first();
        if (std::any_of(catalog.filters.cbegin(), catalog.filters.cend(), [&](const auto &filter) {
                return filter.key == typeName && filter.categories == entry.categories;
            }))
            continue;
        append(entry, typeName);
    }
    return candidates;
}

QVector<PoiCategorySuggestions::Suggestion> PoiCategorySuggestions::matching(
    const QVector<Candidate> &candidates, const QString &query)
{
    const OsmAnd::CollatorStringMatcher matcher(query, OsmAnd::StringMatcherMode::CHECK_STARTS_FROM_SPACE);
    QVector<Suggestion> matches;
    QHash<QString, qsizetype> positions;
    for (const auto &candidate : candidates) {
        bool matchesName = false;
        for (const auto &name : candidate.names) {
            if (matcher.matches(name.trimmed())) {
                matchesName = true;
                break;
            }
        }
        if (!matchesName)
            continue;
        const Suggestion suggestion{candidate.id, candidate.title};
        const auto found = positions.constFind(candidate.rawKey);
        if (found == positions.cend()) {
            positions.insert(candidate.rawKey, matches.size());
            matches.append(suggestion);
        } else {
            matches[*found] = suggestion;
        }
    }
    return matches;
}
