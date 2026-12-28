#pragma once

#include "transport/TransportStops.h"
#include "routing/RouteProvider.h"

#include <QFuture>
#include <QFutureWatcher>
#include <QObject>
#include <QVariantList>

#include <functional>
#include <optional>

class TransitStopLookup final : public QObject {
    Q_OBJECT

public:
    explicit TransitStopLookup(QObject *parent = nullptr);
    ~TransitStopLookup() override;

    void invalidate(uint generation);
    void setMapSnapshot(uint generation, const std::shared_ptr<const OsmAnd::IObfsCollection> &collection);
    void lookup(const QPointF &location, const QString &id);
    std::optional<RouteProvider::TransitLeg> line(int index) const;
    void waitForFinished();

signals:
    void loaded(const QString &name, const QVariantList &lines);

private:
    friend class MapViewTest;
    friend class PublicTransportTest;

    using StartLookup = std::function<QFuture<TransportStops::Stop>(
        const std::shared_ptr<const OsmAnd::IObfsCollection> &, quint64, const QPointF &, const QString &)>;
    StartLookup m_startLookup;
    uint m_generation = 0;
    quint64 m_request = 0;
    std::shared_ptr<const OsmAnd::IObfsCollection> m_collection;
    TransportStops::Stop m_stop;
    QList<QFutureWatcher<TransportStops::Stop> *> m_workers;
};
