#pragma once

#include <QObject>

class TrackLibraryChangeTest : public QObject
{
    Q_OBJECT
private slots:
    void downloadedReplacementNotifiesIdentityChange();
    void importsPastDanglingLinkWithSourceTime();
    void destroysNearestCityOwnerDuringNotification();
    void replacesNearestCityCollectionDuringClear();
    void staleTrackAppearanceDoesNotChangeNextTrack();
    void persistsBatchPaletteWithoutChangingTracks();
    void trackIdentityFollowsMovesAndRejectsReplacements();
    void reportsRemovedFolderWhenSelectionSaveFails();
    void retainsFolderFailureAcrossErrorCallbacks();
    void removesEditedTrackDuringErrorClear();
    void removesVisitedTrackDuringErrorClear();
    void shiftsEditedTrackDuringErrorClear();
    void reentersSavedWaypointEditOnErrorClear();
    void showOnMapFitsWhenVisibilitySaveFails();
    void directionsDoesNotFitWhenVisibilitySaveFails();
    void trackDirections_data();
    void trackDirections();
    void supersededDirections_data();
    void supersededDirections();
    void trackAcceptanceSurvivesSupersession_data();
    void trackAcceptanceSurvivesSupersession();
    void viewDestroyedDuringTrackReveal();
    void directionsFollowsIdentityAfterRowRemoval();
    void exportProtectsInsertingTrack();
    void exportResolvesManagedDirectoryAlias();
    void exportRespectsMissingIndexedFile();
    void exportRejectsSourceLink();
    void exportRejectsDanglingLink();
    void exportToExternalFile_data();
    void exportToExternalFile();
    void newExportPreservesLateArrival();
    void failedExportRemovesPartialFile();
    void newExportPreservesPermissions();
    void exportPicker_data();
    void exportPicker();
};
