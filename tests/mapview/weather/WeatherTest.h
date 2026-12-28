#pragma once

#include <QObject>

class WeatherTest : public QObject
{
    Q_OBJECT

private slots:
    void webClientReplyLifetimeLoopback();
    void managesOfflineWeatherForecast();
    void preservesWeatherTileRequestCachePolicy();
    void checksOnlineTileCacheProbes();
    void checksAsyncTileCacheProbes();
    void guardsWeatherDownloads();
    void usesCachedTilesWithProviderOffline();
    void separatesWeatherPackageSources();
    void importsCatalogWeatherAfterRestart();
    void replacesOpenCatalogWeatherSafely();
    void managesOpenCatalogWeatherLifecycle();
    void opensCatalogWeatherAndRejectsBadUpdateWithTouch();
    void playsOfflineWeatherForecast();
    void playbackStopsBeforeTimeBoundaries();
    void playbackPausesForPendingTiles();
    void playbackCanStopDuringStartNotification();
    void importedWeatherContourNetworkBoundary();
    void weatherOpacityIsProfileScoped();
    void weatherOpacityPersistsAcrossReconstruction();
    void downloadsWeatherForecast();
    void retriesWeatherForecastAfterCancellation();
    void refreshesRegionalWeatherForecast();
    void preservesWeatherOnIncompleteRefresh();
    void weatherFramesRequireCompleteCoverage();
    void weatherRegionBounds();
    void weatherRealRegionManifest();
    void weatherRefreshRecoveryAcrossRestart();
    void refreshesInactiveWeatherRegion();
    void refreshesQueuedWeatherRegionsWithoutOpenForecast();
    void weatherWifiOnlyDefersUpdates();
    void weatherRefreshReentrySkipsRemovedRegion();
    void weatherRefreshSecondWifiCallbackRemovesCurrentRegion();
    void weatherDownloadErrorClearReentry();
    void weatherRefreshErrorClearRemovesCurrentRegion();
    void weatherDownloadCallbackDestroysOwner();
    void weatherMutableCallbacksRetainState();
    void weatherRefreshWifiCallbackCannotReenterScan();
    void weatherRefreshWifiCallbackDestroysOwner();
    void weatherDownloadRejectsReentrantCatalogReplacement();
    void weatherDownloadClockCancellationAndClear();
    void weatherDownloadClockDestroysOwner();
    void weatherPendingClockPreservesPriorWatcherFile();
    void weatherAutomaticClockEligibilityAndRetry();
    void automaticWeatherRefreshRechecksWifiFallback();
    void automaticWeatherRefreshRechecksWifiFallbackDuringStart();
    void automaticWeatherRefreshSkipsWifiForNotDueRegion();
    void weatherCompletionClockDestroysOwner();
    void weatherStaleClockDestroysOwner();
    void observesWeatherPointerLifetime();
    void retainsDownloadedWeatherRegions();
    void downloadsWeatherWithTouch();
    void showsOfflineWeatherWithTouch();
    void opensOfflineWeatherThroughWorkflow();
};
