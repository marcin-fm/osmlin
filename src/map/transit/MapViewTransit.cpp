#include "map/MapView.h"

#include "routing/RouteProvider.h"
#include "transport/TransportStops.h"

#include <QLocale>
#include <QtConcurrentRun>

#include <utility>

void MapView::showTransitRoute()
{
    const auto *itinerary = m_routePlanner.transitItinerary();
    if (itinerary) {
        clearTransitLine();
        fitTransitLegs(itinerary->legs);
    }
}

void MapView::showTransitLeg(int index)
{
    const auto *itinerary = m_routePlanner.transitItinerary();
    if (!itinerary || index < 0 || index >= itinerary->legs.size())
        return;
    setTransitLine(itinerary->legs.at(index), true);
}

void MapView::lookupTransitStop(const QPointF &location, const QString &id)
{
    const auto request = ++m_stopRequest;
    const auto generation = m_generation;
    m_stop = {};
    auto *watcher = new QFutureWatcher<TransportStops::Stop>(this);
    m_stopWorkers.append(watcher);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, request, generation] {
        m_stopWorkers.removeOne(watcher);
        watcher->deleteLater();
        if (request != m_stopRequest || generation != m_generation)
            return;
        m_stop = watcher->result();
        QVariantList lines;
        for (const auto &line : std::as_const(m_stop.lines)) {
            QVariantList stops;
            for (qsizetype i = 0; i < line.stopNames.size(); ++i)
                stops.append(QVariantMap{{QStringLiteral("name"), line.stopNames.at(i)},
                                         {QStringLiteral("location"), line.geometry.stopLocations.at(i)}});
            lines.append(QVariantMap{{QStringLiteral("reference"), line.geometry.line},
                                     {QStringLiteral("type"), line.geometry.type},
                                     {QStringLiteral("name"), line.name},
                                     {QStringLiteral("nearby"), line.nearby},
                                     {QStringLiteral("stopName"), line.stopName},
                                     {QStringLiteral("estimated"), line.geometry.estimated},
                                     {QStringLiteral("stops"), stops}});
        }
        emit transitStopLoaded(m_stop.name, lines);
    });
    watcher->setFuture(QtConcurrent::run(TransportStops::find, m_collection, id.toULongLong(), location,
                                       QLocale().name().section(QLatin1Char('_'), 0, 0)));
}

bool MapView::transitLineVisible() const
{
    return m_transitLine.has_value();
}

void MapView::showTransitLine(int index)
{
    if (index < 0 || index >= m_stop.lines.size())
        return;
    setTransitLine(m_stop.lines.at(index).geometry, false);
}

void MapView::setTransitLine(const RouteProvider::TransitLeg &leg, bool isLeg)
{
    const bool wasVisible = transitLineVisible();
    m_transitLine = leg;
    m_transitLineIsLeg = isLeg;
    ++m_routeRevision;
    fitTransitLegs({*m_transitLine});
    update();
    if (!wasVisible)
        emit transitLineVisibleChanged();
}

void MapView::clearTransitLine()
{
    if (m_transitLine) {
        m_transitLine.reset();
        m_transitLineIsLeg = false;
        ++m_routeRevision;
        update();
        emit transitLineVisibleChanged();
    }
}

void MapView::fitTransitLegs(const QList<RouteProvider::TransitLeg> &legs)
{
    m_navigationCamera->stopFollowingTimer();
    QList<QGeoCoordinate> coordinates;
    for (const auto &leg : legs) {
        for (const auto &stop : leg.stopLocations)
            coordinates.append(QGeoCoordinate(stop.y(), stop.x()));
        for (const auto &path : leg.paths) {
            for (const auto &point : path)
                coordinates.append(QGeoCoordinate(point.y(), point.x()));
        }
    }
    const QGeoRectangle bounds(coordinates);
    if (!bounds.isValid())
        return;
    if (m_location)
        m_location->unlink();
    m_inputs.append(Input{Input::FitBounds, {}, 0, 0, bounds});
    update();
}
