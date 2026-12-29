#pragma once

#include <QObject>

class PluginTest : public QObject
{
    Q_OBJECT

private slots:
    void readsAndroidOpeningHoursWithTranslator();
    void persistsBundledPlugins();
    void skiPluginProfileLifecycle();
    void nauticalPluginProfileLifecycle();
    void migratesBoatAvailability_data();
    void migratesBoatAvailability();
    void duplicateRoutingProfilesUseFirstRouter();
    void isolatesPluginRoutersByOwner();
    void showsBundledPluginIconsInCompactDrawer();
    void togglesBundledPluginsWithTouch();
    void togglesBundledPluginsOnDesktop();
    void storesAndroidPluginPackages();
    void preservesForwardPluginResourceOwners();
    void activatesAndroidPluginStyles();
    void activatesAndroidPluginRasterSources();
    void convertsPluginRasterExpiryValues();
    void restoresEmptyPackagedRaster();
    void managesPackagedSqliteRasterSources();
    void activatesAndroidPluginProfiles();
    void downloadsAndroidPluginMapWithTouch();
    void rejectsDeepPluginFeedMapping();
    void downloadsPluginFeedGpx();
    void cancelsPendingPluginFeedOnDisableAndDestruction();
    void doesNotRestartPendingPluginFeedOnRepeatedEnable();
    void installsPluginFeedGpxInSubfolder();
    void rejectsSwappedGpxSubfolderDuringInstall();
    void downloadsPluginFeedGeoTiff();
    void downloadsPluginFeedStarMap();
    void downloadsPluginFeedWeather();
    void downloadsPluginFeedFont();
    void downloadsPluginFeedVoice();
    void marksPluginDeletedMapsDeprecated();
    void keepsFirstPluginVoiceForSameName();
    void protectsInstalledVoiceFromOtherOwners();
    void rejectsUnusablePluginStyles_data();
    void rejectsUnusablePluginStyles();
    void rejectsMalformedPluginPackages_data();
    void rejectsMalformedPluginPackages();
    void opensPluginPackageWithTouch();
    void identifiesPluginPackageActions();
    void opensPluginUpdateWithTouch();
    void togglesPluginStylesWithTouch();
};
