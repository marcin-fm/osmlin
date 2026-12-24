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
};
