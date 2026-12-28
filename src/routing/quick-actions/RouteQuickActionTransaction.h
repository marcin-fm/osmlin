#pragma once

#include <QPointF>

class RoutePlanner;

// Owns quick-action decision and its synchronous publication protocol.
class RouteQuickActionTransaction
{
public:
    explicit RouteQuickActionTransaction(RoutePlanner &planner) : m_planner(planner) {}
    bool applyPoint(const QPointF &point, int action);
    bool removeNext();

private:
    RoutePlanner &m_planner;
};
