#pragma once

#include <QObject>

class MapActionTest : public QObject
{
    Q_OBJECT

private slots:
    void mapLayerQuickActionsWithTouch();
    void mapStyleQuickActionsWithTouch();
    void quickActionOptionsWithTouch();
    void quickActionDeviceAndSimulationSettingsWithTouch();
    void disabledRasterLayerQuickActions();
    void firstIntermediateActionCreatesMissingDestination();
    void transitNavigationConfirmationAvailability();
    void cyclesAvailableProfilesWithQuickActions();
    void quickAddressRequestLifecycle();
};
