#pragma once

#include <QObject>

class RouteProximityTest : public QObject
{
    Q_OBJECT

private slots:
    void roundsAndroidEdges();
    void matchesFavoritesAcrossDateline();
    void usesFloatForRadiusAndClosestLeg();
};
