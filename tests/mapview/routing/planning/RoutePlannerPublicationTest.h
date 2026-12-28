#pragma once

#include <QObject>

class RoutePlannerPublicationTest : public QObject
{
    Q_OBJECT

private slots:
    void settingsReplacedDuringSelection();
    void beginToConfirmsProfile();
    void selectsCoincidentStopAndDestination();
    void choiceConfirmsProfile();
    void rejectsQuickActionDuringChoice();
    void nestedChoiceDuringQuickAction();
    void quickActionConfirmsProfile();
    void stopInsertionConfirmsProfile();
    void stopEditConfirmsProfile();
    void quickActionChangesEndpoints();
    void quickActionDuringGuidance();
    void routePlannerSelectionPublicationClear();
    void routePlannerSelectionPublicationReplacementAndIteration();
    void movesStopsDuringTargetPublication();
    void routePlannerSelectionPublicationProfileAndSettingsChanges();
    void routePlannerSelectionPublicationInsertClear();
    void routePlannerSelectionPublicationInsertReplacement();
    void routePlannerSelectionPublicationApplyClear();
    void routePlannerSelectionPublicationTransitProfile();
    void replaceFallbackProfileDuringPublication();
    void replaceFallbackSettingsDuringPublication();
    void repeatFallbackProfileDuringPublication();
    void cancelFallbackDuringPublication();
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
