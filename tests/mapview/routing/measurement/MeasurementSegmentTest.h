#pragma once

#include <QObject>

class MeasurementSegmentTest : public QObject
{
    Q_OBJECT

private slots:
    void removesEitherSideOfGap();
    void movesGapOwnerToEnd();
    void movesLastPointBeforeGap();
    void tracksSavedRevisionAcrossUndoBranch();
    void reversesTrailingSingletonAcrossTwoGaps();
    void restoresUnknownModeWhenUndoingReversal();
    void exportsTimeAfterZeroSpeedEdge_data();
    void exportsTimeAfterZeroSpeedEdge();
    void preservesNonGapRoutePointProfiles();
    void clearsIncomingProfileBeforeStraightPoint();
    void insertsBeforeStraightEndpoints();
    void inheritsFirstOutgoingProfile();
};
