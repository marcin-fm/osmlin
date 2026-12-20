#pragma once

#include <QFutureWatcher>
#include <QPointer>
#include <QGeoCoordinate>
#include <QHash>
#include <QSet>

#include <functional>
#include <memory>

namespace OsmAnd { class IObfsCollection; class SimpleQueryController; }

// Owns the index, query and cache for the lifetime of the track library.
class NearestTrackCities
{
public:
    using Coordinates = std::function<QSet<QGeoCoordinate>()>;
    using Changed = std::function<void()>;

    NearestTrackCities(QObject *context, Coordinates coordinates, Changed changed);
    ~NearestTrackCities();
    void setMapCollection(const std::shared_ptr<const OsmAnd::IObfsCollection> &collection);
    void request();
    void resolve();
    bool contains(const QGeoCoordinate &coordinate) const;
    QString value(const QGeoCoordinate &coordinate) const;

private:
    friend class MapViewTest;
    Coordinates m_coordinates;
    Changed m_changed;
    QPointer<QObject> m_context;
    std::shared_ptr<const OsmAnd::IObfsCollection> m_collection;
    std::shared_ptr<OsmAnd::SimpleQueryController> m_query;
    QFutureWatcher<QHash<QGeoCoordinate, QString>> *m_worker;
    QHash<QGeoCoordinate, QString> m_cities;
    bool m_requested = false;
    unsigned int m_finishedDepth = 0;
};
