#pragma once

#include <QObject>

// Initial theme scenarios precede the rest of the map-window suite.
class MapScenariosTest : public QObject
{
    Q_OBJECT
private slots:
    void effectiveAppTheme();
    void previewAppTheme();
    void portalAppTheme();
    void missingBreezeScheme();
    void nativePaletteFallback();
};
