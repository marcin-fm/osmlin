#pragma once

#include <QObject>

class TrackLibraryChangeTest : public QObject
{
    Q_OBJECT
private slots:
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
