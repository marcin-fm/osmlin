#pragma once

#include <OsmAndCore/Map/AmenitySymbolsProvider.h>
#include <OsmAndCore/Map/TransportStopSymbolsProvider.h>

class PoiIcons final : public OsmAnd::CoreResourcesAmenityIconProvider
{
public:
    explicit PoiIcons(qreal scale, bool labels);
    sk_sp<SkImage> getIcon(const std::shared_ptr<const OsmAnd::Amenity> &poi,
                           OsmAnd::ZoomLevel zoom, bool large) override;
    QString getCaption(const std::shared_ptr<const OsmAnd::Amenity> &poi,
                       OsmAnd::ZoomLevel zoom) const override;

private:
    sk_sp<SkImage> m_fallback;
    bool m_labels;
};

class TransportStopIcons final : public OsmAnd::ITransportRouteIconProvider
{
public:
    explicit TransportStopIcons(qreal scale, bool night);
    sk_sp<const SkImage> getIcon(const std::shared_ptr<const OsmAnd::TransportRoute> &,
                                 OsmAnd::ZoomLevel, bool) const override;

private:
    sk_sp<const SkImage> m_icon;
};
