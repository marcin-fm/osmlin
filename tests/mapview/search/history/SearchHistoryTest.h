#pragma once

#include <QObject>

class SearchHistoryTest : public QObject
{
    Q_OBJECT
private slots:
    void requiresCompleteHouseIdentity();
    void rejectsReentrantSearchHistoryWrites();
    void rejectsCorruptHistoryFrequency();
    void retainsImportedHistoryIdentity();
    void matchesNormalizedHistoryWords();
    void storesSearchHistory();
    void retainsNavigationAfterFailedRecord();
    void retriesClearWhileDisabled();
    void ranksAndFiltersCombinedHistory();
    void groupsFutureHistoryByStandaloneMonth();
    void recordsAlternateNamesFromIndexedPoiSearch();
    void filtersTourismInEnglishAndFrench();
    void retainsRecordedPoiMetadataUntilMoved();
    void resolvesHistoryAddressTypes();
    void sortsHistoryByAnalyzedTrackStart();
    void removesHistoryBatchAtomically();
    void restoresSourceBackedHistoryAfterFailedRemoval();
    void accessesExactSearchHistoryEntry();
};
