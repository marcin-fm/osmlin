#pragma once

#include <QObject>

class OsmEditingTest : public QObject
{
    Q_OBJECT

private slots:
    void clearsNearbyOsmNotesWhenMapCloses();
    void clearsNearbyOsmNotesWhenProviderIsDetached();
    void opensSelectedOsmNoteOnlyWhenAvailable();
    void draftsOsmNotesWithTouch();
    void switchingOsmNoteDraftsPreservesEdits();
    void persistsAndExportsOsmPoiDrafts();
    void publishesOsmPoiDrafts();
    void publishesOsmPoiWithTouch();
    void uploadsOsmGpxTraces();
    void uploadsOsmGpxWithTouch();
    void draftsOsmPoiWithTouch();
    void poiValidationVisible_data();
    void poiValidationVisible();
    void confirmsRealPoiDeletionWithTouch();
    void publishesOsmBulkDrafts();
    void refusesAmbiguousNoteRetry();
    void protectsEditedQueuedNote();
    void stopsAfterConfirmedNote();
    void retriesOnlyRejectedNote();
    void skipsStaleNoteBeforeDispatch();
    void publishesOsmBulkPoiDrafts();
    void publishesOsmBulkWithTouch();
    void signsInToOsmAndPublishesEdits();
    void publishesOsmNotesWithTouch_data();
    void publishesOsmNotesWithTouch();
};
