#pragma once

#include <QObject>

class RoutePoiSearchLifetimeTest : public QObject
{
    Q_OBJECT

private slots:
    void handlesRoutePoiSearchLifetime();
    void retainsDismissalsAcrossRejectedFilters();
    void ignoresSupersededPoiResults();
    void ignoresReplacedPlannerPublications();
    void destroysObserverBeforePlanner();
};
