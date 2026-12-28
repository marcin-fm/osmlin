#pragma once

#include <QObject>

class Obd2ReadingTest : public QObject
{
    Q_OBJECT
private slots:
    void convertsVehicleMetrics();
    void validatesAdapterVoltageResponse();
    void rejectsInvalidVoltage_data();
    void rejectsInvalidVoltage();
};
