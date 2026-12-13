#pragma once

#include <QObject>

class TrackRecordingFilterTest : public QObject
{
    Q_OBJECT

private slots:
    void filtersRecordingFixes();
    void manualRecordingBoundaryCanBeRetried();
    void filtersRecordingSpeedAtConfiguredThreshold();
    void persistsRecordingFiltersAndMetrics();
    void exportsDelayedRecordingMarkersAfterRecovery();
    void derivesRecordingMovingTimeAcrossRecovery();
    void recoversRecordingElevationMetrics();
};
