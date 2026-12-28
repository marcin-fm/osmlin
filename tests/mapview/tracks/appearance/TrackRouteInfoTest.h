#pragma once

#include <QObject>

class TrackRouteInfoTest : public QObject
{
    Q_OBJECT

private slots:
    void preservesSurfaceColoringAcrossWidthEditAndExport();
    void rendersCollapsedRouteEdges();
    void fallsBackForMissingRouteRange();
    void distinguishesWinterAndIceEdges();
};
