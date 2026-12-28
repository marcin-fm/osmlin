#pragma once

#include <QObject>

class RouteOverviewTest : public QObject
{
    Q_OBJECT

private slots:
    void formatsStopAndDestinationTimes();
    void presentsGuidanceText();
    void resetsGuidanceAndNavigationState();
    void presentsRouteStepEdgeTimes();
    void presentsRouteSummary();
};
