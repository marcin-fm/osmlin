#pragma once

#include <QObject>

class AstronomyTest : public QObject
{
    Q_OBJECT

private slots:
    void calculatesSkyAndEclipses();
    void restoresAndRemovesStarCatalog();
    void opensAstronomyWithTouch();
    void calculatesSunriseAndSunset();
    void selectsMapModeFromAmbientLight();
    void suppressesAmbientChangesThroughTenSeconds();
    void showsSolarWidgetsWithTouch();
    void configuresDesktopSolarWidgetMode();
};
