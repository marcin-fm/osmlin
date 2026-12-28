#pragma once

#include <QObject>

class TrackFilterCriteriaTest : public QObject
{
    Q_OBJECT

private slots:
    void roundsHdopLimitsAndSamples();
    void clampsHighElevationMinimum();
    void smoothsWithoutMeasurementCriteria();
    void comparesSingletonAndPairedSamples();
    void derivesSpeedAcrossSegmentGaps();
    void derivesSpeedWithMissingTimes();
    void derivesSpeedAtMillisecondPrecision();
    void roundsSingletonSpeed();
    void roundsAltitudeWithoutShiftingAttributes();
    void checksElevationAvailabilityThreshold();
    void filtersPartiallyMeasuredTracks();
    void ignoresEachUnavailableCriterion();
};
