#pragma once

#include <QObject>

class MapMarkerTest : public QObject
{
    Q_OBJECT

private slots:
    void storesMapMarkers();
    void preservesMissingLegacyCreationTime();
    void refusesToOverwriteCorruptMarkers();
    void tracksMarkerModelLifetime();
    void notifiesActiveMarkerProperties();
    void selectsActiveMarkerRouteLocations();
    void markerSideWidgetBackend();
    void markerSideWidgetTouch();
    void sortsActiveMapMarkers();
    void sortsMapMarkersWithTouch();
    void savesActiveMarkersAsGpx();
    void savesMarkerTrackWithTouch();
    void plansMarkerRouteWithTouch();
    void markerRouteFitsLandscape();
    void retriesMarkerRouteAfterLocationFix();
    void clearsMarkerRouteRetryOnSelectionChange();
    void clearsMarkerRouteRetryOnModelReset();
    void replaysFavoriteGroupRenameAfterMarkerWriteFailure();
    void keepsRecreatedGroupUnlinkedAfterMarkerWriteFailure();
    void synchronizesFavoriteMarkers();
    void favoriteHistoryCheckpoints();
    void recoversFavoriteHistory();
    void rendersFavoritePinAtMapCenter();
    void anchorsPointedPinAtCoordinate();
    void hitTestsPointedAndCenteredPins();
    void enablesFavoriteMarkersWithTouch();
    void showsLongFavoriteMarkerGroups();
    void recoversWaypointHistoryAcrossMarkerCommit();
    void blocksWritesWithMalformedHistoryJournal();
    void synchronizesTrackWaypointMarkers();
    void selectsTrackWaypointCategoriesWithTouch();
    void managesMapMarkersWithTouch();
    void closesMarkerActionsOnScroll();
    void scrollsEmptyMarkerInstructionsWithTouch();
    void scrollsPlaceCoordinatesWithoutPanningMap();
    void compactPlaceCoordinatesRemainReachable();
    void savedFavoriteCoordinatesRemainReachable();
    void observesPlaceSelectionPublicationOrder();
    void observesReentrantPlaceReplacementDuringDismissal();
    void revealsSelectedPlaceAboveCompactSheet();
    void chooserPreservesPendingRevealOnCancelAndReplacesItOnSelection();
};
