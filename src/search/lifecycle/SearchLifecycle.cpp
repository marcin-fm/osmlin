#include <OsmAndCore/QtExtensions.h>

#include "SearchLifecycle.h"
#include "search/local-results/LocalSearchResults.h"
#include "places/Favorites.h"
#include "search/CoordinateQueryParser.h"
#include "search/PlusCodeLocality.h"
#include "search/places/PlaceSearch.h"

#include <OsmAndCore/SimpleQueryController.h>
#include <QLocale>
#include <QtConcurrentRun>

namespace {
MapSearch::Result coordinateResult(const QPointF &point, int zoom)
{
    MapSearch::Result result{QStringLiteral("%1, %2").arg(point.y(), 0, 'f', 6)
                                .arg(point.x(), 0, 'f', 6),
                            MapSearch::tr("Coordinates"), point, 0, true};
    result.source = MapSearch::Result::Source::Coordinate;
    result.preferredZoom = zoom;
    return result;
}

QString searchLanguage()
{
    return QLocale().bcp47Name().section(QLatin1Char('-'), 0, 0);
}
}

SearchLifecycle::SearchLifecycle(MapSearch &search) : m_search(search)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(250);
    QObject::connect(&m_debounce, &QTimer::timeout, &m_search, [this] { start(); });
    QObject::connect(&m_worker, &QFutureWatcherBase::finished, &m_search, [this] { finish(); });
}

SearchLifecycle::~SearchLifecycle()
{
    if (m_controller)
        m_controller->abort();
    m_worker.waitForFinished();
}

void SearchLifecycle::finish()
{
    const bool finishedCurrentQuery = !m_controller->isAborted();
    m_controller.reset();
    if (finishedCurrentQuery) {
        if (m_openingLastCity) {
            const auto results = m_worker.result();
            if (!results.isEmpty()) {
                m_search.enterAddressSources(results.constFirst().addressSources);
            } else {
                m_search.browseAddresses(MapSearch::City);
                m_search.setQuery(m_search.m_lastCity.city()->name);
            }
            return;
        }
        const auto generation = m_queryGeneration;
        auto results = m_worker.result();
        const LocalSearchResults::Snapshot snapshot{
            m_search.m_query, m_search.m_addressMode, m_search.m_category, m_search.m_favoriteGroup,
            *m_search.m_filterStore, *m_search.m_pluginFilters, m_search.m_favorites,
            MapSearch::tr("POI category"), MapSearch::tr("Favorites"), MapSearch::tr("Favorite group")};
        results = LocalSearchResults::assemble(snapshot, std::move(results));
        m_search.setResults(std::move(results), m_runningOrigin);
        if (generation != m_queryGeneration)
            return;
        setBusy(false);
    }
    if (m_queued && !m_debounce.isActive())
        start();
}

void SearchLifecycle::queue(bool openingLastCity, bool preserveResults)
{
    const auto generation = ++m_queryGeneration;
    m_openingLastCity = openingLastCity;
    if (m_controller)
        m_controller->abort();
    // SearchLocationAndUrlAPI gives a complete coordinate priority over names.
    const bool allowCoordinates = m_search.coordinatesAllowed();
    const auto locality = allowCoordinates ? PlusCodeLocalitySearch::parse(m_search.m_query, m_search.m_mapCenter) : std::nullopt;
    const bool lookUpLocality = locality && !locality->name.isEmpty() && m_search.m_collection;
    std::optional<CoordinateQueryParser::CoordinateTarget> target;
    if (locality && !lookUpLocality)
        target = CoordinateQueryParser::CoordinateTarget{locality->fallback};
    else if (!locality && allowCoordinates)
        target = CoordinateQueryParser::parseWithCenter(m_search.m_query, m_search.m_mapCenter);
    if (target) {
        m_queued = false;
        m_debounce.stop();
        m_search.setResults({coordinateResult(target->location, target->zoom)}, m_search.searchOrigin());
        if (generation != m_queryGeneration)
            return;
        setBusy(false);
        return;
    }
    const auto querySize = m_search.m_query.trimmed().size();
    m_queued = !m_search.m_favoriteGroup && m_search.m_collection
        && (!m_search.m_category.isEmpty() || !m_search.m_addressPath.isEmpty() || m_search.m_addressMode == MapSearch::Address
        || m_search.m_addressMode == MapSearch::City || (m_search.m_addressMode == MapSearch::Postcode ? querySize > 0 : querySize >= 2));
    if (!preserveResults || !m_queued) {
        const LocalSearchResults::Snapshot snapshot{
            m_search.m_query, m_search.m_addressMode, m_search.m_category, m_search.m_favoriteGroup,
            *m_search.m_filterStore, *m_search.m_pluginFilters, m_search.m_favorites,
            MapSearch::tr("POI category"), MapSearch::tr("Favorites"), MapSearch::tr("Favorite group")};
        m_search.setResults(lookUpLocality ? QList<MapSearch::Result>{} : LocalSearchResults::build(snapshot),
                            m_search.searchOrigin());
    }
    if (generation != m_queryGeneration)
        return;
    setBusy(m_queued);
    if (generation != m_queryGeneration)
        return;
    if (m_queued)
        m_debounce.start();
    else
        m_debounce.stop();
}

void SearchLifecycle::start()
{
    if (m_controller || !m_queued)
        return;
    m_queued = false;
    m_runningOrigin = m_search.searchOrigin();
    if (m_search.coordinatesAllowed()) {
        if (const auto locality = PlusCodeLocalitySearch::parse(m_search.m_query, m_search.m_mapCenter)) {
            m_controller = std::make_shared<OsmAnd::SimpleQueryController>();
            m_worker.setFuture(QtConcurrent::run(PlusCodeLocalitySearch::findLocation, m_search.m_collection, *locality,
                                                 m_search.m_mapCenter, searchLanguage(), m_controller));
            return;
        }
    }
    QHash<QString, QStringList> categoryFilter;
    QString savedName;
    PoiConditions conditions;
    if (!m_search.m_category.isEmpty()) {
        const auto filter = m_search.poiQuery(m_search.m_category);
        if (!filter) {
            setBusy(false);
            return;
        }
        categoryFilter = filter->categories;
        savedName = filter->name;
        conditions = filter->conditions;
    }
    m_controller = std::make_shared<OsmAnd::SimpleQueryController>();
    const auto scope = m_search.m_addressPath.isEmpty() ? MapSearch::AddressSources{} : m_search.m_addressPath.constLast();
    const bool endsWithWordSeparator = !m_search.m_query.isEmpty()
        && (m_search.m_query.back().isSpace() || m_search.m_query.back() == QLatin1Char(',') || m_search.m_query.back() == QLatin1Char(';'));
    m_worker.setFuture(QtConcurrent::run(PlaceSearch::find, m_search.m_collection, m_search.m_query.simplified(), m_runningOrigin.point,
         searchLanguage(), categoryFilter, savedName, conditions, m_search.searchRadius(), m_search.m_addressMode, scope,
         m_openingLastCity ? m_search.m_lastCity.city() : std::nullopt, endsWithWordSeparator, m_controller));
}

void SearchLifecycle::setBusy(bool busy)
{
    if (m_busy == busy)
        return;
    m_busy = busy;
    emit m_search.busyChanged();
    emit m_search.searchRadiusChanged();
}
