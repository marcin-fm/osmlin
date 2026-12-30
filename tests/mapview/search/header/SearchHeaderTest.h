#pragma once

#include <QObject>

class SearchHeaderTest : public QObject
{
    Q_OBJECT
private slots:
    void preservesAddressQueryOnTouchReopen_data();
    void preservesAddressQueryOnTouchReopen();
    void clearsWideSearchHeaderAfterReopen();
    void opensWideSearchHeaderWithinWindow();
    void showsPopulatedHistoryOnFirstSearchOpen_data();
    void showsPopulatedHistoryOnFirstSearchOpen();
    void opensHistoryFromWhitespaceSearchWithTouch();
    void clearsCompactSearchQueryWithTouch();
    void keepsSearchKeyboardFocusOnOpenAndResize();
    void opensCategorySuggestionFromHistory_data();
    void opensCategorySuggestionFromHistory();
    void showsMissingOfflineMapForCategories();
    void showsPopulatedOfflineCategory();
};
