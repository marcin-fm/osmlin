#pragma once

#include <QObject>

class PoiFilterTest : public QObject
{
    Q_OBJECT

private slots:
    void storesCustomPoiFilters();
    void matchesCustomPoiConditions();
    void editsCustomPoiFiltersWithTouch();
    void resolvesLocalizedPoiPhrases();
    void checksPoiCatalogVisibility();
    void searchesEnglishFallbackPoiTypeSuggestions();
};
