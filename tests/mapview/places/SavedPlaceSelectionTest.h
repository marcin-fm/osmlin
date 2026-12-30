#pragma once

#include <QObject>

class SavedPlaceSelectionTest : public QObject
{
    Q_OBJECT

private slots:
    void ordersEmbeddedAndStandaloneSelection();
    void tapsBackAfterScrollingFavoriteNameOffscreen();
    void selectsVisibleFavoritesWithTouch();
    void rejectsFavoriteUnderRegularFile();
    void importsLegacyParkingReminder();
    void rejectsEditOfRemovedCoincidentFavorite();
};
