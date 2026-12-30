#pragma once

#include "map/viewport/MapViewportTelemetry.h"
#include <QVariant>

// Signals emitted when map objects or selection points are chosen.
class MapSelectionSignals : public MapViewportTelemetry
{
    Q_OBJECT
    QML_ANONYMOUS
public:
    using MapViewportTelemetry::MapViewportTelemetry;
signals:
    void mapPointSelected(const QPointF &location);
    void mapMarkerSelected(const QPointF &location, const QString &name, const QString &id);
    void trackWaypointSelected(const QString &fileName, const QVariantMap &waypoint);
    void aisTargetSelected(const QPointF &location, const QVariantMap &details);
    void measurementPointPicked(const QPointF &location);
    void poiSelected(const QPointF &location, const QString &name, const QString &category, bool wikipedia, const QVariantMap &osmPoi);
    void multiplePoisSelected(const QVariantList &pois);
    void favoriteSelected(const QPointF &location, const QString &name, const QString &description, const QString &address);
    void transitStopSelected(const QPointF &location, const QString &name, const QString &id);
    void transitStopLoaded(const QString &name, const QVariantList &lines);
    void osmNoteSelected(const QString &id);
    void mediaNoteSelected(const QString &id);
    void panoramaxPictureSelected(const QString &id);
    void mapillaryPictureSelected(const QString &id);
};
