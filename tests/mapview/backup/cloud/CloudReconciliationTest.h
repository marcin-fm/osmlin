#pragma once

#include <QObject>

class CloudReconciliationTest : public QObject
{
    Q_OBJECT
private slots:
    void suppressesCancelledCloudRequest();
    void movesCurrentTrackAndAppearanceToTrash();
    void refreshesAfterPartialTrashFailure();
    void restoresVersionFromTrash();
    void resolvesOptedInFavoriteSyncConflict();
    void restoresUploadedVersionsAfterRestart();
    void cloudChoicePreparationInterruption_data();
    void cloudChoicePreparationInterruption();
    void cloudChoiceImportLifetime();
    void cloudChoiceRestoresFavoritesWithCurrentAuthority();
    void cloudChoiceDoesNotReplaceFavoritesAfterAuthorityChanges();
    void postUploadPreparation_data();
    void postUploadPreparation();
    void syncPreparationCanDestroyCloudBackup();
    void manualUploadDuringSyncPreparation();
    void manualUploadAfterReentrantRefresh();
    void manualUploadDuringSignOut();
    void manualUploadDuringBackupReplacement();
    void manualUploadAfterCloudDestruction();
    void manualUploadAfterProviderDestruction();
    void placeBackupDestroyedDuringRestore();
};
