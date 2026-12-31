#pragma once

#include <QObject>

class RasterTest : public QObject
{
    Q_OBJECT

private slots:
    void switchesPrimaryMapSourceWithTouch();
    void opensLocalRasterSources();
    void reopensRasterAfterFailedReads();
    void preservesRasterSelectionTransitions();
    void reconcilesRasterRendererLayers();
    void showsLocalRasterWithTouch();
    void managesOnlineRasterCatalog();
    void preservesOfflineTilesAcrossExpiration();
    void rendersOnlineRasterWithTouch();
    void rendersOnlineRasterWithMobileBreeze();
};
