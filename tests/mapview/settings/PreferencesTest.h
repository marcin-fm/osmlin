#pragma once

#include <QObject>

class PreferencesTest : public QObject
{
    Q_OBJECT

private slots:
    void cleanup();
    void selectsDisplayLanguageWithTouch();
    void displayLanguageSwipeLeavesMapStill();
    void displayLanguageFocusAndResize();
    void changesCompactUnitsWithKeyboard_data();
    void changesCompactUnitsWithKeyboard();
    void revealsCompactUnitKeyboardFocus_data();
    void revealsCompactUnitKeyboardFocus();
    void formatsProfileUnits();
    void fallsBackOnInvalidPedestrianUnits();
    void derivesAltitudeFromDistanceUnits();
    void changesUnitsWithTouch();
    void adjustsScreenControlWithTouch();
    void switchLabelsAvoidIndicators_data();
    void switchLabelsAvoidIndicators();
    void changesUnitsOnDesktop();
    void opensSettingsLanding_data();
    void opensSettingsLanding();
    void globalSettingsWithoutProfiles();
    void roundTripsCoordinateFormats();
    void checksTaggedSwissGrids();
    void restoresNormalizedFormats();
    void searchesProjectedCoordinateSystems();
    void changesCoordinateFormatsWithTouch();
    void opensProjectedCoordinatesWithTouch();
    void keepsProjectedCoordinateFieldsReachable();
};
