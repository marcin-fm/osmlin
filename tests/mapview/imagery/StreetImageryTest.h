#pragma once

#include <QObject>

class StreetImageryTest : public QObject
{
    Q_OBJECT

private slots:
    void formatsPanoramaxViewerUrl();
    void reloadsMapillaryCreatorAttribution();
    void loadsMapillaryWithFilters();
    void persistsMapillaryProviderAcrossPluginRestart();
    void keepsStandalonePictureSequenceUnavailable();
    void cancelsSequenceStartedDuringLoadingNotification();
    void navigatesLoadedImagerySequence();
    void retriesFailedImageryTile();
    void opensMapillaryPictureWithTouch();
    void selectsRemainingImageryProviderWithTouch();
    void clearsBothImageryProvidersWhenMapCloses();
    void clearsOnlyDetachedPanoramaxFeatures();
    void loadsPanoramaxViewport();
    void keepsPanoramaxCalendarDay();
    void filtersPanoramaxSequenceTimestamps();
    void filtersPanoramaxSequenceOffsets();
    void usesPanoramaxWinterOffset();
    void filtersInvalidPanoramaxDates();
    void opensPanoramaxPictureWithTouch();
    void showsPanoramaxCaptureDate_data();
    void showsPanoramaxCaptureDate();
};
