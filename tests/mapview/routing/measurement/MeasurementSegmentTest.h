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
};
