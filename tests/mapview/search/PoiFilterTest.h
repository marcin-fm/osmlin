#pragma once

#include <QObject>

class MapSearch;

class PoiFilterTest : public QObject
{
    Q_OBJECT

    static void checkPackagedCategories(MapSearch &search);

private slots:
    void matchesTranslatedKeysByKind();
    void persistsLocalizedCategoryAlongsideCustomFilter();
    void decodesLegacyRecentFilters();
    void coupledClearPreservesFilterEdits_data();
    void coupledClearPreservesFilterEdits();
    void filterEditDuringErrorRecoverySupersedesClear();
    void failedClearRespectsSettingsReload();
    void failedClearReportsFilterRestoreFailure();
    void historyLostDuringFilterClear();
    void searchLostDuringFilterRecovery();
    void storesCustomPoiFilters();
    void rejectsUnwritablePoiSettings();
    void rollsBackCoupledHistoryClear();
    void reconcilesLatePluginRecents();
    void observesFailedFilterWriteBeforeRollback();
    void preservesFilterBindingDuringError_data();
    void preservesFilterBindingDuringError();
    void clearsRecentAfterNestedFilterAttempt();
    void destroysSearchDuringErrorReload();
    void selectsCommittedFiltersDuringFailure();
    void destroysSearchDuringCategorySelection();
    void destroysSearchDuringFilterEdit_data();
    void destroysSearchDuringFilterEdit();
    void observesFilterRemovalNotifications();
    void refreshesSelectedPoiFilterAtSynchronization();
    void matchesCustomPoiConditions();
    void prefersSelectedAdditionalToRawTag();
    void interpretsLocalizedNamesAndContacts();
    void validatesContactUrls();
    void editsCustomPoiFiltersWithTouch();
    void resolvesLocalizedPoiPhrases();
    void preservesNamedPlaceIdentity();
    void mergesPlaceMetadataWithoutReranking();
    void checksPoiCatalogVisibility();
    void matchesRouteTilesAcrossDateline();
    void searchesEnglishFallbackPoiTypeSuggestions();
};
