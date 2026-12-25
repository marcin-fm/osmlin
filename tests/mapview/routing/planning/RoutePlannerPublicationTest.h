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
};
