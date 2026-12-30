#pragma once

#include <QCoreApplication>
#include <QByteArray>
#include <QFile>
#include <QProcess>
#include <QScopeGuard>
#include <QTest>

class OfflineMapsTest : public QObject
{
    Q_OBJECT

    [[nodiscard]] static auto scopedRegionsFile(const QByteArray &path)
    {
        const auto previousValue = qgetenv("OSMLIN_REGIONS_FILE");
        const bool wasSet = qEnvironmentVariableIsSet("OSMLIN_REGIONS_FILE");
        qputenv("OSMLIN_REGIONS_FILE", path);
        return qScopeGuard([previousValue, wasSet] {
            if (wasSet)
                qputenv("OSMLIN_REGIONS_FILE", previousValue);
            else
                qunsetenv("OSMLIN_REGIONS_FILE");
        });
    }

    static bool restartCurrentCase(QProcess &child, const QString &completionMarker)
    {
        child.start(QCoreApplication::applicationFilePath(),
                    {QStringLiteral("--suite"), QStringLiteral("offline-maps-gui"),
                     QString::fromLatin1(QTest::currentTestFunction())});
        if (!child.waitForStarted()) {
            qWarning().noquote() << "Could not start child test:" << child.errorString();
            return false;
        }
        if (!child.waitForFinished(60000)) {
            child.kill();
            child.waitForFinished();
            const auto output = child.readAllStandardOutput() + child.readAllStandardError();
            qWarning().noquote() << "Child test did not finish:" << child.errorString() << output;
            return false;
        }

        const auto output = child.readAllStandardOutput() + child.readAllStandardError();
        if (child.exitStatus() != QProcess::NormalExit || child.exitCode() != 0) {
            qWarning().noquote() << "Child test failed:" << output;
            return false;
        }
        if (!QFile::exists(completionMarker)) {
            qWarning().noquote() << "Child test did not complete its fixture:" << output;
            return false;
        }
        return true;
    }

private slots:
    void includesManagedMapsOnRestore();
    void preservesUnavailableMapsOnRestore();
    void opensDownloadDetailsOnPhone();
    void identifiesMapBeforeDownloadOnNarrowPhone();
    void scrollsOfflineMapsInLandscapeWithTouch();
    void opensSelectedAndInstalledMapsFromPicker();
    void rejectsStaleCatalogLinkConsent();
    void navigatesDownloadRegionsOnPhone();
    void opensDrawerUpdateCountWithTouch();
    void firstRunManualAndOfflineFailure();
    void firstRunSkip();
    void firstRunOpensInstalledMap();
    void firstRunIgnoresNonStandardMapInstalls();
    void installedDownloadReactionsTrackServiceLifecycle();
    void firstRunLocationDeniedAndRetry();
    void opensOfflineMapsFromNotificationAndWikipediaRequest();
    void opensOfflineMapsFromNotificationAndWikipediaRequest_data();
    void firstRunDownloadsRegionsAndRetries();
    void firstRunWaitsForPositionUpdate();
    void firstRunWaitsForPositionUpdate_data();
    void firstRunRestoreNavigation();
    void firstRunRestoreObligationSurvivesExternalBackupEntry();
    void firstRunRestoreObligationSurvivesManualEntry();
    void firstRunContinueKeepsDownload();
    void firstRunDownloadCancelAndStorage();
    void firstRunResumesMapSelection();
    void firstRunRestoresPendingNearby();
    void firstRunNearbyProcessRestart();
    void firstRunManualNavigationCancelsNearby();
    void firstRunManualAfterNearbyFallback();
    void firstRunLowSpaceRecovery();
    void storageSettingsRestartWithTouch();
    void storageWorkflowRestartAndCloseTransitions();
    void rejectsStorageRestartWhileBusy();
    void migratedStorageReopensLibraries();
    void confirmsActiveDownloadCancellationOnPhone();
    void opensInstalledMapOnPhone();
    void togglesDownloadedMapBoundariesWithTouch();
    void managesLocalMapOnPhone();
    void selectsLocalMapsOnPhone();
    void activatesNewDownloadOnPhone_data();
    void activatesNewDownloadOnPhone();
    void sortsLocalResourcesWithTouch();
    void duplicateMapConfirmationOnPhone();
    void duplicateConsentReentryKeepsNextDialog();
    void retriesOfflineDownloadAfterRestartWithTouch();
    void preservesRasterOnFailedUpdateWithTouch();
    void validatesRasterCatalogZoomDefaults();
    void appliesLiveMapUpdateWithTouch();
    void updatesOpenMapOnPhone();
    void protectsLinkedDownloadedTrackWithTouch();
};
