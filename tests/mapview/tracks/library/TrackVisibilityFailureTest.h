#pragma once
#include <QObject>

class TrackVisibilityFailureTest : public QObject
{
    Q_OBJECT
private slots:
    void limitExperiment_data();
    void limitExperiment();
    void persistentLimitExperiment_data();
    void persistentLimitExperiment();
    void waypointCommitReentry_data();
    void waypointCommitReentry();
    void waypointCommitOwnerLoss_data();
    void waypointCommitOwnerLoss();
    void waypointRevealFailureKeepsCommit();
    void markerNotificationsSurviveReentry_data();
    void markerNotificationsSurviveReentry();
    void failedNestedSelectionKeepsError();
    void removeTrackDuringFailedJoin();
};
