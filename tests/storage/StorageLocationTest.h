#pragma once

#include <QObject>

class StorageLocationTest : public QObject {
    Q_OBJECT
private slots:
    void migrateAndReopen();
    void mediaAndMountFailure();
    void cancellationPreservesPending();
    void cancellationAtCommitPreservesFiles();
    void deathAtCommitCanRetry();
    void destinationLostAtCommitCanRetry();
    void commitBarrierWorker();
    void interruptedCopyCanRetryAfterReopen();
    void separateMediaSurvivesDataMove();
    void rejectsUnavailableAndReentrantChanges();
    void rejectedSelectionPreservesPending_data();
    void rejectedSelectionPreservesPending();
    void mediaFailureAndRetry();
    void settingsFailureDoesNotSchedule();
    void settingsFailureAtCommitPreservesOriginal();
    void destinationDisappearsDuringCopy();
    void interruptedProcessCanRetry();
    void migrationWorker();
    void migratedStorageReconnectsAcrossProcesses();
    void migratedMediaReconnectsAcrossProcesses();
    void retryRejectsWrongDeviceAfterReopen();
    void missingSelectedStorageReconnects_data();
    void missingSelectedStorageReconnects();
    void pendingDestinationReconnectsAfterReopen();
    void reconnectWorker();
    void reportsStorageCapacity();
    void rejectsReplacedStorageRootsAfterReopen();
    void rejectedSameNameKeepsSelectedAfterReopen_data();
    void rejectedSameNameKeepsSelectedAfterReopen();
    void escapedLocalUrlRoundTrip_data();
    void escapedLocalUrlRoundTrip();
    void explicitSettingsFilesAreIndependent();
    void legacyStorageInspectionIsReadOnly();
    void recoveryCandidateInspectionIsReadOnly();
    void recoverySelectionDetectsReplacement();
    void recoveryReviewInvalidatesConsent();
    void setupInventoryIsBoundedAndReadOnly();
    void lockedSetupInventoryIsAdvisory();
};
