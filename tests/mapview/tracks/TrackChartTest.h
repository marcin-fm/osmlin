#pragma once

#include <QObject>

class TrackChartTest : public QObject
{
    Q_OBJECT

private slots:
    void selectsSegmentedChartPointWithTouch();
    void routeElevationChartAndMissingData();
    void segmentAnalysisRejectsStaleAndInvalidChoices();
    void routeAnalysisPreservesRetainedCoordinates();
    void analyzesTrackSections();
    void analyzesTrackElevationGaps();
    void isolatesSparseElevationSegments();
    void analyzesTrackJoinedClockCorrection();
    void analyzesTrackMissingClocks();
    void analyzesTrackMissingClocks_data();
    void analyzesTrackBoundaryClocks();
    void analyzesTrackGeneralSlopes();
    void analyzesTrackClockCorrection();
    void analyzesTrackSparseCharts();
    void preservesTimedSlopeEndpointAcrossMalformedTail_data();
    void preservesTimedSlopeEndpointAcrossMalformedTail();
};
