#pragma once

#include <QObject>

class TrackTargetTest : public QObject
{
    Q_OBJECT

private slots:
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
