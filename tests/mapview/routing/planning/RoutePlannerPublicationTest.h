#pragma once

#include <QObject>

class RoutePlannerPublicationTest : public QObject
{
    Q_OBJECT

private slots:
    void routePlannerSelectionPublicationClear();
    void routePlannerSelectionPublicationReplacementAndIteration();
    void routePlannerSelectionPublicationProfileAndSettingsChanges();
    void routePlannerSelectionPublicationInsertClear();
    void routePlannerSelectionPublicationInsertReplacement();
    void routePlannerSelectionPublicationApplyClear();
    void routePlannerSelectionPublicationTransitProfile();
    void routePlannerSelectionPublicationDeletion();
    void routePlannerSelectionPublicationStopsActiveGuidance();
    void routePlannerSelectionPublicationPreservesOrdinaryCalculation();
    void routePlannerQuickActionKeepsOrdinaryTargetSignal();
    void routePlannerQuickActionArrivalPauseClearReentry();
    void routePlannerQuickActionArrivalPauseDeletion();
    void routePlannerArrivalGuidanceChangedClear();
    void routePlannerArrivalGuidanceChangedReplacement();
    void routePlannerArrivalGuidanceChangedDeletion();
    void routePlannerArrivalGuidanceChangedOrdinary();
    void routePlannerQuickActionStopRemovalClearReentry();
    void routePlannerQuickActionStopRemovalDeletion();
    void routePlannerQuickActionStopRemovalUsesCallbackFix();
    void routePlannerQuickActionOrdinaryStopRemovalClearReentry();
    void routePlannerQuickActionOrdinaryStopRemovalDeletion();
};
