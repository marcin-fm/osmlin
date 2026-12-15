#pragma once

struct RasterLayers
{
    bool overlay = false;
    bool underlay = false;
    bool showPolygons = false;
    int overlayOpacity = 100;
    int vectorOpacity = 255;

    bool operator==(const RasterLayers &other) const
    {
        return overlay == other.overlay && underlay == other.underlay
            && showPolygons == other.showPolygons && overlayOpacity == other.overlayOpacity
            && vectorOpacity == other.vectorOpacity;
    }
};
