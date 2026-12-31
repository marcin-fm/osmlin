#pragma once

#include "mapview/map/scenarios/MapScenariosTest.h"

// Startup and search scenarios retain their original suite ordering.
class StartupSearchScenariosTest : public MapScenariosTest
{
    Q_OBJECT
private slots:
    void screenWakeProfilesAndRelease();
    void opensMapAndKeepsItAfterInvalidInput();
    void preservesAppearancePreviewAfterRejectedStyle();
    void rendersAndRespondsToInput();
    void tiltsMapWithTouchAndRestoresProfile();
    void zoomControlRejectsMapPinch();
    void panPinchHandoff_data();
    void panPinchHandoff();
    void pinchPanHandoff_data();
    void pinchPanHandoff();
    void pinchHandoffIdReuse_data();
    void pinchHandoffIdReuse();
    void pinchHandoffImmediateReuse_data();
    void pinchHandoffImmediateReuse();
    void controlsRemainUsableAfterBrowsing_data();
    void controlsRemainUsableAfterBrowsing();
    void restoresMapAndCamera();
    void searchesOfflineMapsOnPhone();
    void selectsInitialSearchOriginWithDeviceFix();
    void searchesNearbyPlaceWithTouch();
    void searchesPlusCodeLocalitiesInObf();
    void discardsSearchResultsFromReplacedCollection();
    void keepsReplacementSearchBusyWhenCollectionChangesDuringReset();
    void defersSearchOwnerDestructionAfterNotification_data();
    void defersSearchOwnerDestructionAfterNotification();
    void abortsSearchWorkerWhenOwnerIsDestroyed();
    void cancelsSearchDebounceWhenOwnerIsDestroyed();
    void searchesNamedPointsOfInterest();
    void showsPoiNamesWithTouch();
    void opensCoordinateResultWithTouch();
    void completesPartialCoordinateWithTouch();
    void completesSouthernPartialCoordinateWithTouch();
    void opensGeoLinksOnPhone();
    void waitsForLinkedRouteStart();
    void linkedRoutePublishesReentrantOptionChangesInOrder();
    void linkedRouteContinuesAfterSettingsReload();
    void linkedRouteUsesProfileChangedDuringOptionNotification();
    void opensNavigationLinkOnPhone();
    void searchesFavoritesWithTouch();
    void searchesPoiCategoriesWithTouch();
    void searchesLocalizedPoiCategoriesWithTouch();
    void reopensRealPoiHistoryWithLocale();
    void searchesLocalizedPoiFilters();
    void reopensSearchHistoryWithTouch();
    void historySortLocationAvailability();
    void activatesHistoryAcrossSynchronousReset();
    void cancelsAndDeletesMixedHistorySelection();
    void revealsHistorySelectionKeyboardFocus();
    void browsesOfflineAddressesWithTouch();
    void searchesFullOfflineAddressWithTouch();
    void recordsTypedRouteAddressWithTouch();
    void searchesOfflinePostcodes();
    void selectsMapPoiWithTouch();
};
