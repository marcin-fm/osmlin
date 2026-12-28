#pragma once

#include <QObject>

class PublicTransportTest : public QObject
{
    Q_OBJECT

private slots:
    void cleanup();
    void transitStopLookupPublishesNewestOnly();
    void transitStopLookupInvalidatesOnMapReplacement();
    void transitStopLookupWaitsDuringMapDestruction();
    void editsTransportExclusionsWithTouch();
    void browsesTransitStopWithTouch();
    void routesPublicTransportOffline();
    void rejectsMissingTransitCoverage();
    void restrictsTransitAlternatives();
    void rejectsIntermediateTransitDestination();
    void showsTransitItineraryWithTouch();
};
