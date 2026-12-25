#pragma once

#include <QObject>

class RouteOverviewTest : public QObject
{
    Q_OBJECT

private slots:
    void presentsGuidanceText();
    void presentsRouteStepEdgeTimes();
    void presentsRouteSummary();
};
