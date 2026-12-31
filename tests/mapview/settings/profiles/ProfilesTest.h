#pragma once

#include <QObject>

class ProfilesTest : public QObject
{
    Q_OBJECT

private slots:
    void cleanup();
    void switchesDesktopProfileMenu();
    void configuresCompactMapAndDirections();
    void restoresLauncherProfileChoice();
    void profileHeaderLargeTextWithTouch();
    void narrowDrawerFitsProfileAndUploadLabels();
    void persistsAccessibilitySpeechRate();
    void changesAccessibilitySpeechRateWithTouch();
    void pausesAndResumesNavigationWithTouch();
    void showsNavigationQuickActionLabelsAndEnabledState();
    void persistsApplicationProfiles();
    void observesActivationTokenOrdering();
    void ordersDuplicateWidgetIdsInSavedLayout();
    void scrollsProfileWithPhasedWheel_data();
    void scrollsProfileWithPhasedWheel();
    void opensDashboardAndMyPlacesWithTouch();
    void scrollsDashboardOptionsInLandscape();
    void dashboardOptionsKeyboardVisibility();
    void persistsMainMenuDashboardEntry();
    void profileRowSwipeDoesNotChangeAvailability();
};
