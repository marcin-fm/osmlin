#pragma once

#include <QObject>

class TrackRecordingFilterTest : public QObject
{
    Q_OBJECT

private slots:
    void rejectsFutureProviderFixBeforeRecording();
    void recordsStaleFixWithoutRewindingMap();
    void normalizesFutureRecorderInput();
    void persistsNormalizedFixIntervals();
    void rollsBackRejectedNormalizedFix();
    void filtersRecordingFixes();
    void persistsExplicitEmptyActivity();
    void discardsSamplesWhenMonitoringDisabled();
    void samplesAcrossWallClockJumps();
    void discardsSamplesWhenEndpointChanges();
    void discardsSamplesWhenProfileChanges();
    void manualRecordingBoundaryCanBeRetried();
    void filtersRecordingSpeedAtConfiguredThreshold();
    void persistsRecordingFiltersAndMetrics();
    void exportsDelayedRecordingMarkersAfterRecovery();
    void derivesRecordingMovingTimeAcrossRecovery();
    void recoversRecordingElevationMetrics();
};
