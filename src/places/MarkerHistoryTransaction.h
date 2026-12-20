#pragma once

#include "MapMarkers.h"

// Owns the linked-source journal and its commit/rollback/recovery protocol.
class MarkerHistoryTransaction
{
public:
    explicit MarkerHistoryTransaction(MapMarkers &owner);
    bool save(QList<MapMarkers::Marker> markers, const QList<MapMarkers::Marker> &changed, qint64 visitedAt);
    bool recover();
    bool changing() const { return m_changingHistory; }
    bool &changingFlag() { return m_changingHistory; }
    const QString &transaction() const { return m_historyTransaction; }

private:
    bool setLinkedVisitedAt(const MapMarkers::Marker &marker, qint64 visitedAt);
    MapMarkers &m_owner;
    QString m_historyTransaction;
    bool m_changingHistory = false;
};
