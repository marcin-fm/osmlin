#pragma once

#include <QObject>

class LocationTest : public QObject
{
    Q_OBJECT

private slots:
    void restoredCenterAndDeviceFixesAreDistinct();
    void restoredCenterWaitsForLocationTouch();
    void rejectsStaleInitialDeviceFix();
    void nestedIdenticalSimulatedFixPreservesNotifications();
    void nestedSupersedingSimulatedFixWins();
    void locationSuspendDoesNotRestoreStaleFix();
    void followsLocationWithTouch();
    void expiresLocationFix();
    void showsRadiusForMovement();
    void showsViewAngleForMovement();
    void routeConeVisibilityTransitions();
    void updatesViewAngleCompass();
    void rendersViewAngleCompass();
    void resetsCachedDirection();
    void locationRadiusProfile();
    void filtersSpeedsForAutoZoom();
    void autoZoomsWhileFollowing();
    void restoresNavigationOptionsByProfile();
    void autoFollowAfterManualMovement();
    void autoFollowRealTimer();
    void autoFollowReentrantLocationChanges();
    void autoFollowReentrantLocationDestruction();
    void arrivalDistanceProfilesAndThresholds();
    void showsCoordinateWidgetsWithTouch();
    void hudStatusAndOverlapTouch_data();
    void hudStatusAndOverlapTouch();
    void showsLiveLocationWidgets();
    void appliesProfileAngleToLiveBearing();
    void showsSatelliteStatusWithTouch();
    void orientsMapWithTouchAndBearing();
    void selectsMapOrientationOnDesktop();
    void showsWideDesktopCompass();
    void retainsCompassSelectionOnReselect();
};
