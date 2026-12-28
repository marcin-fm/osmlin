#pragma once

#include <QObject>

class TrackRecoveryTest : public QObject
{
    Q_OBJECT

private slots:
    void exportsRecoveredWaypointsByTimestamp();
    void rejectsPartialDraftRecovery();
    void retriesRecoveryAfterSaveReadFailure();
    void preservesLegacyBoundaryIdentityOnRecovery();
    void recoversPopulatedLegacyTrack();
    void recoversInterruptedRecording();
    void recoversUnfinishedTrack();
    void recoversPauseBoundaries();
    void recoversSingleFixTrack();
    void rollsBackFailedRecoveryBoundary();
    void retriesDatedTrackPublication();
    void preservesPauseDuringDatedPublication();
    void rollsBackDraftClearAfterPublication();
};
