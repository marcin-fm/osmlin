#pragma once

#include <QObject>

class AisIntegrationTest : public QObject
{
    Q_OBJECT

private slots:
    void showsAisReceiverWithoutPlugins();
};
