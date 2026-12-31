#pragma once

#include <QGeoRectangle>
#include <QPointF>
#include <QRectF>
#include <QString>

// Copied from the GUI input queue during renderer synchronization.
struct MapRenderInput {
    enum Type { Begin, Move, End, Zoom, DoubleTapZoom, ShowPlace, HidePlace, CenterOnLocation, PickRoutePoint, PickMapPoint,
                PickPoi, Rotate, FitBounds, PickMeasurementPoint, Elevate, Tilt, AutoZoom, CancelAutoZoom,
                MeasureTap, MeasureTwoFingerTap, ShowManeuver, RevealPlace, ShowSelectionPin };
    Type type;
    QPointF position;
    qreal zoomDelta = 0;
    qreal rotation = 0;
    QGeoRectangle bounds = {};
    float elevation = 90;
    QPointF secondPosition = {};
    QString caption = {};
    QRectF safeRect = {};
};
