#pragma once

#include <QObject>

class PoiFilterTest : public QObject
{
    Q_OBJECT

private slots:
    void storesCustomPoiFilters();
    void observesFailedFilterWriteBeforeRollback();
    void observesFilterRemovalNotifications();
    void refreshesSelectedPoiFilterAtSynchronization();
    void matchesCustomPoiConditions();
    void editsCustomPoiFiltersWithTouch();
    void resolvesLocalizedPoiPhrases();
    void preservesNamedPlaceIdentity();
    void checksPoiCatalogVisibility();
    void searchesEnglishFallbackPoiTypeSuggestions();
};
