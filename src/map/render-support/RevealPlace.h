#pragma once

class MapRenderInput;

namespace OsmAnd { class IMapRenderer; }

// Move the map target only when the chosen point lies outside its safe area.
void revealPlace(OsmAnd::IMapRenderer &renderer, const MapRenderInput &input, double scale);
