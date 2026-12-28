#pragma once

#include <QObject>

class AvoidedRoadRestoreTest : public QObject
{
    Q_OBJECT

private slots:
    void rejectsUnsafeAvoidedRoadPlans();
    void changesProfileDuringLookupCompletion();
    void changesMapsDuringLookupCompletion();
};
