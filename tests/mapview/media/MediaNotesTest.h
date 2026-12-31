#pragma once

#include <QObject>

class MediaNotesTest : public QObject
{
    Q_OBJECT

private slots:
    void managesMediaNotes();
    void preservesDerivedNotesAfterDisappearance();
    void preservesStagedPhotoDuringStorageChanges();
    void readsRecordingDates();
    void sortsRecordingsByMetadata();
    void managesMediaNoteLifecycle();
    void countsFavoritesWithDuplicateMediaLinks();
    void reportsMissingMediaWithSelection();
    void formatsMediaDurations();
    void restoresMediaGridColumns();
    void restoresMediaGridView();
    void sortsMediaByCachedDuration();
    void migratesMediaLibrary();
    void selectsMediaStorageWithTouch();
    void recordsAudioNoteWithTouch();
    void recordsSyntheticAudioNoteWithTouch();
    void placeActionsTransitionControl_data();
    void placeActionsTransitionControl();
    void placeActionsHeldGesture_data();
    void placeActionsHeldGesture();
    void placeActionsPartialRelease_data();
    void placeActionsPartialRelease();
    void placeActionsFreshSheetPinch();
    void placeActionsTouchCancel();
    void placeActionsDragPinchHandoff();
    void placeActionsDesktopChooserLifecycle();
    void opensPhotoCaptureWithoutCamera();
    void opensVideoCaptureWithoutCamera();
    void autoplaysAudioLibraryRowWithTouch();
    void zoomsMediaPhotoWithTouch();
    void showsReadableMediaGridWithTouch();
    void restoresViewedMediaPositionWithTouch_data();
    void restoresViewedMediaPositionWithTouch();
    void restoresRemovedMediaPositionWithTouch_data();
    void restoresRemovedMediaPositionWithTouch();
    void reportsPhotoLibraryFailuresWithTouch();
    void selectsMediaWithLongPress();
    void reportsPartialMediaDeletionWithTouch();
    void deletesOnlyLongPressedPhotoWithTouch();
    void showsMediaLibraryRowOnMapWithTouch();
    void opensMediaNotePinWithTouch();
};
