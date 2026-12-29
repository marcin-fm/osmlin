#pragma once

#include <QObject>

class SpokenManeuverTest : public QObject
{
    Q_OBJECT
private slots:
    void redLightCameraPreference();
    void sharedEngineVoicePreferences();
    void reentrantVoicePreferences();
    void excludesSilentMockVoiceEngine();
    void voiceCatalogTracksSelectionAndEngineOrder();
    void voiceCatalogFollowsProfile();
    void voiceCatalogNotificationAllowsReplacementAndDeletion();
    void strictSpeedTolerance();
    void speedWarningIntervals();
    void recordedGpsStatus();
    void followsSavedTurnWithStraight();
    void readsSavedRoundaboutAngle();
    void disablesSpeechDuringLoss();
    void newerFixDuringRecovery();
    void deviationDelivery_data();
    void deviationDelivery();
    void deviationResetOrder();
    void deletionDuringDeviation();
    void repeatWindow();
    void obsoleteRetry();
    void followingStreet();
    void emptyInstruction();
    void repeatTurnAround();
    void repeatWhileOffRoute();
    void intermediateAt50m();
    void intermediateAt200m();
    void intermediateAt230m();
    void intermediateAt435m();
    void associatedStop();
    void includesFollowingTurnAtSpeedThreshold();
    void scalesManeuverTiming();
    void timesAircraftPrompts();
};
