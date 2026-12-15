#pragma once

#include <QObject>

class OsmEditingTest : public QObject
{
    Q_OBJECT

private slots:
    void storesOsmNoteDrafts();
    void cancelsNearbyOsmNotesWhenViewportBecomesInvalid();
    void loadsNearbyOsmNotes();
    void clearsNearbyOsmNotesWhenMapCloses();
    void draftsOsmNotesWithTouch();
    void persistsAndExportsOsmPoiDrafts();
    void publishesOsmPoiDrafts();
    void publishesOsmPoiWithTouch();
    void uploadsOsmGpxTraces();
    void uploadsOsmGpxWithTouch();
    void draftsOsmPoiWithTouch();
    void confirmsRealPoiDeletionWithTouch();
    void publishesOsmNoteDrafts();
    void publishesOsmBulkDrafts();
    void publishesOsmBulkPoiDrafts();
    void publishesOsmBulkWithTouch();
    void signsInToOsmAndPublishesEdits();
    void publishesOsmNotesWithTouch_data();
    void publishesOsmNotesWithTouch();
};
