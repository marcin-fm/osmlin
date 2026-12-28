#pragma once

#include <QObject>

class MapChromeTest : public QObject
{
    Q_OBJECT
private slots:
    void layout_data();
    void layout();
    void normalizesTransportOptions();
    void restoresTransportOverridesByProfile();
    void restoresMapLabelsAcrossProfilesAndSessions();
    void selectsUniqueProjectedGridFormats();
    void restoresTerrainZoomAndMissingPalettes();
};
