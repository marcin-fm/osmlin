#pragma once

#include "mapview/map/MapScenariosTest.h"

class SettingsScenariosTest : public MapScenariosTest
{
    Q_OBJECT
private slots:
    void routesDashboardHistoryWithTouch();
    void opensDashboardOnEligibleStartup();
    void doesNotPushDashboardDuringFirstRunWithDownloads();
    void pushesDashboardWhenWorkflowStartupIsEligible();
    void opensArabicDrawerSearchWithTouch();
    void switchesDrawerProfileInRtlWithTouch();
    void opensDashboardFromDrawerWithTouch();
    void opensProfilesAndLauncherActions();
    void overlayQuickActionsWithTouch();
    void persistsKeyboardBindings();
    void persistsQuickActions();
    void mapModeQuickActionWithTouch();
    void quickMapActions();
    void quickActionsWithTouch();
    void cyclesOrientationWithQuickAction();
};
