#pragma once

#include <QObject>

class CloudReconciliationTest : public QObject
{
    Q_OBJECT
private slots:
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
