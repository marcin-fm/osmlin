#pragma once

#include <QObject>

class TrackRouteInfoTest : public QObject
{
    Q_OBJECT

private slots:
    void preservesSurfaceColoringAcrossWidthEditAndExport();
    void rendersCollapsedRouteEdges();
    void rendersJoinedSegmentColors();
    void fallsBackForMissingRouteRange();
    void distinguishesWinterAndIceEdges();
};
