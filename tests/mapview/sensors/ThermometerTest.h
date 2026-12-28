#pragma once

#include <QObject>

class ThermometerTest : public QObject
{
    Q_OBJECT

private slots:
    void decodesTemperaturePackets();
    void subscribesAndForgetsDevice();
};
