#pragma once

#include "routing/RouteProvider.h"

#include <QGeoPositionInfo>
#include <optional>
#include <utility>

// Owns the arrival prompt and its continuation transaction. The scheduler
// decides which result is delivered; invalidating publication does not cancel it.
class ArrivalRecalculation
{
public:
    struct Snapshot {
        RouteProvider::Route route;
        QList<RouteProvider::Route> alternatives;
        QPointF start;
        QGeoPositionInfo trackStart;
        QList<QPointF> stops;
    };
    enum class Outcome { Ordinary, Continue, Rollback };
    struct Completion {
        Outcome outcome;
        std::optional<Snapshot> previous;
    };

    bool pending() const { return m_pending; }
    QString error() const { return m_error; }
    bool setPending(bool pending)
    {
        if (m_pending == pending)
            return false;
        m_pending = pending;
        return true;
    }
    void setError(const QString &error) { m_error = error; }
    bool begin(bool hasTarget, bool hasFix, Snapshot snapshot)
    {
        if (!m_pending || !hasTarget || !hasFix)
            return false;
        m_snapshot = std::move(snapshot);
        m_error.clear();
        m_pending = false;
        return true;
    }

    bool dismiss()
    {
        invalidatePublication();
        m_error.clear();
        return setPending(false);
    }

    Completion complete(bool failed)
    {
        if (!m_snapshot)
            return {Outcome::Ordinary, std::nullopt};
        auto previous = std::exchange(m_snapshot, std::nullopt);
        if (failed)
            return {Outcome::Rollback, std::move(previous)};
        return {Outcome::Continue, std::nullopt};
    }

    void invalidatePublication() { ++m_publicationGeneration; }
    void cancel()
    {
        invalidatePublication();
        m_snapshot.reset();
        m_pending = false;
        m_error.clear();
    }
    quint64 publicationGeneration() const { return m_publicationGeneration; }
    bool publicationCurrent(quint64 generation) const { return generation == m_publicationGeneration; }

private:
    bool m_pending = false;
    QString m_error;
    std::optional<Snapshot> m_snapshot;
    quint64 m_publicationGeneration = 0;
};
