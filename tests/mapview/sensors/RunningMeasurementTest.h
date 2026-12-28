#pragma once

#include <QObject>

class RunningMeasurementTest : public QObject
{
    Q_OBJECT

private slots:
    void decodesBasePacket();
    void decodesStrideAndDistance();
};
