#pragma once

#include <OsmAndCore/QtExtensions.h>

#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Map/MapMarkersCollection.h>

class SelectedPlacePin
{
public:
    void show(OsmAnd::IMapRenderer &renderer, const OsmAnd::PointI &location,
              const QString &caption, qreal scale);
    void hide(OsmAnd::IMapRenderer &renderer, bool refreshSubsections);
    void reset(OsmAnd::IMapRenderer *renderer);

private:
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_provider;
    std::shared_ptr<OsmAnd::MapMarker> m_marker;
};
