#pragma once

#include "offline-maps/MapDownloads.h"

#include <QObject>

class MapDownloadsTest : public QObject
{
    Q_OBJECT

private:
    void verifyDelayedAlarmKeepsAnchorAfterRestart(
        LiveUpdateSchedule::Frequency frequency, const QDateTime &anchor,
        const QDateTime &expected, const QString &generationKey = {});

private slots:
    void initTestCase();
    void reportsMissingRegionBoundaries();
    void packagedRegionFallbackAndUpdates();
    void downloadsRegionBoundariesAndRetries();
    void matchesDownloadedMapBoundaries();
    void parsesNestedCatalogEntries();
    void showsCatalogItemDetails();
    void parsesAndFiltersSpecializedMaps();
    void managesStarCatalog();
    void managesFont();
    void managesRasterCatalog();
    void managesElevationCatalog();
    void managesGpxCatalog();
    void managesWeatherCatalog();
    void managesRecordedVoiceCatalog();
    void installsValidatedVoiceSnapshot();
    void managesTravelResources();
    void installsAndListsMap();
    void preservesExistingMapOnInvalidArchive();
    void preservesExistingMapWhenInstallationCancelled();
    void corruptUpdateLeavesInstalledMapUntouched();
    void checksStorageBeforeReplacingMap();
    void reportsDownloadStorageSummary();
    void warnsBeforeFirstTrackDownload();
    void checksFirstTrackDestinationAncestor();
    void firstTrackHardFailureAndPrecedence();
    void duplicateMapKeepBoth_data();
    void duplicateMapKeepBoth();
    void retryReportsPendingMeteredConfirmation();
    void retryKeepsOriginalPluginVoiceOwner();
    void retryRejectsChangedPluginSourceAfterRestart();
    void retryRejectsChangedPluginSourceDuringMeteredPrompt();
    void retryRejectsLegacyPluginVoice();
    void retryRejectsLegacyPluginNamespace();
    void retryReportsSynchronousMeteredConfirmation();
    void retryRejectsUnrelatedPendingMeteredConfirmation();
    void retryRejectsExistingSameIdConfirmation_data();
    void retryRejectsExistingSameIdConfirmation();
    void retryReportsSynchronousDuplicateConfirmation_data();
    void retryReportsSynchronousDuplicateConfirmation();
    void retryReportsSynchronousLowSpaceDecline();
    void retryReportsSynchronousLowSpaceAcceptance();
    void retryRejectsSynchronousStartFailure();
    void duplicateConsentClearedOnDecline_data();
    void duplicateConsentClearedOnDecline();
    void duplicateMapFailureSurvivesRestart_data();
    void duplicateMapFailureSurvivesRestart();
    void queuedUpdateStopsForNewCounterpart();
    void duplicateApprovalClearedWhenEntryDisappears();
    void rejectsChangedCatalogDuringDuplicateConfirmation();
    void warnsBeforeDownloadLeavesLittleSpace();
    void rejectsReplacedPluginDuringConfirmation();
    void rejectsReaddedPluginDuringConfirmation();
    void meteredDeclineResumesOneShotCheck();
    void migratesLegacyDownloadRecovery();
    void retainsMultipleFailedDownloadsAcrossRestart();
    void reportsRecoveryDiscardSettingsFailure();
    void retriesRecoveryAfterSettingsDirectoryReturns();
    void successfulRecoveryInstallStaysSuccessfulWhenCleanupSyncFails();
    void failedPartialDownloadAndCancellation();
    void retriesNetworkFailureAfterRestart();
    void specializedResourcePreflightAndRetry();
    void downloadsWithUnknownCatalogSizes();
    void identifiesAvailableUpdates_data();
    void identifiesAvailableUpdates();
    void matchingBackupSuppressesUpdate();
    void countsActiveNetworkCatalogUpdates();
    void recoversFromMalformedCatalogRefresh();
    void countsAuxiliaryMapUpdatesInDrawer();
    void replacesMapAndClearsUpdate();
    void identifiesWikipediaArticleUpdate();
    void updatesAllRegionsDespiteOneFailedDownload();
    void updateAllPreflightsAggregateSpace();
    void updateAllWarnsWhenSpaceIsLow();
    void updateAllRejectsChangedDeferredBatch();
    void cancelUpdateLeavesInstalledMapUntouched();
    void managesLocalMapsAndRejectsConflicts();
    void retainsLocalConflictAcrossRestart();
    void managesLocalMapsInBatch();
    void groupsInstalledResources();
    void sortsLocalResourcesBySize();
    void localRowsUseFirstMatchingCatalogEntry();
    void preservesInstalledPluginSource();
    void rejectsAmbiguousManualDownload();
    void installsLiveUpdateAndTracksBaseMap();
    void stopsLiveSeriesIfAnyPatchFails();
    void checksDueLiveMapsAfterRestart();
    void normalizesMalformedLivePreferencesPerRegion();
    void weeklyInitialScheduleSurvivesRestart();
    void manualWeeklyCheckPreservesPendingAlarm();
    void elapsedWeeklyRetryRunsAfterRestart();
    void delayedWeeklyAlarmKeepsAnchorAfterRestart();
    void delayedHourlyAlarmKeepsAnchorAfterRestart();
    void delayedDailyAlarmKeepsAnchorAfterRestart();
    void dailyFailureAndLegacyMigrationSurviveRestart();
    void upgradesLegacyWeeklySchedules();
    void weeklyMigrationRetriesSettingsWrite();
    void wifiPreferenceRetriesSettingsWrite();
    void nativeSettingsSharePendingWrites();
    void upgradesLegacyWeeklyMissingAlarm_data();
    void upgradesLegacyWeeklyMissingAlarm();
    void pausesAutomaticLiveUpdatesAcrossRestart();
    void aggregateLiveSpaceRejectsAndRetries();
    void wifiRestrictionRetriesPerRegionAndAllowsManualChecks();
    void wifiLossAfterLiveIndexStopsScheduledDownload();
    void cancelledLiveCheckIsRetried();
    void earlyLiveFailureAfterCancellationIsRetried();
    void navigatesCatalogRegions();
    void selectsWikipediaCoverageAndFallback();
    void selectsStandardCoverageAndFallback();
    void ranksWikipediaArticleCoverage();
};
