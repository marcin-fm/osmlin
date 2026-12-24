#pragma once

#include <QObject>

class TrackTargetTest : public QObject
{
    Q_OBJECT

private slots:
    void arrivalRollbackClearSupersedesPublication();
    void arrivalRollbackReplacementSupersedesPublication();
    void arrivalRollbackDeletionStopsPublication();
    void arrivalRollbackPublishesInOrder();
    void arrivalRollbackDismissalSupersedesPublication();
    void arrivalRollbackDeletionDuringRouteNotification();
    void arrivalRollbackPublishesRestoredStopsInOrder();
    void arrivalRollbackDeletionDuringStopsNotification();
    void arrivalRollbackStartingGuidanceSupersedesPublication();
    void arrivalRollbackResumingGuidanceSupersedesPublication();
    void arrivalRecalculationResumesSuccessfulRoute();
    void arrivalRollbackRetainsQuickActionPurpose();
    void arrivalRollbackRestoresFailedTrackContinuation();
    void arrivalTransactionFollowsSchedulerReplacementAndDiscard();
    void ordinaryResultStopsAfterDeletion();
    void ordinaryResultPreservesReplacementIntent();
    void ordinaryResultNotificationOrder();
    void supersededCalculationAdmission_data();
    void supersededCalculationAdmission();
    void deletedDuringCalculationAdmission_data();
    void deletedDuringCalculationAdmission();
    void failedResultChangeDestinationSupersedesPublication();
    void quickActionInitializationSupersedesPublication();
    void quickActionInitializationDeletionStopsPublication();
    void dismissesPublishedRoutePoiSynchronously();
    void replacesRouteSearchDuringBusyNotification();
    void destroysRoutePlannerDuringBusyNotification();
    void requeriesRoutePoiDuringPublication();
    void trackApproachModesAndStartChanges();
    void trackApproachSavedCheckpoint();
    void restoresTrackNavigationTargets();
    void rejectsMalformedSavedTrackStop();
    void quickActionSignalOrderForPendingStart();
    void pausedSimulationRetargetResumesNewRoute();
    void simulationCanceledFromActiveNotification();
    void simulationLocationReplacedDuringStartup();
    void simulationStoppedFromRecordingNotification();
    void simulationReplacedFromNavigationNotification();
    void simulationLatestLocationReplacementWins();
    void simulationRestartedDuringLocationReplacement();
    void simulationPausedDuringStartup();
    void simulationRestartedFromActiveNotification();
    void simulationEndsWhenLocationDestroyed();
    void simulationLocationDestroyedDuringStop();
};
