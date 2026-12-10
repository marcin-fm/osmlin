#pragma once

#include "routing/RoutePlanner.h"
#include "search/SearchHistory.h"

#include <QHash>
#include <QPointer>
#include <functional>
#include <utility>

class NavigationHistoryRecorder : public QObject
{
public:
    using Completion = std::function<void(const QString &)>;
    using Lookup = std::function<void(const QPointF &, Completion)>;

    NavigationHistoryRecorder(RoutePlanner *planner, SearchHistory *history, Lookup lookup,
                              QObject *parent = nullptr)
        : QObject(parent)
    {
        connect(planner, &RoutePlanner::navigationTargetSelected, this,
                [this, planner, history = QPointer(history), lookup = std::move(lookup)]
                (const QPointF &point, const QString &name, bool address) {
            for (auto it = m_pending.begin(); it != m_pending.end();) {
                if (it.value() == point)
                    it = m_pending.erase(it);
                else
                    ++it;
            }
            if (!history || !history->enabled())
                return;
            const auto title = name.trimmed();
            if (!title.isEmpty()) {
                if (address)
                    history->recordNavigationAddress(title, point);
                else
                    history->record(title, {}, point);
                return;
            }
            // A late result must not rename a replacement target at the same coordinates.
            const auto request = ++m_lastRequest;
            m_pending.insert(request, point);
            lookup(point, [self = QPointer(this), planner = QPointer(planner), history, request]
                   (const QString &address) {
                if (!self || !planner || !history || !self->m_pending.contains(request))
                    return;
                const auto point = self->m_pending.take(request);
                if (!planner->navigationTargets().contains(point))
                    return;
                const auto title = address.trimmed();
                if (title.isEmpty())
                    history->recordUnnamedNavigationLocation(point);
                else
                    history->record(title, {}, point);
            });
        });
        const auto prune = [this, planner] {
            const auto targets = planner->navigationTargets();
            for (auto it = m_pending.begin(); it != m_pending.end();) {
                if (!targets.contains(it.value()))
                    it = m_pending.erase(it);
                else
                    ++it;
            }
        };
        connect(planner, &RoutePlanner::stopsChanged, this, prune);
        connect(planner, &RoutePlanner::nextTargetChanged, this, prune);
        connect(history, &SearchHistory::enabledChanged, this, [this, history] {
            if (!history->enabled())
                m_pending.clear();
        });
    }

private:
    QHash<quint64, QPointF> m_pending;
    quint64 m_lastRequest = 0;
};
