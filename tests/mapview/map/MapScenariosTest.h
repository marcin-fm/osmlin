#pragma once

#include <QObject>

class MapScenariosTest : public QObject
{
    Q_OBJECT
private slots:
    void portalAppTheme();
    void configuresCoordinateGridRendererState();
    void projectedGridSearchRefillsExcludedResults();
    void invalidProfileGridClearsPreviousSelection_data();
    void invalidProfileGridClearsPreviousSelection();
    void coordinateGridChangesOnlyOnAcceptedMutation();
    void projectsNativeCoordinateGrids();
    void managesExternalMapStyles();
    void appliesExternalMapStyleWithTouch();
    void preservesAppearancePreviewAfterRejectedStyle();
    void previewAppTheme();
    void effectiveAppTheme();
    void missingBreezeScheme();
    void nativePaletteFallback();
    void describesDesktopMapModesWithTouch();
    void switchesMapModeWithTouch();
    void showsCoordinateGridWithTouch();
    void switchesMapAppearanceWithTouch();
    void opensMapAndKeepsItAfterInvalidInput();
    void rendersAndRespondsToInput();
    void tiltsMapWithTouchAndRestoresProfile();
    void restoresMapAndCamera();
    void mapControlQuickActionWorkflow();
    void selectsMapLabelPreferences();
    void changesMapLanguageWithTouch();
    void configuresRenderAttributes();
    void showsDepthContoursWithTouch();
    void readsGeoTiffElevation();
    void rendersTerrainOverlayWithTouch();
    void rendersOfflineContourLines();
    void terrainModeReentrantRestoration();
    void terrainZoomRangeModel();
    void terrainOpacityProfiles();
};
