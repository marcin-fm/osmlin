#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/SimpleQueryController.h>

#include "NearestTrackCities.h"
#include "tracks/TrackOrganization.h"

#include <QtConcurrentRun>

NearestTrackCities::NearestTrackCities(QObject *context, Coordinates coordinates, Changed changed)
    : m_coordinates(std::move(coordinates)), m_changed(std::move(changed)), m_context(context),
      m_worker(new QFutureWatcher<QHash<QGeoCoordinate, QString>>)
{
    QObject::connect(m_worker, &QFutureWatcherBase::finished, m_worker, [this] {
        ++m_finishedDepth;
        const bool current = !m_query->isAborted();
        m_query.reset();
        if (current) {
            m_cities.insert(m_worker->result());
            const auto context = m_context;
            const auto changed = m_changed;
            changed();
            if (!context)
                return;
        }
        resolve();
        --m_finishedDepth;
    });
}

NearestTrackCities::~NearestTrackCities()
{
    if (m_query)
        m_query->abort();
    QObject::disconnect(m_worker, nullptr, m_worker, nullptr);
    m_worker->waitForFinished();
    // The watcher is delivering its finished event when a notification destroys
    // the library. Otherwise reclaim it immediately, even after the event loop stops.
    if (m_finishedDepth)
        m_worker->deleteLater();
    else
        delete m_worker;
}

void NearestTrackCities::setMapCollection(const std::shared_ptr<const OsmAnd::IObfsCollection> &collection)
{
    if (m_collection == collection)
        return;
    if (m_query)
        m_query->abort();
    m_collection = collection;
    if (!m_cities.isEmpty()) {
        m_cities.clear();
        const auto context = m_context;
        const auto changed = m_changed;
        changed();
        if (!context)
            return;
    }
    resolve();
}

void NearestTrackCities::request()
{
    m_requested = true;
    resolve();
}

void NearestTrackCities::resolve()
{
    if (!m_requested || !m_collection || m_query)
        return;
    auto missing = m_coordinates();
    for (auto it = missing.begin(); it != missing.end();) {
        if (m_cities.contains(*it))
            it = missing.erase(it);
        else
            ++it;
    }
    if (missing.isEmpty())
        return;
    m_query = std::make_shared<OsmAnd::SimpleQueryController>();
    m_worker->setFuture(QtConcurrent::run(TrackOrganization::nearestCities, m_collection,
                                          std::move(missing), m_query));
}

bool NearestTrackCities::contains(const QGeoCoordinate &coordinate) const
{
    return m_cities.contains(coordinate);
}

QString NearestTrackCities::value(const QGeoCoordinate &coordinate) const
{
    return m_cities.value(coordinate);
}
