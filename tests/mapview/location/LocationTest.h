#pragma once

#include <QObject>

class LocationTest : public QObject
{
    Q_OBJECT

private slots:
    void nearbyIgnoresRejectedDeviceFixes();
    void locationRequestsAvailableMethods();
    void restoredCenterAndDeviceFixesAreDistinct();
    void restoredCenterWaitsForLocationTouch();
    void locationDiagnosticIsOptInAndCoordinateFree();
    void rejectsStaleInitialDeviceFix();
    void rejectsFutureDatedDeviceFix();
    void locationSuspendDoesNotRestoreStaleFix();
    void locationWakeWithoutPreviousFixAcceptsQueuedUpdate();
    void followsLocationWithTouch();
    void locationRadiusProfile();
    void filtersSpeedsForAutoZoom();
    void autoZoomsWhileFollowing();
    void autoFollowAfterManualMovement();
    void arrivalDistanceProfilesAndThresholds();
    void showsCoordinateWidgetsWithTouch();
    void showsLiveLocationWidgets();
    void showsSatelliteStatusWithTouch();
    void orientsMapWithTouchAndBearing();
    void selectsMapOrientationOnDesktop();
    void showsWideDesktopCompass();
};
