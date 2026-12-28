#pragma once

#include <QObject>
#include <QPointF>

class MapView;

class PointClearObserver : public QObject
{
    Q_OBJECT
public:
    QObject *window = nullptr;
    MapView *map = nullptr;
    QPointF target;
    bool reached = false;
public slots:
    void actionChanged();
};

class MapActionTest : public QObject
{
    Q_OBJECT

private slots:
    void relocatesQuickActionTracksAcrossProfiles();
    void persistsNavigationQuickActionOptions();
    void persistsLayerQuickActionChoices();
    void migratesLegacyQuickActionList();
    void mapLayerQuickActionsWithTouch();
    void mapStyleQuickActionsWithTouch();
    void rejectsUnavailableStylesWithTouch();
    void quickActionOptionsWithTouch();
    void quickActionDeviceAndSimulationSettingsWithTouch();
    void opensAndAcceptsGpxSimulationPickerFromQuickAction();
    void opensAndAcceptsGpxSimulationPickerFromSettings();
    void disabledRasterLayerQuickActions();
    void firstIntermediateActionCreatesMissingDestination();
    void quickActionPointPickerDispatchContract();
    void quickActionWorkflowDispatchContract();
    void quickActionWorkflowRouteAndControlDispatch();
    void transitNavigationConfirmationAvailability();
    void programmaticPointSelectionReadsCenterAfterClear();
    void cyclesAvailableProfilesWithQuickActions();
    void appliesLatestProfileAfterReentrantAutoFollowChange();
    void quickAddressRequestLifecycle();
    void quickPlaceCreationUsesCurrentCenter();
    void quickPlaceResolvedAddressAndWaypointFallback();
    void quickWaypointLookupAndDirectSave();
    void namedWaypointDoesNotCancelPendingFavoriteLookup();
    void invalidQuickWaypointReportsFailure();
};
