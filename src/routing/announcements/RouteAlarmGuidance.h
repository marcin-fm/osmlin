#pragma once

#include "routing/RouteProgress.h"

#include <QHash>
#include <QSet>
#include <memory>
#include <optional>

// Owns route alarm classification and the state of the approach scan.
class RouteAlarmGuidance
{
public:
    struct Preferences {
        bool audible;
        bool traffic;
        bool cameras;
        bool pedestrians;
        bool tunnels;
    };

    QSet<qsizetype> duplicateIndexes(const RouteProvider::Route &route) const;
    std::optional<RouteProvider::AlarmType> update(const RouteProvider::Route &route,
        const RouteProgress &matcher, const RouteProgress::Update &progress,
        qint64 timestamp, double longRadius, double shortRadius, const Preferences &preferences);
    void reset();
    void clearIndex();

private:
    struct AlarmIndex;
    mutable std::shared_ptr<const AlarmIndex> m_index;
    qsizetype m_next = 0;
    QSet<qsizetype> m_seen;
    QHash<RouteProvider::AlarmType, QPair<qsizetype, qint64>> m_recent;
};
