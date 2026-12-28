#include <OsmAndCore/QtExtensions.h>

#include "map/MapView.h"
#include "tracks/Tracks.h"
#include "location/MapLocation.h"
#include "routing/measurement/MeasureRoute.h"

#include <QFileInfo>

#include <utility>

void MapView::pickMeasurementPoint(const QPointF &pixel)
{
    m_inputs.append(Input{Input::PickMeasurementPoint, pixel});
    update();
}

void MapView::setMeasurementOverlay(const QVariantList &paths, const QVariantList &points, int selected)
{
    m_measurementPaths.clear();
    for (const auto &path : paths) {
        QList<QPointF> coordinates;
        for (const auto &point : path.toList())
            coordinates.append(point.toPointF());
        m_measurementPaths.append(std::move(coordinates));
    }
    m_measurementPoints.clear();
    m_measurementPoints.reserve(points.size());
    for (const auto &point : points)
        m_measurementPoints.append(point.toPointF());
    m_measurementSelection = selected;
    update();
}

QString MapView::saveMeasurement(const MeasureRoute *editor, const QString &name)
{
    if (editor && (editor->approximating() || editor->approximationPreview()))
        return tr("Apply or cancel the track approximation first.");
    if (editor && editor->calculating())
        return tr("Wait for the route calculation to finish.");
    if (editor && !editor->routingError().isEmpty())
        return editor->routingError();
    const auto document = editor ? editor->toGpx() : nullptr;
    if (!m_tracks || !document)
        return tr("There are no points to save.");
    return m_tracks->saveRoute(*document, name, true) ? QString() : m_tracks->error();
}

bool MapView::loadMeasurement(int trackRow, int segment, int route, MeasureRoute *editor)
{
    const auto document = m_tracks ? m_tracks->document(trackRow) : nullptr;
    if (!document || !editor || !editor->load(*document, segment, route,
                                               QFileInfo(m_tracks->fileName(trackRow)).completeBaseName()))
        return false;
    const auto bounds = m_tracks->bounds(trackRow);
    if (bounds.isValid()) {
        if (m_location)
            m_location->unlink();
        m_inputs.append(Input{Input::FitBounds, {}, 0, 0, bounds});
        update();
    }
    return true;
}

bool MapView::navigateMeasurement(const MeasureRoute *editor)
{
    if (m_openedMaps.isEmpty() || !editor || editor->calculating() || !editor->routingError().isEmpty()
        || editor->approximating() || editor->approximationPreview())
        return false;
    const auto points = editor->points();
    if (points.isEmpty())
        return false;
    if (points.size() == 1) {
        routeToPlace(points.constFirst().toPointF());
        return true;
    }
    if (editor->hasRoutedLegs()) {
        return m_routePlanner.followTrack({editor->toGpx()},
                                          m_location ? m_location->fix() : QGeoPositionInfo());
    }
    QList<QPointF> coordinates;
    coordinates.reserve(points.size());
    for (const auto &point : points)
        coordinates.append(point.toPointF());
    return m_routePlanner.beginThrough(coordinates);
}
