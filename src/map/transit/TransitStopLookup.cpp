#include "TransitStopLookup.h"

#include <QLocale>
#include <QtConcurrentRun>

#include <utility>

TransitStopLookup::TransitStopLookup(QObject *parent)
    : QObject(parent),
      m_startLookup([](const auto &collection, quint64 id, const QPointF &location, const QString &language) {
          return QtConcurrent::run(TransportStops::find, collection, id, location, language);
      })
{
}

TransitStopLookup::~TransitStopLookup()
{
    waitForFinished();
}

void TransitStopLookup::invalidate(uint generation)
{
    m_generation = generation;
}

void TransitStopLookup::setMapSnapshot(uint generation,
                                       const std::shared_ptr<const OsmAnd::IObfsCollection> &collection)
{
    m_generation = generation;
    m_collection = collection;
    m_stop = {};
}

void TransitStopLookup::lookup(const QPointF &location, const QString &id)
{
    const auto request = ++m_request;
    const auto generation = m_generation;
    m_stop = {};
    auto *watcher = new QFutureWatcher<TransportStops::Stop>(this);
    m_workers.append(watcher);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, request, generation] {
        m_workers.removeOne(watcher);
        watcher->deleteLater();
        if (request != m_request || generation != m_generation)
            return;
        m_stop = watcher->result();
        QVariantList lines;
        for (const auto &line : std::as_const(m_stop.lines)) {
            QVariantList stops;
            for (qsizetype i = 0; i < line.stopNames.size(); ++i)
                stops.append(QVariantMap{{QStringLiteral("name"), line.stopNames.at(i)},
                                         {QStringLiteral("location"), line.stopLocations.at(i)}});
            lines.append(QVariantMap{{QStringLiteral("reference"), line.reference},
                                     {QStringLiteral("type"), line.type},
                                     {QStringLiteral("name"), line.name},
                                     {QStringLiteral("nearby"), line.nearby},
                                     {QStringLiteral("stopName"), line.stopName},
                                     {QStringLiteral("estimated"), line.estimated},
                                     {QStringLiteral("stops"), stops}});
        }
        emit loaded(m_stop.name, lines);
    });
    watcher->setFuture(m_startLookup(m_collection, id.toULongLong(), location,
                                     QLocale().name().section(QLatin1Char('_'), 0, 0)));
}

std::optional<RouteProvider::TransitLeg> TransitStopLookup::line(int index) const
{
    if (index < 0 || index >= m_stop.lines.size())
        return std::nullopt;
    const auto &line = m_stop.lines.at(index);
    RouteProvider::TransitLeg leg;
    leg.line = line.reference;
    leg.type = line.type;
    leg.colorAttribute = line.colorAttribute;
    leg.paths = line.paths;
    leg.estimated = line.estimated;
    leg.stopLocations = line.stopLocations;
    leg.stopNames = line.stopNames;
    return leg;
}

void TransitStopLookup::waitForFinished()
{
    for (auto *watcher : std::as_const(m_workers))
        watcher->waitForFinished();
}
