#include <OsmAndCore/QtExtensions.h>
#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Utilities.h>

#include "RevealPlace.h"
#include "MapRenderInput.h"

#include <QtMath>
#include <algorithm>

void revealPlace(OsmAnd::IMapRenderer &renderer, const MapRenderInput &input, double scale)
{
    const auto location = OsmAnd::Utilities::convertLatLonTo31({input.position.y(), input.position.x()});
    OsmAnd::PointI screen;
    if (!renderer.obtainScreenPointFromPosition(location, screen, true))
        return;
    const auto safe = input.safeRect;
    const QPointF logical(screen.x / scale, screen.y / scale);
    const QPointF desired(std::clamp(logical.x(), safe.left(), safe.right()),
                          std::clamp(logical.y(), safe.top(), safe.bottom()));
    if (desired == logical)
        return;
    renderer.setMapTarget({qRound(desired.x() * scale), qRound(desired.y() * scale)}, location);
}
