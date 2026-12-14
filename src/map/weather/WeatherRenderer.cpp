#include <OsmAndCore/QtExtensions.h>

#include "WeatherRenderer.h"
#include "weather/WeatherContours.h"

#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Map/GeoBandSettings.h>
#include <OsmAndCore/Map/GeoTileObjectsProvider.h>
#include <OsmAndCore/Map/MapObjectsSymbolsProvider.h>
#include <OsmAndCore/Map/MapPresentationEnvironment.h>
#include <OsmAndCore/Map/MapPrimitivesProvider.h>
#include <OsmAndCore/Map/MapRasterLayerProvider_Software.h>
#include <OsmAndCore/Map/WeatherRasterLayerProvider.h>
#include <OsmAndCore/Map/WeatherTileResourcesManager.h>

#include <utility>

namespace MapViewPrivate {
namespace {
constexpr int lowWeatherLayer = 3;
constexpr int highWeatherLayer = 4;
constexpr int weatherContourLayer = 5;
constexpr int weatherContourSubsection = 1;
}

void WeatherRenderer::synchronize(const WeatherForecast::Layer &snapshot)
{
    if (!(snapshot == m_snapshot)) {
        m_snapshot = snapshot;
        m_pending = true;
    }
}

void WeatherRenderer::reset(OsmAnd::IMapRenderer &renderer)
{
    clearRaster(renderer);
    clearContours(renderer);
    m_pending = true;
}

void WeatherRenderer::updateIfPending(OsmAnd::IMapRenderer &renderer,
    const std::shared_ptr<const OsmAnd::ResolvedMapStyle> &style, qreal scale,
    float magnifier, float textScale, bool night)
{
    if (!std::exchange(m_pending, false))
        return;

    if (!m_snapshot.resources || m_snapshot.band == WeatherForecast::Off) {
        clearRaster(renderer);
    } else {
        const QList<OsmAnd::BandIndex> bands{static_cast<OsmAnd::BandIndex>(m_snapshot.band)};
        const auto provider = [&](OsmAnd::WeatherLayer layer) {
            return std::make_shared<OsmAnd::WeatherRasterLayerProvider>(
                m_snapshot.resources, layer, m_snapshot.time, m_snapshot.time,
                OsmAnd::HOUR_IN_MILLISECONDS, bands, true);
        };
        renderer.setMapLayerProvider(lowWeatherLayer, provider(OsmAnd::WeatherLayer::Low));
        renderer.setMapLayerProvider(highWeatherLayer, provider(OsmAnd::WeatherLayer::High));
    }
    updateContours(renderer, style, scale, magnifier, textScale, night);
    if (m_snapshot.resources)
        renderer.setDateTime(m_snapshot.time);
}

void WeatherRenderer::clearRaster(OsmAnd::IMapRenderer &renderer)
{
    renderer.resetMapLayerProvider(lowWeatherLayer);
    renderer.resetMapLayerProvider(highWeatherLayer);
}

void WeatherRenderer::clearContours(OsmAnd::IMapRenderer &renderer)
{
    renderer.resetMapLayerProvider(weatherContourLayer);
    if (m_contourSymbols)
        renderer.removeSymbolsProvider(m_contourSymbols);
    m_contourSymbols.reset();
}

void WeatherRenderer::updateContours(OsmAnd::IMapRenderer &renderer,
    const std::shared_ptr<const OsmAnd::ResolvedMapStyle> &style, qreal scale,
    float magnifier, float textScale, bool night)
{
    clearContours(renderer);
    if (!m_snapshot.resources || !style || m_snapshot.contourBand == WeatherForecast::Off)
        return;

    const auto band = static_cast<OsmAnd::BandIndex>(m_snapshot.contourBand);
    auto bands = m_snapshot.resources->getBandSettings();
    const auto settings = bands.value(band);
    if (!settings)
        return;

    const auto contourStyle = WeatherContours::style(m_snapshot.contourBand, m_snapshot.contourUnit);
    if (contourStyle.option.isEmpty())
        return;

    const auto environment = std::make_shared<OsmAnd::MapPresentationEnvironment>(
        style, scale, magnifier, textScale);
    const QHash<QString, QString> styleSettings{
        {contourStyle.option, QStringLiteral("true")},
        {QStringLiteral("nightMode"), night ? QStringLiteral("true") : QStringLiteral("false")}
    };
    environment->setSettings(styleSettings);

    QHash<OsmAnd::ZoomLevel, QList<double>> levels;
    const auto minimum = m_snapshot.resources->getMinTileZoom(OsmAnd::WeatherType::Contour, OsmAnd::WeatherLayer::High);
    const auto maximum = m_snapshot.resources->getMaxTileZoom(OsmAnd::WeatherType::Contour, OsmAnd::WeatherLayer::High);
    for (int zoom = minimum; zoom <= maximum; ++zoom) {
        const auto level = static_cast<OsmAnd::ZoomLevel>(zoom);
        const auto values = environment->getWeatherContourLevels(contourStyle.key, level);
        const auto thresholds = WeatherContours::thresholds(m_snapshot.contourBand, values,
                                                              m_snapshot.contourUnit, settings->internalUnit);
        if (!thresholds.isEmpty())
            levels.insert(level, thresholds);
    }
    if (levels.isEmpty())
        return;

    if (settings->contourLevels != levels) {
        bands[band] = std::make_shared<const OsmAnd::GeoBandSettings>(
            settings->unit, settings->unitFormatGeneral, settings->unitFormatPrecise,
            settings->internalUnit, settings->opacity, settings->colorProfilePath,
            settings->contourStyleName, levels);
        m_snapshot.resources->setBandSettings(bands);
    }
    const auto tileSize = m_snapshot.resources->getTileSize();
    const auto objects = m_snapshot.createContourProvider();
    const auto primitiviser = std::make_shared<OsmAnd::MapPrimitiviser>(environment);
    const auto primitives = std::make_shared<OsmAnd::MapPrimitivesProvider>(objects, primitiviser, tileSize);
    m_contourSymbols = std::make_shared<OsmAnd::MapObjectsSymbolsProvider>(primitives, tileSize, nullptr, true);
    renderer.addSymbolsProvider(weatherContourSubsection, m_contourSymbols);
    renderer.setSymbolSubsectionConfiguration(weatherContourSubsection,
        OsmAnd::SymbolSubsectionConfiguration().setOpacityFactor(m_snapshot.contourOpacity));
    renderer.setMapLayerProvider(weatherContourLayer,
        std::make_shared<OsmAnd::MapRasterLayerProvider_Software>(primitives, false, true));
    renderer.setMapLayerConfiguration(weatherContourLayer,
        OsmAnd::MapLayerConfiguration().setOpacityFactor(m_snapshot.contourOpacity));
}

}
