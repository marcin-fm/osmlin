#pragma once

#include <QObject>

class RunningMeasurementTest : public QObject
{
    Q_OBJECT

private slots:
    void ignoresRetiredDiscoverySignals();
    void cancelsBeforeDiscoveryStarts();
    void decodesBasePacket();
    void decodesStrideAndDistance();
};
