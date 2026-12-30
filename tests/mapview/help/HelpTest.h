#pragma once

#include <QObject>

class HelpTest : public QObject
{
    Q_OBJECT

private slots:
    void browsesHelpWithTouch();
    void preservesHelpPassageAcrossRotation();
    void preservesOfflineIndexError();
    void opensDirectionsOverRenderedMap();
    void dismissesDrawerOverSearchWithTouch();
    void wideMapHasOneToolbarAcrossSearch();
    void updatesDesktopDrawerIconWithPalette();
    void offlineMapsDrawerIconMatchesLayout();
    void drawerInterceptsMapTouch();
    void drawerDismissalDoesNotTapMap_data();
    void drawerDismissalDoesNotTapMap();
    void wideMenuScrollAndDismissalLeaveMapStill();
    void pendingMapTapMenuTiming();
    void modalDismissalHeldTouchLeavesMapStill();
};
