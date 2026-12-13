#pragma once

#include <QObject>

class MapActionTest : public QObject
{
    Q_OBJECT

private slots:
    void mapLayerQuickActionsWithTouch();
    void disabledRasterLayerQuickActions();
};
