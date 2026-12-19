#pragma once

#include <QObject>

class TrackTargetTest : public QObject
{
    Q_OBJECT

private slots:
    void restoresTrackNavigationTargets();
    void rejectsMalformedSavedTrackStop();
    void pausedSimulationRetargetResumesNewRoute();
};
