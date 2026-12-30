#pragma once

#include <QObject>

class AstronomyTest : public QObject
{
    Q_OBJECT

private slots:
    void calculatesSkyAndEclipses();
    void restoresAndRemovesStarCatalog();
    void opensAstronomyWithTouch();
    void scrollsEclipsesInLandscape_data();
    void scrollsEclipsesInLandscape();
    void scrollsSkyObjectsWithTouch();
    void explainsSelectedObjectBelowHorizon();
    void selectsSkyObjectsWithKeyboard();
    void calculatesSunriseAndSunset();
    void checksPolarDayAndNight();
    void calculatesLocalSolarEvents_data();
    void calculatesLocalSolarEvents();
    void selectsMapModeFromAmbientLight();
    void suppressesAmbientChangesThroughTenSeconds();
    void showsSolarWidgetsWithTouch();
    void configuresDesktopSolarWidgetMode();
};
