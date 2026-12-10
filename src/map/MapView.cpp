#include <OsmAndCore/QtExtensions.h>

#include "MapView.h"
#include <QSettings>
#include "MapRenderAttributes.h"
#include "LocationRadius.h"
#include "desktop/GeoLink.h"
#include "desktop/EffectiveColorScheme.h"
#include <QDynamicPropertyChangeEvent>
#include "editing/OsmPoiEdits.h"
#include "search/CoordinateFormats.h"
#include "search/ProjectedCoordinates.h"
#include "LocalRasterSource.h"
#include "OnlineRasterSources.h"
#include "astronomy/SunriseSunset.h"
#include "tracks/RouteInfoClassifier.h"

#include <QCoreApplication>
#include <QBuffer>
#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QQuickOpenGLUtils>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStyleHints>
#include <QSurfaceFormat>
#include <QTemporaryDir>
#include <QtMath>
#include <QtConcurrentRun>
#include <limits>

#include <OsmAndCore/Data/Amenity.h>
#include <OsmAndCore/Data/ObfFile.h>
#include <OsmAndCore/Data/ObfMapSectionInfo.h>
#include <OsmAndCore/Data/ObfPoiSectionInfo.h>
#include <OsmAndCore/Data/ObfReader.h>
#include <OsmAndCore/Data/ObfRoutingSectionInfo.h>
#include <OsmAndCore/Data/TransportStop.h>
#include <OsmAndCore/GeoTiffCollection.h>
#include <OsmAndCore/GpxDocument.h>
#include <OsmAndCore/Map/AmenitySymbolsProvider.h>
#include <OsmAndCore/Map/AtlasMapRendererConfiguration.h>
#include <OsmAndCore/IFavoriteLocation.h>
#include <OsmAndCore/IFavoriteLocationsCollection.h>
#include <OsmAndCore/Map/GeoTileObjectsProvider.h>
#include <OsmAndCore/Map/GridMarksProvider.h>
#include <OsmAndCore/Map/HeightRasterMapLayerProvider.h>
#include <OsmAndCore/Map/HillshadeRasterMapLayerProvider.h>
#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Map/MapMarkerBuilder.h>
#include <OsmAndCore/Map/MapMarkersCollection.h>
#include <OsmAndCore/Map/MapObjectsSymbolsProvider.h>
#include <OsmAndCore/Map/MapPresentationEnvironment.h>
#include <OsmAndCore/Map/MapPrimitivesProvider.h>
#include <OsmAndCore/Map/MapRasterLayerProvider_Software.h>
#include <OsmAndCore/Map/MapStyleBuiltinValueDefinitions.h>
#include <OsmAndCore/Map/MapStyleEvaluationResult.h>
#include <OsmAndCore/Map/MapStyleEvaluator.h>
#include <OsmAndCore/Map/MapStylesCollection.h>
#include <OsmAndCore/Map/MapSymbol.h>
#include <OsmAndCore/Map/ObfMapObjectsProvider.h>
#include <OsmAndCore/Map/OnlineRasterMapLayerProvider.h>
#include <OsmAndCore/Map/OnlineTileSources.h>
#include <OsmAndCore/Map/SlopeRasterMapLayerProvider.h>
#include <OsmAndCore/Map/TransportStopSymbolsProvider.h>
#include <OsmAndCore/Map/VectorLineBuilder.h>
#include <OsmAndCore/Map/VectorLinesCollection.h>
#include <OsmAndCore/Map/PolygonBuilder.h>
#include <OsmAndCore/Map/PolygonsCollection.h>
#include <OsmAndCore/Map/WeatherRasterLayerProvider.h>
#include <OsmAndCore/Map/WeatherDataConverter.h>
#include <OsmAndCore/ObfsCollection.h>
#include <OsmAndCore/SimpleQueryController.h>
#include <OsmAndCore/SkiaUtilities.h>
#include <OsmAndCore/Utilities.h>
#include <gdal_priv.h>
#include <ogr_spatialref.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <optional>
#include <tuple>
#include <utility>

namespace {
constexpr int baseTileSize = 256;
constexpr int terrainLayer = 2;
constexpr int lowWeatherLayer = 3;
constexpr int highWeatherLayer = 4;
constexpr int weatherContourLayer = 5;
constexpr int weatherContourSubsection = 1;
const auto transportStopsOption = QStringLiteral("transportStops");
constexpr int trackWaypointMinimumZoom = 7;
constexpr int aisMinimumZoom = 6;
constexpr int aisProjectionLimit = 4000;
constexpr int aisMarkerLimit = 1000;

using GridProjection = OsmAnd::GridConfiguration::Projection;
using GridFormat = OsmAnd::GridConfiguration::Format;

template<typename Quantity>
double convertContourThreshold(double value, const QString &unit, const QString &internalUnit)
{
    return Quantity(Quantity::unitFromString(unit), value).toUnit(Quantity::unitFromString(internalUnit));
}

struct GridFormatChoice {
    QLatin1StringView id;
    GridProjection projection;
    GridFormat format = GridFormat::Decimal;
};

constexpr GridFormatChoice gridFormats[] = {
    {QLatin1StringView("builtin:ddd"), GridProjection::WGS84},
    {QLatin1StringView("builtin:ddm"), GridProjection::WGS84, GridFormat::DM},
    {QLatin1StringView("builtin:dms"), GridProjection::WGS84, GridFormat::DMS},
    {QLatin1StringView("builtin:utm"), GridProjection::UTM},
    {QLatin1StringView("builtin:olc"), GridProjection::OLC},
    {QLatin1StringView("builtin:mgrs"), GridProjection::MGRS},
    {QLatin1StringView("builtin:maidenhead"), GridProjection::MLS},
};

const GridFormatChoice *coordinateGridChoice(const QString &id)
{
    const auto *choice = std::find_if(std::begin(gridFormats), std::end(gridFormats),
        [&id](const GridFormatChoice &item) { return item.id == id; });
    return choice != std::end(gridFormats) ? choice : nullptr;
}

int coordinateGridEpsgCode(const QString &format)
{
    if (format == QLatin1String("builtin:swiss_grid"))
        return 21781;
    if (format == QLatin1String("builtin:swiss_grid_plus"))
        return 2056;
    return ProjectedCoordinates::code(format);
}

bool configureCoordinateGrid(const QString &format, OsmAnd::GridConfiguration &grid)
{
    if (const auto *choice = coordinateGridChoice(format)) {
        grid.primaryFormat = grid.secondaryFormat = choice->format;
        grid.secondaryProjection = choice->projection;
        grid.setProjectionParameters();
        return true;
    }
    return ProjectedCoordinates::configureGrid(coordinateGridEpsgCode(format), grid);
}

bool isElevationGeoTiff(const QString &path)
{
    const char *drivers[] = {"GTiff", nullptr};
    using Dataset = std::unique_ptr<GDALDataset, decltype(&GDALClose)>;
    const Dataset data(static_cast<GDALDataset *>(GDALOpenEx(
        QFile::encodeName(path).constData(), GDAL_OF_RASTER, drivers, nullptr, nullptr)), GDALClose);
    if (!data || data->GetRasterCount() != 1 || data->GetRasterBand(1)->GetColorTable())
        return false;

    OGRSpatialReference source, mercator;
    const char *projection = data->GetProjectionRef();
    if (!projection || source.SetFromUserInput(projection) != OGRERR_NONE
        || mercator.importFromEPSG(3857) != OGRERR_NONE || !source.IsSame(&mercator))
        return false;

    double transform[6];
    return data->GetGeoTransform(transform) == CE_None
        && std::all_of(std::begin(transform), std::end(transform), [](double n) { return std::isfinite(n); })
        && transform[1] > 0 && transform[5] < 0 && transform[2] == 0 && transform[4] == 0;
}

QStringList terrainPalettePrefixes(MapView::TerrainMode mode)
{
    switch (mode) {
    case MapView::Hillshade:
        return {QStringLiteral("hillshade_main_"), QStringLiteral("hillshade_color_")};
    case MapView::Slope:
        return {QStringLiteral("slope_")};
    case MapView::Altitude:
        return {QStringLiteral("height_")};
    case MapView::NoTerrain:
        return {};
    }
    return {};
}

QDir terrainPaletteDirectory()
{
    return QDir(QSettings().value(QStringLiteral("storage/data"),
                                  QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).toString()
        + QStringLiteral("/color-palette"));
}

bool validTerrainPalette(const QString &text)
{
    int rows = 0;
    for (const auto &line : text.split(u'\n')) {
        const auto trimmed = line.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(u'#'))
            continue;
        const auto fields = trimmed.split(QRegularExpression(QStringLiteral("[,\\s]+")), Qt::SkipEmptyParts);
        if (fields.size() < 4)
            return false;
        bool ok = false;
        if (fields.first().compare(QStringLiteral("nv"), Qt::CaseInsensitive) != 0) {
            auto first = fields.first();
            if (first.endsWith(u'%'))
                first.chop(1);
            const double value = first.toDouble(&ok);
            if (!ok || !std::isfinite(value))
                return false;
        }
        for (qsizetype i = 1; i < qMin(fields.size(), qsizetype(5)); ++i) {
            const int component = fields.at(i).toInt(&ok);
            if (!ok || component < 0 || component > 255)
                return false;
        }
        ++rows;
    }
    return rows >= 2;
}

QStringList terrainPaletteFiles(MapView::TerrainMode mode, const QString &key)
{
    QStringList files;
    const auto directory = terrainPaletteDirectory();
    for (const auto &prefix : terrainPalettePrefixes(mode)) {
        const QFileInfo file(directory.filePath(prefix + key + QStringLiteral(".txt")));
        if (!file.isFile() || !file.isReadable() || file.size() == 0 || file.size() > 1024 * 1024)
            return {};
        QFile input(file.absoluteFilePath());
        if (!input.open(QIODevice::ReadOnly) || !validTerrainPalette(QString::fromUtf8(input.readAll())))
            return {};
        files.append(file.absoluteFilePath());
    }
    return files;
}

template<typename Provider, typename... Palette>
std::shared_ptr<OsmAnd::IRasterMapLayerProvider> terrainProvider(
    const std::shared_ptr<const OsmAnd::GeoTiffCollection> &collection,
    int minimumZoom, int maximumZoom, const Palette &...palette)
{
    auto provider = std::make_shared<Provider>(collection, palette...);
    provider->setMinVisibleZoom(OsmAnd::ZoomLevel(minimumZoom));
    provider->setMaxVisibleZoom(OsmAnd::ZoomLevel(maximumZoom));
    return provider;
}

struct FrameRequest {
    explicit FrameRequest(MapView *item) : view(item) {}
    QPointer<MapView> view; // Accessed only by the GUI thread.
    std::atomic_bool pending = false;
};

template<typename Sections>
std::optional<OsmAnd::AreaI> sectionBounds(const Sections &sections)
{
    std::optional<OsmAnd::AreaI> bounds;
    for (const auto &section : sections) {
        const auto &area = section->area31;
        if (area.left() >= area.right() || area.top() >= area.bottom())
            continue;
        if (bounds)
            bounds->enlargeToInclude(area);
        else
            bounds = area;
    }
    return bounds;
}

OsmAnd::SingleSkImage symbolImage(const QImage &image)
{
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return OsmAnd::SingleSkImage(OsmAnd::SkiaUtilities::createImageFromData(buffer.data()));
}

OsmAnd::SingleSkImage placePin(qreal scale, const QColor &color)
{
    QImage image(qRound(32 * scale), qRound(40 * scale), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(scale, scale);
    QPainterPath outline;
    outline.moveTo(16, 38);
    outline.cubicTo(12, 31, 2, 24, 2, 16);
    outline.cubicTo(2, 8, 8, 2, 16, 2);
    outline.cubicTo(24, 2, 30, 8, 30, 16);
    outline.cubicTo(30, 24, 20, 31, 16, 38);
    painter.setPen(QPen(Qt::white, 2));
    painter.setBrush(color);
    painter.drawPath(outline);
    painter.setPen(Qt::NoPen);
    painter.setBrush(Qt::white);
    painter.drawEllipse(QPointF(16, 16), 5, 5);
    painter.end();

    return symbolImage(image);
}

OsmAnd::SingleSkImage aisPin(qreal scale)
{
    const int size = std::max(1, qRound(32 * scale));
    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(scale, scale);
    painter.setPen(QPen(Qt::darkGray, 2));
    painter.setBrush(QColor(QStringLiteral("#42b85a")));
    painter.drawPolygon(QPolygonF{{16, 2}, {27, 27}, {16, 23}, {5, 27}});
    painter.end();
    return symbolImage(image);
}

sk_sp<const SkImage> favoritePin(qreal scale, const QColor &color, const QString &shape, const QString &icon)
{
    const int size = std::max(1, qRound(30 * scale));
    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(scale, scale);
    painter.setPen(QPen(Qt::white, 2));
    painter.setBrush(color);
    const QRectF bounds(2, 2, 26, 26);
    if (shape == QStringLiteral("square"))
        painter.drawRoundedRect(bounds, 4, 4);
    else if (shape == QStringLiteral("octagon"))
        painter.drawPolygon(QPolygonF{{9, 2}, {21, 2}, {28, 9}, {28, 21},
                                       {21, 28}, {9, 28}, {2, 21}, {2, 9}});
    else if (shape == QStringLiteral("comment")) {
        QPainterPath outline;
        outline.moveTo(6, 2);
        outline.lineTo(24, 2);
        outline.quadTo(28, 2, 28, 6);
        outline.lineTo(28, 22);
        outline.quadTo(28, 26, 24, 26);
        outline.lineTo(11, 26);
        outline.lineTo(4, 29);
        outline.lineTo(4, 25);
        outline.quadTo(2, 24, 2, 22);
        outline.lineTo(2, 6);
        outline.quadTo(2, 2, 6, 2);
        outline.closeSubpath();
        painter.drawPath(outline);
    } else {
        painter.drawEllipse(bounds);
    }
    painter.end();

    const auto base = symbolImage(image);
    const auto resource = OsmAnd::getCoreResourcesProvider();
    auto glyph = icon.isEmpty() ? QByteArray()
        : resource->getResource(QStringLiteral("map/icons/%1.svg").arg(icon));
    if (glyph.isEmpty())
        glyph = resource->getResource(QStringLiteral("map/icons/special_star.svg"));
    if (glyph.isEmpty() || !base.sp)
        return base.sp;
    const auto symbol = OsmAnd::SkiaUtilities::createImageFromVectorData(glyph, 15 * scale, 15 * scale);
    if (symbol) {
        if (const auto merged = OsmAnd::SkiaUtilities::mergeImages({base.sp, symbol}))
            return merged;
    }
    return base.sp;
}

OsmAnd::SingleSkImage notePin(qreal scale, bool closed, bool draft)
{
    const int size = qRound(24 * scale);
    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(scale, scale);
    painter.setPen(QPen(Qt::white, 2));
    painter.setBrush(draft ? QColor("#e09620") : closed ? QColor("#268050") : QColor("#bd342a"));
    painter.drawEllipse(QRectF(1.5, 1.5, 21, 21));
    painter.setPen(QPen(Qt::white, 2, Qt::SolidLine, Qt::RoundCap));
    if (draft) {
        painter.drawLine(7, 12, 17, 12);
        painter.drawLine(12, 7, 12, 17);
    } else if (closed) {
        painter.drawLine(7, 12, 10, 15);
        painter.drawLine(10, 15, 17, 8);
    } else {
        painter.drawLine(12, 7, 12, 12);
        painter.drawPoint(12, 16);
    }
    painter.end();
    return symbolImage(image);
}

OsmAnd::SingleSkImage locationDot(qreal scale)
{
    QImage image(qRound(24 * scale), qRound(24 * scale), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(scale, scale);
    painter.setPen(QPen(Qt::white, 3));
    painter.setBrush(QColor(QStringLiteral("#2678e5")));
    painter.drawEllipse(QPointF(12, 12), 9, 9);
    painter.end();
    return symbolImage(image);
}

class PoiIcons final : public OsmAnd::CoreResourcesAmenityIconProvider
{
public:
    explicit PoiIcons(qreal scale, bool labels)
        : CoreResourcesAmenityIconProvider(OsmAnd::getCoreResourcesProvider(), scale), m_labels(labels)
    {
        QImage image(qRound(18 * scale), qRound(18 * scale), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(scale, scale);
        painter.setPen(QPen(Qt::white, 2));
        painter.setBrush(QColor(QStringLiteral("#9d4f16")));
        painter.drawEllipse(QPointF(9, 9), 7, 7);
        painter.end();
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        m_fallback = OsmAnd::SkiaUtilities::createImageFromData(buffer.data());
    }

    sk_sp<SkImage> getIcon(const std::shared_ptr<const OsmAnd::Amenity> &poi,
                           OsmAnd::ZoomLevel zoom, bool large) override
    {
        auto icon = CoreResourcesAmenityIconProvider::getIcon(poi, zoom, large);
        return icon ? icon : m_fallback;
    }

    QString getCaption(const std::shared_ptr<const OsmAnd::Amenity> &poi,
                       OsmAnd::ZoomLevel zoom) const override
    {
        return m_labels && poi ? poi->getName(QString(), false) : QString();
    }

private:
    sk_sp<SkImage> m_fallback;
    bool m_labels;
};

class TransportStopIcons final : public OsmAnd::ITransportRouteIconProvider
{
public:
    explicit TransportStopIcons(qreal scale, bool night)
    {
        QImage image(qRound(16 * scale), qRound(16 * scale), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(scale, scale);
        painter.setPen(QPen(night ? Qt::black : Qt::white, 1));
        painter.setBrush(night ? QColor(69, 130, 186) : QColor(32, 90, 150));
        painter.drawRoundedRect(QRectF(1, 1, 14, 14), 3, 3);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::white);
        painter.drawRoundedRect(QRectF(4, 4, 8, 7), 1, 1);
        painter.drawEllipse(QRectF(4, 11, 2, 2));
        painter.drawEllipse(QRectF(10, 11, 2, 2));
        painter.end();
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        m_icon = OsmAnd::SkiaUtilities::createImageFromData(buffer.data());
    }

    sk_sp<const SkImage> getIcon(const std::shared_ptr<const OsmAnd::TransportRoute> &,
                                 OsmAnd::ZoomLevel, bool) const override
    {
        return m_icon;
    }

private:
    sk_sp<const SkImage> m_icon;
};
}

class MapViewRenderer : public QQuickFramebufferObject::Renderer
{
public:
    explicit MapViewRenderer(MapView *view) : m_request(std::make_shared<FrameRequest>(view)) {}

    ~MapViewRenderer() override
    {
        if (m_renderer && m_renderer->isRenderingInitialized())
            m_renderer->releaseRendering(!QOpenGLContext::currentContext());
    }

    QOpenGLFramebufferObject *createFramebufferObject(const QSize &size) override
    {
        return new QOpenGLFramebufferObject(size, QOpenGLFramebufferObject::CombinedDepthStencil);
    }

    void synchronize(QQuickFramebufferObject *item) override
    {
        auto *view = static_cast<MapView *>(item);
        m_renderedFrames = view->m_renderedFrames;
        m_measureCameraDistances = view->m_measureCameraDistances;
        if (m_cameraDistanceRevision != view->m_cameraDistanceRevision) {
            m_cameraDistanceRevision = view->m_cameraDistanceRevision;
            m_lastCameraDistances.reset();
        }
        m_logicalSize = view->size();
        m_inputs = std::exchange(view->m_inputs, {});
        if (m_rulerRevision != view->m_rulerRevision) {
            m_rulerRevision = view->m_rulerRevision;
            m_rulerPoints.reset();
            m_reportedRuler = {};
        }
        m_initialElevation = view->m_elevation;
        if (m_measurementPaths != view->m_measurementPaths
            || m_measurementPoints != view->m_measurementPoints
            || m_measurementSelection != view->m_measurementSelection) {
            m_measurementPaths = view->m_measurementPaths;
            m_measurementPoints = view->m_measurementPoints;
            m_measurementSelection = view->m_measurementSelection;
            m_measurementPending = true;
        }
        m_orientation = view->m_orientation;
        m_orientationRevision = view->m_orientationRevision;
        if (m_localRasterSources != view->m_localRasterSources) {
            m_stylePending |= m_localRasterSources[MapView::BaseRaster] != view->m_localRasterSources[MapView::BaseRaster];
            m_localRasterSources = view->m_localRasterSources;
            m_rasterPending = true;
        }
        if (m_onlineRasterSources != view->m_onlineRasterSources) {
            m_stylePending |= m_onlineRasterSources[MapView::BaseRaster] != view->m_onlineRasterSources[MapView::BaseRaster];
            m_onlineRasterSources = view->m_onlineRasterSources;
            m_rasterPending = true;
        }
        if (m_mapSource != view->m_mapSource) {
            m_mapSource = view->m_mapSource;
            m_stylePending = true;
        }
        const auto rasterLayers = view->m_rasterLayersEnabled ? view->m_rasterLayers : MapView::RasterLayers{};
        if (!(m_rasterLayers == rasterLayers)) {
            m_stylePending |= m_rasterLayers.underlay != rasterLayers.underlay
                || m_rasterLayers.showPolygons != rasterLayers.showPolygons;
            m_stylePending |= m_rasterLayers.overlay != rasterLayers.overlay && !m_renderer;
            m_rasterLayers = rasterLayers;
            m_rasterPending = true;
        }
        if (m_night != view->m_night) {
            m_night = view->m_night;
            m_stylePending = true;
            m_stopOverlayPending = true;
            m_gridPending |= m_grid.enabled;
        }
        if (!(m_labels == view->m_labels)) {
            m_labels = view->m_labels;
            m_stylePending |= m_mapSource == MapView::OfflineVector;
        }
        const auto &appearance = view->m_appearancePreview ? view->m_previewAppearance : view->m_appearance;
        if (!(m_appearance == appearance)) {
            m_gridPending |= m_grid.enabled && m_appearance.textScale != appearance.textScale;
            m_appearance = appearance;
            m_stylePending = true;
        }
        if (!(m_grid == view->m_grid)) {
            m_gridPending = m_grid.enabled || view->m_grid.enabled;
            m_grid = view->m_grid;
        }
        if (m_externalStyles != view->m_styles.collection()) {
            m_externalStyles = view->m_styles.collection();
            m_styles = m_externalStyles ? m_externalStyles : MapStyles::bundled();
            m_stylePending = true;
        }
        auto effectiveOptions = view->m_renderOptions;
        auto effectiveAttributes = view->m_renderAttributes;
        if (!view->m_showTransport) {
            effectiveOptions.removeAll(transportStopsOption);
            for (const auto &item : view->renderAttributeGroups().value(QStringLiteral("transport")).toList()) {
                const auto id = item.toMap().value(QStringLiteral("id")).toString();
                effectiveOptions.removeAll(id);
                effectiveAttributes.insert(id, QStringLiteral("false"));
            }
        }
        if (m_renderOptions != effectiveOptions) {
            m_stopOverlayPending |= m_renderOptions.contains(transportStopsOption)
                != effectiveOptions.contains(transportStopsOption);
            m_renderOptions = std::move(effectiveOptions);
            m_stylePending = true;
        }
        if (!(m_routeLayers == view->m_routeLayers)) {
            m_routeLayers = view->m_routeLayers;
            m_stylePending |= m_mapSource == MapView::OfflineVector;
            m_tracksPending = true;
        }
        if (m_renderAttributes != effectiveAttributes) {
            m_renderAttributes = std::move(effectiveAttributes);
            m_stylePending |= m_mapSource == MapView::OfflineVector;
            m_tracksPending = true;
        }
        const int contourZoom = view->m_topographyEnabled ? view->m_contourZoom : 0;
        if (m_contourZoom != contourZoom) {
            m_contourZoom = contourZoom;
            m_stylePending = true;
        }
        const auto terrainMode = view->m_topographyEnabled ? view->m_terrainMode : MapView::NoTerrain;
        if (m_terrainFiles != view->m_terrainFiles || m_terrainMode != terrainMode
            || m_terrainOpacity != view->terrainOpacity()
            || m_terrainPaletteFiles != view->m_terrainPaletteFiles
            || m_terrainPaletteRevision != view->m_terrainPaletteRevision
            || m_terrainMinimumZoom != view->terrainMinimumZoom()
            || m_terrainMaximumZoom != view->terrainMaximumZoom()) {
            m_terrainSourcesChanged |= m_terrainFiles != view->m_terrainFiles;
            if (m_terrainMinimumZoom != view->terrainMinimumZoom()
                || m_terrainMaximumZoom != view->terrainMaximumZoom())
                m_terrainProviders.clear();
            if (m_terrainPaletteFiles != view->m_terrainPaletteFiles
                || m_terrainPaletteRevision != view->m_terrainPaletteRevision) {
                m_terrainProviders.remove(m_terrainMode);
                m_terrainProviders.remove(terrainMode);
                m_terrainPaletteFiles = view->m_terrainPaletteFiles;
                m_terrainPaletteRevision = view->m_terrainPaletteRevision;
            }
            m_terrainFiles = view->m_terrainFiles;
            m_terrainMode = terrainMode;
            m_terrainOpacity = view->terrainOpacity();
            m_terrainMinimumZoom = view->terrainMinimumZoom();
            m_terrainMaximumZoom = view->terrainMaximumZoom();
            m_terrainPending = true;
        }
        const auto weather = view->m_weather ? view->m_weather->layer() : WeatherForecast::Layer{};
        if (!(weather == m_weather)) {
            m_weather = weather;
            m_weatherPending = true;
        }
        auto poiCategories = view->m_poiCategories;
        const auto wikipedia = QStringLiteral("osmwiki");
        if (!view->m_wikipediaEnabled)
            poiCategories.removeAll(wikipedia);
        else if (view->m_showWikipedia && !poiCategories.contains(wikipedia))
            poiCategories.append(wikipedia);
        if (m_poiCategories != poiCategories || m_wikipediaLanguages != view->m_wikipediaLanguages
            || m_poiFilterRevision != view->m_poiFilterRevision || m_showPoiLabels != view->m_showPoiLabels) {
            m_poiCategories = std::move(poiCategories);
            m_wikipediaLanguages = view->m_wikipediaLanguages;
            m_poiFilterRevision = view->m_poiFilterRevision;
            m_showPoiLabels = view->m_showPoiLabels;
            m_poiQueries.clear();
            for (const auto &id : view->m_poiFilters) {
                const auto query = view->m_search.poiQuery(id);
                if (query)
                    m_poiQueries.append(*query);
            }
            m_poiPending = true;
        }
        bool snapped = false;
        const auto fix = view->m_location
            ? view->m_routePlanner.displayPosition(view->m_location->fix(), &snapped) : QGeoPositionInfo();
        if (m_locationSnapped != snapped) {
            m_locationSnapped = snapped;
            m_fixPending = true;
        }
        if (m_fix != fix) {
            m_fix = fix;
            m_fixPending = true;
        }
        const auto rawFix = view->m_location ? view->m_location->fix() : QGeoPositionInfo();
        const auto age = rawFix.timestamp().isValid()
            ? rawFix.timestamp().msecsTo(QDateTime::currentDateTimeUtc()) : -1;
        const auto state = view->m_routePlanner.state();
        const bool routing = view->m_routePlanner.guiding() || state == RoutePlanner::Calculating
            || state == RoutePlanner::Ready;
        const bool moving = m_radiusBearing.update(rawFix, routing, snapped, age >= 0 && age <= 120000);
        if (m_radiusOption != view->m_locationRadiusVisibility || m_radiusMoving != moving) {
            m_radiusOption = view->m_locationRadiusVisibility;
            m_radiusMoving = moving;
            m_fixPending = true;
        }
        if (m_routeRevision != view->m_routeRevision) {
            m_routeRevision = view->m_routeRevision;
            m_route = view->m_routePlanner.points();
            const auto *itinerary = view->m_routePlanner.transitItinerary();
            m_transitLegs = view->m_transitLine ? QList<RouteProvider::TransitLeg>{*view->m_transitLine}
                : itinerary ? itinerary->legs : QList<RouteProvider::TransitLeg>();
            m_routePending = true;
        }
        if (m_favoriteLocations != view->m_favoriteLocations) {
            m_favoriteLocations = view->m_favoriteLocations;
            m_favoritesPending = true;
        }
        const auto markers = view->m_markers ? view->m_markers->activeMarkers() : QList<MapMarkers::Marker>();
        if (m_mapMarkerItems != markers) {
            m_mapMarkerItems = markers;
            m_mapMarkersPending = true;
        }
        if (m_notesRevision != view->m_notesRevision) {
            m_notesRevision = view->m_notesRevision;
            m_noteItems = view->m_osmNotes ? view->m_osmNotes->pins() : QList<OsmNotes::Pin>();
            m_notesPending = true;
        }
        if (m_mediaNotesRevision != view->m_mediaNotesRevision) {
            m_mediaNotesRevision = view->m_mediaNotesRevision;
            m_mediaItems = view->m_mediaNotes ? view->m_mediaNotes->pins() : QList<MediaNotes::Pin>();
            m_mediaPending = true;
        }
        if (m_aisRevision != view->m_aisRevision) {
            m_aisRevision = view->m_aisRevision;
            m_aisItems = view->m_aisReceiver && view->m_aisReceiver->enabled()
                ? view->m_aisReceiver->mapTargets() : QList<AisReceiver::MapTarget>();
            m_aisPending = true;
        }
        syncImagery(m_panoramax, view->m_panoramax);
        syncImagery(m_mapillary, view->m_mapillary);
        if (m_downloadedRegionsRevision != view->m_downloadedRegionsRevision) {
            m_downloadedRegionsRevision = view->m_downloadedRegionsRevision;
            m_downloadedRegionItems = view->m_showDownloadedRegions && view->m_mapDownloads
                ? view->m_mapDownloads->downloadedRegions() : QList<MapDownloads::DownloadedRegion>();
            m_downloadedRegionsPending = true;
        }
        m_boundsMinimumZoom = std::numeric_limits<int>::max();
        if (view->m_osmNotes && view->m_osmNotes->nearbyEnabled())
            m_boundsMinimumZoom = OsmNotes::MinimumNearbyZoom;
        for (auto *layer : {view->panoramax(), view->mapillary()}) {
            if (layer && layer->available() && layer->enabled() && layer->showOnMap())
                m_boundsMinimumZoom = std::min(m_boundsMinimumZoom, layer->minimumZoom());
        }
        if (m_tracksRevision != view->m_tracksRevision) {
            m_tracksRevision = view->m_tracksRevision;
            m_tracks = view->m_tracks ? view->m_tracks->visibleSegments() : QList<Tracks::Segment>();
            if (view->m_recorder)
                m_tracks.append(view->m_recorder->visibleSegments());
            m_tracksPending = true;
        }
        if (m_trackWaypointsRevision != view->m_trackWaypointsRevision) {
            m_trackWaypointsRevision = view->m_trackWaypointsRevision;
            m_trackWaypoints = view->m_tracks ? view->m_tracks->visibleWaypointPins()
                                              : QList<Tracks::WaypointPin>();
            if (view->m_recorder && view->m_recorder->shown()) {
                for (const auto &entry : view->m_recorder->waypoints()) {
                    const auto waypoint = entry.toMap();
                    m_trackWaypoints.append({waypoint.value(QStringLiteral("location")).toPointF(), {}, waypoint});
                }
            }
            m_trackWaypointsPending = true;
        }
        if (m_generation != view->m_generation) {
            m_generation = view->m_generation;
            m_lastCameraDistances.reset();
            m_files = view->m_files;
            m_restoreCenter = view->m_restoreCenter;
            m_restoreZoom = view->m_restoreZoom;
            m_initialAzimuth = view->m_requestedAzimuth;
            m_discardPrevious = view->m_discardPrevious;
            m_openPending = true;
            m_reportedAvailability.reset();
        }
    }

    void render() override
    {
        const auto size = framebufferObject()->size();
        if (m_logicalSize.isEmpty())
            return;
        auto *gl = QOpenGLContext::currentContext()->functions();
        gl->glDisable(GL_SCISSOR_TEST);
        gl->glDepthMask(GL_TRUE);
        gl->glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        const qreal scale = size.width() / m_logicalSize.width();
        m_gridPending |= m_grid.enabled && m_scale != scale;
        m_scale = scale;
        if (m_openPending) {
            m_openPending = false;
            m_autoZoomTarget.reset();
            openMaps(size);
        }

        if (m_stylePending && (m_mapObjects || hasRasterLayer())) {
            if (initializeMap(size)) {
                m_stylePending = false;
                applyStyle();
            } else {
                report(m_mapName, MapView::tr("Could not load the OsmAnd map style or renderer."));
            }
        } else if (m_stylePending) {
            m_stylePending = false;
            if (m_renderer) {
                m_renderer->resetMapLayerProvider(-1);
                m_renderer->resetMapLayerProvider(0);
                m_renderer->resetMapLayerProvider(1);
                m_renderer->resetMapLayerProvider(terrainLayer);
                m_renderer->resetMapLayerProvider(lowWeatherLayer);
                m_renderer->resetMapLayerProvider(highWeatherLayer);
                clearWeatherContours();
                m_weatherPending = true;
            }
            m_onlineTiles.reset();
        }
        if (std::exchange(m_rasterPending, false) && m_renderer)
            updateRasterLayers();
        bool available = m_renderer && (hasRasterLayer() || m_mapObjects);
        if (available) {
            if (std::exchange(m_terrainPending, false))
                updateTerrainLayer();
            if (std::exchange(m_weatherPending, false))
                updateWeatherLayers();
            m_renderer->setWindowSize({size.width(), size.height()});
            m_renderer->setViewport({0, 0, size.height(), size.width()});
            if (!m_renderer->isRenderingInitialized() && !m_renderer->initializeRendering()) {
                available = false;
                report(m_mapName, MapView::tr("Could not initialize the OpenGL map renderer."));
            }
        }

        if (m_reportedAvailability != available) {
            m_reportedAvailability = available;
            const auto request = m_request;
            QMetaObject::invokeMethod(qApp, [request, available, generation = m_generation] {
                if (request->view && request->view->m_generation == generation)
                    request->view->reportMapAvailability(available);
            }, Qt::QueuedConnection);
        }

        if (available) {
            if (std::exchange(m_gridPending, false))
                updateCoordinateGrid();
            if (std::exchange(m_poiPending, false))
                updatePoiOverlay();
            if (std::exchange(m_stopOverlayPending, false))
                updateStopOverlay();
            const auto routeZoom = qRound(m_renderer->getZoom());
            if (std::exchange(m_routePending, false)
                || (routeZoom != m_routeZoom && (!m_route.isEmpty() || !m_transitLegs.isEmpty())))
                updateRoute(routeZoom);
            if (std::exchange(m_favoritesPending, false))
                updateFavorites();
            if (std::exchange(m_measurementPending, false))
                updateMeasurement();
            if (std::exchange(m_mapMarkersPending, false))
                updateMapMarkers();
            if (std::exchange(m_notesPending, false))
                updateNotePins();
            if (std::exchange(m_fixPending, false))
                updateLocation();
            for (const auto &input : std::as_const(m_inputs))
                handleInput(input);
            advanceAutoZoom();
            const auto trackZoom = qRound(m_renderer->getZoom());
            updateImagery(m_panoramax, trackZoom);
            updateImagery(m_mapillary, trackZoom);
            if (m_mapSource == MapView::OfflineVector && m_mapObjects
                && m_basemapLabels != (m_renderer->getZoomLevel() < MapLabelPreferences::DetailedMapZoom)) {
                m_stylePending = true;
                update();
            }
            const bool showMedia = trackZoom >= MediaNotes::MinimumZoom;
            if (std::exchange(m_mediaPending, false) || (showMedia != bool(m_mediaPins) && !m_mediaItems.isEmpty()))
                updateMediaPins(showMedia);
            if (std::exchange(m_tracksPending, false) || (trackZoom != m_trackZoom && !m_tracks.isEmpty()))
                updateTracks(trackZoom);
            const bool showWaypoints = trackZoom >= trackWaypointMinimumZoom && !m_trackWaypoints.isEmpty();
            if (std::exchange(m_trackWaypointsPending, false) || showWaypoints != bool(m_waypointPins))
                updateWaypointPins(showWaypoints);
            const bool showAis = trackZoom >= aisMinimumZoom && !m_aisItems.isEmpty();
            if (std::exchange(m_aisPending, false) || showAis != bool(m_aisPins)
                || (showAis && (m_aisCenter != m_center || m_aisZoom != m_renderer->getZoom()
                                || m_aisAzimuth != m_renderer->getAzimuth())))
                updateAisPins(showAis);
            if (std::exchange(m_downloadedRegionsPending, false))
                updateDownloadedRegions();
            m_renderer->update();
            if (m_renderer->prepareFrame()) {
                if (m_renderer->renderFrame() && m_renderedFrames)
                    m_renderedFrames->fetch_add(1, std::memory_order_relaxed);
                publishViewport();
                if (m_measureCameraDistances)
                    publishCameraDistances();
                publishRuler();
            }
        } else {
            gl->glClearColor(0.90f, 0.92f, 0.91f, 1.0f);
            gl->glClear(GL_COLOR_BUFFER_BIT);
        }
        m_inputs.clear();
        QQuickOpenGLUtils::resetOpenGLState();
    }

private:
    void publishRuler()
    {
        MapView::RulerDisplay display;
        if (m_rulerPoints && (m_rulerFromTwoFingers || m_fix.coordinate().isValid())) {
            auto [start, end] = *m_rulerPoints;
            if (!m_rulerFromTwoFingers) {
                const auto fix = m_fix.coordinate();
                start = OsmAnd::Utilities::convertLatLonTo31(
                    {std::clamp(fix.latitude(), -85.05112878, 85.05112878), fix.longitude()});
            }
            OsmAnd::PointI startPixel, endPixel;
            if (m_renderer->obtainElevatedPointFromPosition(start, startPixel)
                && m_renderer->obtainElevatedPointFromPosition(end, endPixel)) {
                const auto a = OsmAnd::Utilities::convert31ToLatLon(start);
                const auto b = OsmAnd::Utilities::convert31ToLatLon(end);
                display = {{startPixel.x / m_scale, startPixel.y / m_scale},
                           {endPixel.x / m_scale, endPixel.y / m_scale},
                           QGeoCoordinate(a.latitude, a.longitude).distanceTo(
                               QGeoCoordinate(b.latitude, b.longitude)), m_night};
            }
        }
        if (display == m_reportedRuler)
            return;
        m_reportedRuler = display;
        const auto request = m_request;
        QMetaObject::invokeMethod(qApp, [request, display, revision = m_rulerRevision, generation = m_generation] {
            if (request->view && request->view->m_generation == generation
                && request->view->m_rulerRevision == revision)
                request->view->reportRuler(display);
        }, Qt::QueuedConnection);
    }

    void updateMeasurement()
    {
        if (m_measurementLines) {
            m_renderer->removeSymbolsProvider(m_measurementLines);
            m_measurementLines.reset();
        }
        if (m_measurementPins) {
            m_renderer->removeSymbolsProvider(m_measurementPins);
            m_measurementPins.reset();
        }
        if (m_measurementPoints.isEmpty())
            return;

        constexpr auto measureColor = 0xffdc6532;
        m_measurementLines = std::make_shared<OsmAnd::VectorLinesCollection>();
        m_measurementPins = std::make_shared<OsmAnd::MapMarkersCollection>();
        const auto pin = placePin(m_scale, QColor::fromRgba(measureColor));
        const auto selectedPin = placePin(m_scale, QColor::fromRgba(0xff9b350d));
        int lineId = 0;
        for (const auto &path : m_measurementPaths) {
            if (path.size() >= 2)
                addLine(m_measurementLines, path, measureColor, lineId++, 4, -75000);
        }
        for (int index = 0; index < m_measurementPoints.size(); ++index) {
            const auto &point = m_measurementPoints.at(index);
            OsmAnd::MapMarkerBuilder()
                .setMarkerId(index)
                .setBaseOrder(-195000)
                .setPosition(OsmAnd::Utilities::convertLatLonTo31(
                    {std::clamp(point.y(), -85.05112878, 85.05112878), point.x()}))
                .setPinIcon(index == m_measurementSelection ? selectedPin : pin)
                .setPinIconVerticalAlignment(OsmAnd::MapMarker::Bottom)
                .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
                .buildAndAddToCollection(m_measurementPins);
        }
        m_renderer->addSymbolsProvider(m_measurementLines);
        m_renderer->addSymbolsProvider(m_measurementPins);
    }

    void updateMapMarkers()
    {
        if (m_mapMarkers) {
            m_renderer->removeSymbolsProvider(m_mapMarkers);
            m_mapMarkers.reset();
        }
        if (m_mapMarkerItems.isEmpty())
            return;

        m_mapMarkers = std::make_shared<OsmAnd::MapMarkersCollection>();
        QHash<int, sk_sp<const SkImage>> icons;
        int markerId = 0;
        for (const auto &marker : std::as_const(m_mapMarkerItems)) {
            auto icon = icons.constFind(marker.color);
            if (icon == icons.cend())
                icon = icons.insert(marker.color, placePin(m_scale, MapMarkers::color(marker.color)).sp);
            const auto symbol = OsmAnd::MapMarkerBuilder()
                .setMarkerId(markerId)
                .setPosition(OsmAnd::Utilities::convertLatLonTo31(
                    {std::clamp(marker.location.y(), -85.05112878, 85.05112878), marker.location.x()}))
                .setBaseOrder(-190000 + markerId++)
                .setPinIcon(OsmAnd::SingleSkImage(*icon))
                .setPinIconVerticalAlignment(OsmAnd::MapMarker::Bottom)
                .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
                .buildAndAddToCollection(m_mapMarkers);
            symbol->setUpdateAfterCreated(true);
        }
        m_renderer->addSymbolsProvider(m_mapMarkers, true);
    }

    void updatePoiOverlay()
    {
        if (m_poiSymbols) {
            m_renderer->removeSymbolsProvider(m_poiSymbols);
            m_poiSymbols.reset();
        }
        if (!m_collection || (m_poiCategories.isEmpty() && m_poiQueries.isEmpty()))
            return;

        QHash<QString, QStringList> categories;
        for (const auto &category : m_poiCategories)
            categories.insert(category, {});
        for (const auto &query : m_poiQueries) {
            for (auto it = query.categories.cbegin(); it != query.categories.cend(); ++it)
                categories.insert(it.key(), {});
        }
        const auto icons = std::make_shared<PoiIcons>(m_scale, m_showPoiLabels);
        const auto wikipedia = QStringLiteral("osmwiki");
        OsmAnd::ObfPoiSectionReader::VisitorFunction filter;
        {
            filter = [selected = m_poiCategories, languages = m_wikipediaLanguages,
                      queries = m_poiQueries, wikipedia](const auto &amenity) {
                for (const auto &category : amenity->getDecodedCategories()) {
                    if (category.category != wikipedia && selected.contains(category.category))
                        return true;
                }
                if (selected.contains(wikipedia) && WikiArticle::matchesOverlayLanguages(*amenity, languages))
                    return true;
                for (const auto &query : queries) {
                    if (query.matches(*amenity))
                        return true;
                }
                return false;
            };
        }
        m_poiSymbols = std::make_shared<OsmAnd::AmenitySymbolsProvider>(
            m_collection, m_scale, qRound(baseTileSize * m_scale), &categories, filter, icons, -10000);
        m_renderer->addSymbolsProvider(m_poiSymbols);
    }

    void updateStopOverlay()
    {
        if (m_stopOverlay) {
            m_renderer->removeSymbolsProvider(m_stopOverlay);
            m_stopOverlay.reset();
        }
        if (!m_collection || !m_renderOptions.contains(transportStopsOption))
            return;
        m_stopOverlay = std::make_shared<OsmAnd::TransportStopSymbolsProvider>(
            m_collection, -105000, nullptr, std::make_shared<TransportStopIcons>(m_scale, m_night));
        m_renderer->addSymbolsProvider(m_stopOverlay);
    }

    void updateNotePins()
    {
        if (m_notePins) {
            m_renderer->removeSymbolsProvider(m_notePins);
            m_notePins.reset();
        }
        if (m_noteItems.isEmpty())
            return;

        m_notePins = std::make_shared<OsmAnd::MapMarkersCollection>();
        QHash<int, sk_sp<const SkImage>> icons;
        int markerId = 0;
        for (const auto &note : std::as_const(m_noteItems)) {
            const int type = note.draft ? 2 : note.closed ? 1 : 0;
            auto icon = icons.constFind(type);
            if (icon == icons.cend())
                icon = icons.insert(type, notePin(m_scale, note.closed, note.draft).sp);
            OsmAnd::MapMarkerBuilder()
                .setMarkerId(markerId++)
                .setPosition(OsmAnd::Utilities::convertLatLonTo31({note.location.y(), note.location.x()}))
                .setBaseOrder(note.draft ? -192001 : -192000)
                .setPinIcon(OsmAnd::SingleSkImage(*icon))
                .setPinIconVerticalAlignment(OsmAnd::MapMarker::CenterVertical)
                .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
                .buildAndAddToCollection(m_notePins);
        }
        m_renderer->addSymbolsProvider(m_notePins, true);
    }

    void updateMediaPins(bool visible)
    {
        if (m_mediaPins) {
            m_renderer->removeSymbolsProvider(m_mediaPins);
            m_mediaPins.reset();
        }
        if (!visible || m_mediaItems.isEmpty())
            return;

        m_mediaPins = std::make_shared<OsmAnd::MapMarkersCollection>();
        const auto icon = placePin(m_scale, QColor(QStringLiteral("#6643a5")));
        int markerId = 0;
        for (const auto &note : std::as_const(m_mediaItems)) {
            OsmAnd::MapMarkerBuilder()
                .setMarkerId(markerId++)
                .setPosition(OsmAnd::Utilities::convertLatLonTo31({note.location.y(), note.location.x()}))
                .setBaseOrder(-191000)
                .setPinIcon(icon)
                .setPinIconVerticalAlignment(OsmAnd::MapMarker::CenterVertical)
                .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
                .buildAndAddToCollection(m_mediaPins);
        }
        m_renderer->addSymbolsProvider(m_mediaPins, true);
    }

    template <typename Pin>
    const Pin *nearestPin(const OsmAnd::PointI &point, const QList<Pin> &items)
    {
        const Pin *closest = nullptr;
        auto nearestDistance = std::pow(18 * m_scale, 2);
        for (const auto &note : items) {
            OsmAnd::PointI pixel;
            if (!m_renderer->obtainScreenPointFromPosition(
                    OsmAnd::Utilities::convertLatLonTo31(pinLocation(note)), pixel, true))
                continue;
            const auto delta = pixel - point;
            const double distance = double(delta.x) * delta.x + double(delta.y) * delta.y;
            if (distance < nearestDistance) {
                nearestDistance = distance;
                closest = &note;
            }
        }
        return closest;
    }

    void updateDownloadedRegions()
    {
        if (m_downloadedRegionPolygons) {
            m_renderer->removeSymbolsProvider(m_downloadedRegionPolygons);
            m_downloadedRegionPolygons.reset();
        }
        if (m_downloadedRegionItems.isEmpty())
            return;

        m_downloadedRegionPolygons = std::make_shared<OsmAnd::PolygonsCollection>(
            OsmAnd::ZoomLevel4, OsmAnd::ZoomLevel7);
        int polygonId = 0;
        for (const auto &region : std::as_const(m_downloadedRegionItems)) {
            using Region = MapDownloads::DownloadedRegion;
            const auto color = OsmAnd::FColorARGB(
                region.state == Region::Installed ? 0x403aa652u
                : region.state == Region::UpdateAvailable ? 0x40d99427u : 0x4071869bu);
            for (const auto &boundary : region.boundaries) {
                QVector<OsmAnd::PointI> points;
                points.reserve(boundary.size());
                for (const auto &point : boundary)
                    points.append(OsmAnd::PointI(point.x(), point.y()));
                if (points.size() < 3)
                    continue;
                OsmAnd::PolygonBuilder()
                    .setPolygonId(polygonId++)
                    .setBaseOrder(-10000)
                    .setPoints(points)
                    .setFillColor(color)
                    .buildAndAddToCollection(m_downloadedRegionPolygons);
            }
        }
        m_renderer->addSymbolsProvider(m_downloadedRegionPolygons, true);
    }

    void updateWaypointPins(bool visible)
    {
        if (m_waypointPins) {
            m_renderer->removeSymbolsProvider(m_waypointPins);
            m_waypointPins.reset();
        }
        if (!visible)
            return;

        m_waypointPins = std::make_shared<OsmAnd::MapMarkersCollection>();
        int markerId = 0;
        for (const auto &pin : std::as_const(m_trackWaypoints)) {
            const auto color = QColor(pin.waypoint.value(QStringLiteral("effective_color"),
                                                          pin.waypoint.value(QStringLiteral("color"))).toString());
            const auto icon = favoritePin(m_scale, color.isValid() ? color : QColor(QStringLiteral("#d00d0d")),
                                          pin.waypoint.value(QStringLiteral("effective_background"),
                                                             pin.waypoint.value(QStringLiteral("background"))).toString(),
                                          pin.waypoint.value(QStringLiteral("effective_icon"),
                                                             pin.waypoint.value(QStringLiteral("icon"))).toString());
            OsmAnd::MapMarkerBuilder()
                .setMarkerId(markerId++)
                .setPosition(OsmAnd::Utilities::convertLatLonTo31(pinLocation(pin)))
                .setBaseOrder(-190000)
                .setPinIcon(icon)
                .setPinIconVerticalAlignment(OsmAnd::MapMarker::CenterVertical)
                .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
                .buildAndAddToCollection(m_waypointPins);
        }
        m_renderer->addSymbolsProvider(m_waypointPins, true);
    }

    void updateAisPins(bool visible)
    {
        if (m_aisPins) {
            m_renderer->removeSymbolsProvider(m_aisPins);
            m_aisPins.reset();
        }
        m_aisRendered.clear();
        m_aisCenter = m_center;
        m_aisZoom = m_renderer->getZoom();
        m_aisAzimuth = m_renderer->getAzimuth();
        if (!visible)
            return;
        m_aisPins = std::make_shared<OsmAnd::MapMarkersCollection>();
        const auto icon = aisPin(m_scale);
        const QSize size = framebufferObject()->size();
        QList<QPoint> occupied;
        int projected = 0;
        for (const auto &target : std::as_const(m_aisItems)) {
            if (++projected > aisProjectionLimit || m_aisRendered.size() >= aisMarkerLimit)
                break;
            OsmAnd::PointI pixel;
            if (!m_renderer->obtainScreenPointFromPosition(
                    OsmAnd::Utilities::convertLatLonTo31(pinLocation(target)), pixel)
                || pixel.x < 0 || pixel.y < 0 || pixel.x >= size.width() || pixel.y >= size.height())
                continue;
            const int separation = qRound(36 * m_scale);
            if (std::any_of(occupied.cbegin(), occupied.cend(), [pixel, separation](const QPoint &p) {
                    return std::abs(p.x() - pixel.x) < separation && std::abs(p.y() - pixel.y) < separation;
                }))
                continue;
            occupied.append(QPoint(pixel.x, pixel.y));
            OsmAnd::MapMarkerBuilder()
                .setMarkerId(m_aisRendered.size())
                .setPosition(OsmAnd::Utilities::convertLatLonTo31(pinLocation(target)))
                .setBaseOrder(-190000)
                .setPinIcon(icon)
                .setPinIconVerticalAlignment(OsmAnd::MapMarker::CenterVertical)
                .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
                .buildAndAddToCollection(m_aisPins);
            m_aisRendered.append(target);
        }
        m_renderer->addSymbolsProvider(m_aisPins, true);
    }

    template <typename Pin>
    static OsmAnd::LatLon pinLocation(const Pin &pin)
    {
        return {pin.location.y(), pin.location.x()};
    }

    static OsmAnd::LatLon pinLocation(const StreetImagery::Picture &picture)
    {
        return {picture.coordinate.latitude(), picture.coordinate.longitude()};
    }

    void pickMapSymbol(const OsmAnd::PointI &point)
    {
        if (m_aisPins) {
            if (const auto *target = nearestPin(point, m_aisRendered)) {
                const auto request = m_request;
                QMetaObject::invokeMethod(qApp, [request, target = *target, generation = m_generation,
                                                revision = m_aisRevision] {
                    if (const auto view = request->view; view && view->m_generation == generation
                        && view->m_aisRevision == revision)
                        emit view->aisTargetSelected(target.location, target.details);
                }, Qt::QueuedConnection);
                return;
            }
        }
        const auto *osmNote = nearestPin(point, m_noteItems);
        const auto *mediaNote = !osmNote && qRound(m_renderer->getZoom()) >= MediaNotes::MinimumZoom
            ? nearestPin(point, m_mediaItems) : nullptr;
        if (osmNote || mediaNote) {
            const auto request = m_request;
            QMetaObject::invokeMethod(qApp, [request, id = osmNote ? osmNote->id : mediaNote->id,
                                            media = mediaNote != nullptr, generation = m_generation] {
                if (!request->view || request->view->m_generation != generation)
                    return;
                if (media)
                    emit request->view->mediaNoteSelected(id);
                else
                    emit request->view->osmNoteSelected(id);
            }, Qt::QueuedConnection);
            return;
        }
        if (qRound(m_renderer->getZoom()) >= trackWaypointMinimumZoom) {
            if (const auto *pin = nearestPin(point, m_trackWaypoints)) {
                const auto request = m_request;
                QMetaObject::invokeMethod(qApp, [request, pin = *pin, generation = m_generation,
                                                revision = m_trackWaypointsRevision] {
                    if (const auto view = request->view; view && view->m_generation == generation
                        && view->m_trackWaypointsRevision == revision)
                        emit view->trackWaypointSelected(pin.fileName, pin.waypoint);
                }, Qt::QueuedConnection);
                return;
            }
        }
        if (pickPicture(point, m_panoramax, &MapView::panoramaxPictureSelected)
            || pickPicture(point, m_mapillary, &MapView::mapillaryPictureSelected))
            return;
        if (!m_poiSymbols && !m_stopOverlay)
            return;

        // POIMapLayer uses a touch radius that increases with zoom.
        const auto zoom = m_renderer->getZoom();
        const int radius = qRound((zoom <= 15 ? 10 : zoom <= 16 ? 14 : zoom <= 17 ? 16 : 18) * m_scale);
        const OsmAnd::AreaI area(point.y - radius, point.x - radius, point.y + radius, point.x + radius);
        std::shared_ptr<const OsmAnd::Amenity> closest;
        std::shared_ptr<const OsmAnd::TransportStop> closestStop;
        auto nearestDistance = double(radius) * radius;
        for (const auto &hit : m_renderer->getSymbolsIn(area)) {
            const auto symbols = hit.mapSymbol->group.lock();
            const auto stop = std::dynamic_pointer_cast<const OsmAnd::TransportStopSymbolsProvider::TransportStopSymbolsGroup>(symbols);
            if (stop && m_stopOverlay) {
                if (stop->transportStop->isMissingStop() || stop->transportStop->isDeleted())
                    continue;
                OsmAnd::PointI pixel;
                if (!m_renderer->obtainScreenPointFromPosition(
                        OsmAnd::Utilities::convertLatLonTo31(stop->transportStop->location), pixel))
                    continue;
                const auto delta = pixel - point;
                const double distance = double(delta.x) * delta.x + double(delta.y) * delta.y;
                if (distance <= nearestDistance) {
                    nearestDistance = distance;
                    closestStop = stop->transportStop;
                    closest.reset();
                }
                continue;
            }
            const auto group = std::dynamic_pointer_cast<const OsmAnd::AmenitySymbolsProvider::AmenitySymbolsGroup>(symbols);
            if (!group)
                continue;
            const auto &poi = group->amenity;
            const auto categories = poi->getDecodedCategories();
            if (std::none_of(categories.cbegin(), categories.cend(), [this](const auto &category) {
                    return m_poiCategories.contains(category.category);
                }) && std::none_of(m_poiQueries.cbegin(), m_poiQueries.cend(),
                    [&poi](const auto &query) { return query.matches(*poi); }))
                continue;

            OsmAnd::PointI pixel;
            if (!m_renderer->obtainScreenPointFromPosition(poi->position31, pixel))
                continue;
            const auto delta = pixel - point;
            const double distance = double(delta.x) * delta.x + double(delta.y) * delta.y;
            if (distance < nearestDistance || (!closestStop && distance == nearestDistance)) {
                nearestDistance = distance;
                closest = poi;
                closestStop.reset();
            }
        }
        if (closestStop) {
            const auto location = closestStop->location;
            const auto name = closestStop->getName(QLocale().name().section(QLatin1Char('_'), 0, 0), false);
            const auto id = QString::number(closestStop->id.id);
            const auto request = m_request;
            QMetaObject::invokeMethod(qApp, [request, location, name, id, generation = m_generation] {
                if (request->view && request->view->m_generation == generation)
                    emit request->view->transitStopSelected({location.longitude, location.latitude}, name, id);
            }, Qt::QueuedConnection);
            return;
        }
        if (!closest)
            return;

        const auto location = OsmAnd::Utilities::convert31ToLatLon(closest->position31);
        auto name = closest->getName(QLocale().name().section(QLatin1Char('_'), 0, 0), false);
        const auto categories = closest->getDecodedCategories();
        auto category = categories.first().subcategory;
        const bool wikipedia = std::any_of(categories.cbegin(), categories.cend(), [](const auto &value) {
            return value.category == QLatin1String("osmwiki");
        }) || !closest->getDecodedValue(QStringLiteral("wikipedia")).isEmpty();
        category.replace(QLatin1Char('_'), QLatin1Char(' '));
        if (name.isEmpty() && !category.isEmpty()) {
            name = category;
            name[0] = name.at(0).toUpper();
            category.clear();
        }
        showPlaceMarker(closest->position31);
        const auto request = m_request;
        const auto osmPoi = OsmPoiEdits::details(*closest);
        QMetaObject::invokeMethod(qApp, [request, location, name, category, wikipedia, osmPoi, generation = m_generation] {
            if (request->view && request->view->m_generation == generation)
                emit request->view->poiSelected({location.longitude, location.latitude}, name, category, wikipedia, osmPoi);
        }, Qt::QueuedConnection);
    }

    void updateLocation()
    {
        if (!m_fix.isValid()) {
            m_radiusBearing.reset();
            m_renderer->setMyLocationRadiusInMeters(0);
            if (m_locationMarkers) {
                m_renderer->removeSymbolsProvider(m_locationMarkers);
                m_locationMarkers.reset();
                m_locationMarker.reset();
            }
            return;
        }

        const auto coordinate = m_fix.coordinate();
        const auto point = OsmAnd::Utilities::convertLatLonTo31(
            {std::clamp(coordinate.latitude(), -85.05112878, 85.05112878), coordinate.longitude()});
        if (!m_locationMarkers) {
            m_locationMarkers = std::make_shared<OsmAnd::MapMarkersCollection>();
            m_locationMarker = OsmAnd::MapMarkerBuilder()
                .setPosition(point)
                .setBaseOrder(-200000)
                .setPinIcon(locationDot(m_scale))
                .setPinIconVerticalAlignment(OsmAnd::MapMarker::CenterVertical)
                .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
                .setIsAccuracyCircleSupported(true)
                .setAccuracyCircleBaseColor({0.15f, 0.47f, 0.90f})
                .buildAndAddToCollection(m_locationMarkers);
            m_renderer->addSymbolsProvider(m_locationMarkers);
        }
        m_locationMarker->setPosition(point);
        const auto accuracy = m_fix.attribute(QGeoPositionInfo::HorizontalAccuracy);
        const bool hasAccuracy = LocationRadius::visible(m_radiusOption, m_radiusMoving, m_locationSnapped, accuracy);
        m_renderer->setMyLocation31(point);
        m_renderer->setMyLocationColor(OsmAnd::FColorARGB(0.2f, 0.15f, 0.47f, 0.90f));
        m_renderer->setMyLocationRadiusInMeters(hasAccuracy ? accuracy : 0);
        m_locationMarker->setIsAccuracyCircleVisible(hasAccuracy);
        if (hasAccuracy)
            m_locationMarker->setAccuracyCircleRadius(accuracy);
    }

    void updateFavorites()
    {
        if (m_favoritePins) {
            m_renderer->removeSymbolsProvider(m_favoritePins);
            m_favoritePins.reset();
        }
        if (!m_favoriteLocations || m_favoriteLocations->getFavoriteLocationsCount() == 0)
            return;

        m_favoritePins = std::make_shared<OsmAnd::MapMarkersCollection>();
        std::map<std::tuple<quint32, QString, QString>, sk_sp<const SkImage>> icons;
        int id = 0;
        for (const auto &favorite : m_favoriteLocations->getFavoriteLocations()) {
            if (favorite->isHidden())
                continue;
            const auto color = favorite->getColor().argb;
            const auto shape = favorite->getBackground();
            const auto icon = favorite->getIcon();
            auto [cached, inserted] = icons.try_emplace({color, shape, icon});
            if (inserted)
                cached->second = favoritePin(m_scale, QColor::fromRgba(color), shape, icon);
            const auto &image = cached->second;
            if (image)
                OsmAnd::MapMarkerBuilder()
                    .setMarkerId(id++)
                    .setBaseOrder(0)
                    .setPosition(favorite->getPosition31())
                    .setPinIcon(OsmAnd::SingleSkImage(image))
                    .setPinIconVerticalAlignment(OsmAnd::MapMarker::CenterVertical)
                    .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
                    .buildAndAddToCollection(m_favoritePins);
        }
        m_renderer->addSymbolsProvider(m_favoritePins);
    }

    void addLine(const std::shared_ptr<OsmAnd::VectorLinesCollection> &collection,
                 const QList<QPointF> &path, quint32 fill, quint32 outline, double width, int order,
                 bool dashed = false, const QList<quint32> &colors = {}, bool arrows = false,
                 const Tracks::Segment *track = nullptr, bool solidColors = false)
    {
        QList<OsmAnd::PointI> points;
        points.reserve(path.size());
        for (const auto &location : path)
            points.append(OsmAnd::Utilities::convertLatLonTo31({location.y(), location.x()}));
        // Android's GeometryWayDrawer scales its stroke by two for the core renderer.
        const auto lineScale = 2 * m_scale;
        OsmAnd::VectorLineBuilder builder;
        builder
            .setPoints(points)
            .setLineId(order)
            .setBaseOrder(order)
            .setLineWidth(width * lineScale)
            .setOutlineWidth(outline ? lineScale : 0)
            .setFillColor(OsmAnd::FColorARGB(fill))
            .setOutlineColor(OsmAnd::FColorARGB(outline));
        if (dashed || (track && track->lineStyle == QStringLiteral("dashed")))
            builder.setLineDash({4 * lineScale, 4 * lineScale});
        else if (track && track->lineStyle == QStringLiteral("dotted"))
            builder.setLineDash({lineScale, 3 * lineScale});
        if (arrows) {
            const int size = qMax(1, qRound(16 * m_scale));
            QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QPainter painter(&image);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QPen(Qt::white, qMax(1.0, 2.0 * m_scale), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPolyline(QPolygonF{QPointF(size * .25, size * .7), QPointF(size * .5, size * .35),
                                           QPointF(size * .75, size * .7)});
            painter.end();
            builder.setPathIcon(symbolImage(image)).setPathIconStep(48 * m_scale).setShouldShowArrows(true);
        }
        if (colors.size() == points.size()) {
            QList<OsmAnd::FColorARGB> mapping;
            for (const auto color : colors)
                mapping.append(OsmAnd::FColorARGB(color));
            builder.setColorizationMapping(mapping).setColorizationScheme(solidColors ? 2 : 1);
        }
        if (track && !track->visualization.isEmpty()) {
            QList<float> heights;
            const auto values = track->visualization == QStringLiteral("speed") ? track->speeds
                : track->visualization == QStringLiteral("altitude") ? track->elevations
                : track->sensorValues.value(track->visualization);
            for (int i = 0; i < points.size(); ++i) {
                double height = track->visualization == QStringLiteral("fixed_height") ? track->fixedHeight
                    : i < values.size() && std::isfinite(values.at(i)) ? values.at(i) : 0;
                if (track->visualization == QStringLiteral("speed"))
                    height *= 10;
                heights.append(float(height));
            }
            const QColor color = QColor::fromRgba(fill);
            const float alpha = color.alphaF();
            const auto wall = track->wallColor;
            if (track->wallColors.size() == points.size()) {
                QList<OsmAnd::FColorARGB> mapping;
                for (const auto color : track->wallColors)
                    mapping.append(OsmAnd::FColorARGB(color));
                builder.setOutlineColorizationMapping(mapping).setColorizationScheme(solidColors ? 2 : 1);
            } else if ((wall == QStringLiteral("upward_gradient") || wall == QStringLiteral("downward_gradient"))
                       && colors.size() == points.size()) {
                QList<OsmAnd::FColorARGB> mapping;
                for (const auto value : colors)
                    mapping.append(OsmAnd::FColorARGB(value));
                builder.setOutlineColorizationMapping(mapping);
            }
            const float nearAlpha = wall == QStringLiteral("none") || wall == QStringLiteral("upward_gradient") ? 0 : alpha;
            const float farAlpha = wall == QStringLiteral("none") || wall == QStringLiteral("downward_gradient") ? 0 : alpha;
            const bool mappedWall = track->wallColors.size() == points.size()
                || ((wall == QStringLiteral("upward_gradient") || wall == QStringLiteral("downward_gradient"))
                    && colors.size() == points.size());
            builder.setHeights(heights)
                .setElevationScaleFactor(track->exaggeration)
                .setElevatedLineVisibility(track->linePosition != QStringLiteral("bottom"))
                .setSurfaceLineVisibility(track->linePosition != QStringLiteral("top"))
                .setOutlineWidth(width * lineScale / 2)
                .setNearOutlineColor(OsmAnd::FColorARGB(nearAlpha, mappedWall ? 1 : color.redF(), mappedWall ? 1 : color.greenF(), mappedWall ? 1 : color.blueF()))
                .setFarOutlineColor(OsmAnd::FColorARGB(farAlpha, mappedWall ? 1 : color.redF(), mappedWall ? 1 : color.greenF(), mappedWall ? 1 : color.blueF()));
        }
        builder.buildAndAddToCollection(collection);
    }

    struct ImageryOverlay
    {
        const int sequenceZoom;
        const int pictureZoom;
        const quint32 color;
        StreetImagery::Tile features;
        std::shared_ptr<OsmAnd::VectorLinesCollection> lines;
        std::shared_ptr<OsmAnd::MapMarkersCollection> pins;
        quint64 revision = 0;
        int zoom = 0;
        bool pending = false;
    };

    static void syncImagery(ImageryOverlay &overlay, const MapView::ImageryInput &input)
    {
        if (overlay.revision == input.revision)
            return;
        overlay.revision = input.revision;
        overlay.features = input.layer ? input.layer->features() : StreetImagery::Tile{};
        overlay.pending = true;
    }

    bool pickPicture(const OsmAnd::PointI &point, const ImageryOverlay &overlay,
                     void (MapView::*selected)(const QString &))
    {
        const auto *picture = overlay.pins ? nearestPin(point, overlay.features.pictures) : nullptr;
        if (!picture)
            return false;
        const auto request = m_request;
        QMetaObject::invokeMethod(qApp, [request, id = picture->id, selected, generation = m_generation] {
            if (request->view && request->view->m_generation == generation)
                emit (request->view.data()->*selected)(id);
        }, Qt::QueuedConnection);
        return true;
    }

    void updateImagery(ImageryOverlay &overlay, int zoom)
    {
        const bool sameSourceZoom = (zoom >= overlay.sequenceZoom) == (overlay.zoom >= overlay.sequenceZoom)
            && (zoom >= overlay.pictureZoom) == (overlay.zoom >= overlay.pictureZoom);
        overlay.zoom = zoom;
        if (sameSourceZoom && !overlay.pending)
            return;
        overlay.pending = false;
        if (overlay.lines) {
            m_renderer->removeSymbolsProvider(overlay.lines);
            overlay.lines.reset();
        }
        if (overlay.pins) {
            m_renderer->removeSymbolsProvider(overlay.pins);
            overlay.pins.reset();
        }
        if (zoom < overlay.sequenceZoom)
            return;

        if (!overlay.features.sequences.isEmpty()) {
            overlay.lines = std::make_shared<OsmAnd::VectorLinesCollection>();
            int order = -85000;
            for (const auto &sequence : overlay.features.sequences) {
                QList<QPointF> path;
                path.reserve(sequence.path.size());
                for (const auto &coordinate : sequence.path)
                    path.append({coordinate.longitude(), coordinate.latitude()});
                addLine(overlay.lines, path, overlay.color, 0, 3, order++);
            }
            m_renderer->addSymbolsProvider(overlay.lines);
        }
        if (zoom < overlay.pictureZoom || overlay.features.pictures.isEmpty())
            return;
        overlay.pins = std::make_shared<OsmAnd::MapMarkersCollection>();
        const auto icon = placePin(m_scale, QColor::fromRgba(overlay.color));
        int markerId = 0;
        for (const auto &picture : overlay.features.pictures) {
            OsmAnd::MapMarkerBuilder()
                .setMarkerId(markerId++)
                .setPosition(OsmAnd::Utilities::convertLatLonTo31(pinLocation(picture)))
                .setBaseOrder(-85000)
                .setPinIcon(icon)
                .setPinIconVerticalAlignment(OsmAnd::MapMarker::CenterVertical)
                .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
                .buildAndAddToCollection(overlay.pins);
        }
        m_renderer->addSymbolsProvider(overlay.pins, true);
    }

    QPair<quint32, float> trackStyle(const QString &width, int zoom) const
    {
        const auto definitions = OsmAnd::MapStyleBuiltinValueDefinitions::get();
        OsmAnd::MapStyleEvaluator evaluator(m_style, 1);
        evaluator.setBooleanValue(definitions->id_INPUT_NIGHT_MODE, m_night);
        evaluator.setIntegerValue(definitions->id_INPUT_MINZOOM, zoom);
        evaluator.setIntegerValue(definitions->id_INPUT_MAXZOOM, zoom);
        const auto widthId = m_style->getValueDefinitionIdByName(QStringLiteral("currentTrackWidth"));
        bool custom = false;
        const int pixels = width.toInt(&custom);
        if (!width.isEmpty() && !custom && widthId >= 0)
            evaluator.setStringValue(widthId, width);

        quint32 color = 0xffff0000;
        float stroke = 2;
        OsmAnd::MapStyleEvaluationResult result(m_style->getValueDefinitionsCount());
        const auto attribute = m_style->getAttribute(QStringLiteral("gpx"));
        if (attribute && evaluator.evaluate(attribute, &result)) {
            result.getIntegerValue(definitions->id_OUTPUT_COLOR, color);
            result.getFloatValue(definitions->id_OUTPUT_STROKE_WIDTH, stroke);
        }
        return {color, custom && pixels > 0 ? float(qMin(pixels, 48)) : stroke};
    }

    void updateTracks(int zoom)
    {
        m_trackZoom = zoom;
        if (m_trackLines) {
            m_renderer->removeSymbolsProvider(m_trackLines);
            m_trackLines.reset();
        }
        if (m_trackEndpoints) {
            m_renderer->removeSymbolsProvider(m_trackEndpoints);
            m_trackEndpoints.reset();
        }
        if (m_tracks.isEmpty())
            return;
        const bool raised = std::any_of(m_tracks.cbegin(), m_tracks.cend(), [](const Tracks::Segment &segment) {
            return !segment.visualization.isEmpty();
        });
        // Core adds and removes its flat elevation provider with volumetric
        // collections, while retaining any provider backed by heightmap data.
        m_trackLines = std::make_shared<OsmAnd::VectorLinesCollection>(raised);
        m_trackEndpoints = std::make_shared<OsmAnd::MapMarkersCollection>();
        int order = -50000;
        QHash<QString, QPair<quint32, float>> styles;
        const auto fallbackStyle = m_styles->getResolvedStyleByName(QStringLiteral("default"));
        QHash<QString, QString> renderSettings;
        for (const auto &option : m_renderOptions)
            renderSettings.insert(option, QStringLiteral("true"));
        if (m_style) {
            m_routeLayers.addTo(renderSettings, *m_style);
            MapRenderAttributes::apply(renderSettings, *m_style, m_renderAttributes);
        }
        for (const auto &segment : std::as_const(m_tracks)) {
            auto style = styles.constFind(segment.width);
            if (style == styles.cend())
                style = styles.insert(segment.width, trackStyle(segment.width, zoom));
            const auto [color, width] = style.value();
            auto colors = segment.colors;
            bool solidColors = false;
            if (!segment.routeInfoAttribute.isEmpty() && !segment.routeInfo.isEmpty()
                && segment.originalIndices.size() == segment.points.size()
                && segment.originalFirstIndices.size() == segment.points.size()) {
                QList<quint32> routeColors;
                bool complete = true;
                for (qsizetype i = 0; i + 1 < segment.originalIndices.size(); ++i) {
                    const int first = segment.originalIndices.at(i);
                    const int last = segment.originalFirstIndices.at(i + 1);
                    const RouteInfoRange *matched = nullptr;
                    for (const auto &range : segment.routeInfo) {
                        if (range.firstEdge <= first && range.endEdge >= last) {
                            matched = &range;
                            break;
                        }
                    }
                    // Android extends the first and last classified road to
                    // the track endpoints; never fill an internal metadata gap.
                    if (!matched && last <= segment.routeInfo.first().firstEdge)
                        matched = &segment.routeInfo.first();
                    if (!matched && first >= segment.routeInfo.last().endEdge)
                        matched = &segment.routeInfo.last();
                    if (!matched) {
                        complete = false;
                        break;
                    }
                    const auto value = RouteInfoClassifier::classify(m_style, fallbackStyle,
                        segment.routeInfoAttribute, matched->tags, m_night, renderSettings);
                    if (!value) {
                        complete = false;
                        break;
                    }
                    // Android's ColorPalette.LIGHT_GREY is used per road when
                    // the matched route-info attribute has no color.
                    routeColors.append(value->color ? value->color : 0xffc8c8c8);
                }
                if (complete && !routeColors.isEmpty()) {
                    routeColors.append(routeColors.last());
                    colors = routeColors;
                    solidColors = true;
                }
            }
            addLine(m_trackLines, segment.points, segment.color ? segment.color : color, 0, width, order++,
                    false, colors, segment.showArrows, &segment, solidColors);
            if (!segment.points.isEmpty()) {
                for (const bool start : {true, false}) {
                    if (!(start ? segment.start : segment.finish))
                        continue;
                    const auto point = start ? segment.points.first() : segment.points.last();
                    OsmAnd::MapMarkerBuilder().setMarkerId(order++).setBaseOrder(-50001)
                        .setPosition(OsmAnd::Utilities::convertLatLonTo31({point.y(), point.x()}))
                        .setPinIcon(placePin(m_scale, start ? QColor("#2eaa54") : QColor("#d43535")))
                        .setPinIconVerticalAlignment(OsmAnd::MapMarker::CenterVertical)
                        .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
                        .buildAndAddToCollection(m_trackEndpoints);
                }
            }
        }
        m_renderer->addSymbolsProvider(m_trackLines);
        m_renderer->addSymbolsProvider(m_trackEndpoints);
    }

    QPair<quint32, float> transitStyle(const RouteProvider::TransitLeg &leg, int zoom) const
    {
        static const QHash<QString, QString> modeColors{
            {QStringLiteral("bus"), QStringLiteral("routeBusColor")},
            {QStringLiteral("ferry"), QStringLiteral("routeFerryColor")},
            {QStringLiteral("funicular"), QStringLiteral("routeFunicularColor")},
            {QStringLiteral("light_rail"), QStringLiteral("routeLightrailColor")},
            {QStringLiteral("monorail"), QStringLiteral("routeLightrailColor")},
            {QStringLiteral("railway"), QStringLiteral("routeTrainColor")},
            {QStringLiteral("share_taxi"), QStringLiteral("routeShareTaxiColor")},
            {QStringLiteral("subway"), QStringLiteral("routeTrainColor")},
            {QStringLiteral("train"), QStringLiteral("routeTrainColor")},
            {QStringLiteral("tram"), QStringLiteral("routeTramColor")},
            {QStringLiteral("trolleybus"), QStringLiteral("routeTrolleybusColor")},
        };
        const auto definitions = OsmAnd::MapStyleBuiltinValueDefinitions::get();
        OsmAnd::MapStyleEvaluator evaluator(m_style, 1);
        evaluator.setBooleanValue(definitions->id_INPUT_NIGHT_MODE, m_night);
        evaluator.setIntegerValue(definitions->id_INPUT_MINZOOM, zoom);
        evaluator.setIntegerValue(definitions->id_INPUT_MAXZOOM, zoom);
        evaluator.setStringValue(definitions->id_INPUT_TAG, QStringLiteral("pt_line"));
        evaluator.setStringValue(definitions->id_INPUT_VALUE, leg.type);
        const auto lineStyle = leg.walking()
            ? (leg.estimated ? QStringLiteral("straightWalkingRouteLine") : QStringLiteral("walkingRouteLine"))
            : QStringLiteral("publicTransportLine");

        quint32 color = leg.walking() ? 0xff407ef5 : 0xcc2f7af5;
        float width = 8;
        OsmAnd::MapStyleEvaluationResult result(m_style->getValueDefinitionsCount());
        const auto attribute = m_style->getAttribute(lineStyle);
        if (attribute && evaluator.evaluate(attribute, &result)) {
            result.getIntegerValue(definitions->id_OUTPUT_COLOR, color);
            result.getFloatValue(definitions->id_OUTPUT_STROKE_WIDTH, width);
        }
        if (modeColors.contains(leg.type)) {
            const auto colorName = leg.colorAttribute.isEmpty() ? modeColors.value(leg.type) : leg.colorAttribute;
            const auto colorRule = m_style->getAttribute(colorName);
            OsmAnd::MapStyleEvaluationResult routeColor(m_style->getValueDefinitionsCount());
            if (colorRule && evaluator.evaluate(colorRule, &routeColor))
                routeColor.getIntegerValue(definitions->id_OUTPUT_ATTR_COLOR_VALUE, color);
        }
        return {color, width};
    }

    OsmAnd::SingleSkImage transitStopIcon(quint32 color, bool endpoint) const
    {
        const int size = endpoint ? 14 : 9;
        QImage image(qRound(size * m_scale), qRound(size * m_scale), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(m_scale, m_scale);
        auto routeColor = QColor::fromRgba(color);
        routeColor.setAlpha(255);
        painter.setPen(QPen(m_night ? Qt::black : Qt::white, 2));
        painter.setBrush(routeColor);
        painter.drawEllipse(QRectF(1, 1, size - 2, size - 2));
        if (endpoint) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(qGray(routeColor.rgb()) < 128 ? Qt::white : Qt::black);
            painter.drawEllipse(QPointF(size / 2.0, size / 2.0), 2, 2);
        }
        painter.end();
        return symbolImage(image);
    }

    void updateRoute(int zoom)
    {
        m_routeZoom = zoom;
        if (m_routeLines) {
            m_renderer->removeSymbolsProvider(m_routeLines);
            m_routeLines.reset();
        }
        if (m_transitStops) {
            m_renderer->removeSymbolsProvider(m_transitStops);
            m_transitStops.reset();
        }
        if (m_route.size() < 2 && m_transitLegs.isEmpty())
            return;

        m_routeLines = std::make_shared<OsmAnd::VectorLinesCollection>();
        if (m_route.size() >= 2) {
            const auto definitions = OsmAnd::MapStyleBuiltinValueDefinitions::get();
            OsmAnd::MapStyleEvaluator evaluator(m_style, 1);
            evaluator.setBooleanValue(definitions->id_INPUT_NIGHT_MODE, m_night);
            evaluator.setIntegerValue(definitions->id_INPUT_MINZOOM, zoom);
            evaluator.setIntegerValue(definitions->id_INPUT_MAXZOOM, zoom);
            quint32 color = 0xff2678e5;
            OsmAnd::MapStyleEvaluationResult result(m_style->getValueDefinitionsCount());
            const auto attribute = m_style->getAttribute(QStringLiteral("route"));
            if (attribute && evaluator.evaluate(attribute, &result))
                result.getIntegerValue(definitions->id_OUTPUT_COLOR, color);
            addLine(m_routeLines, m_route, color, 0, 6, -100000);
        }
        if (!m_transitLegs.isEmpty())
            m_transitStops = std::make_shared<OsmAnd::MapMarkersCollection>();
        int order = -100000;
        int markerId = 0;
        for (const auto &leg : std::as_const(m_transitLegs)) {
            const auto [color, width] = transitStyle(leg, zoom);
            for (const auto &path : leg.paths)
                addLine(m_routeLines, path, color, 0, width, order++, leg.walking());
            if (leg.stopLocations.isEmpty())
                continue;
            const auto endpoint = transitStopIcon(color, true);
            const auto intermediate = transitStopIcon(color, false);
            for (qsizetype i = 0; i < leg.stopLocations.size(); ++i) {
                const auto &point = leg.stopLocations.at(i);
                const bool terminal = i == 0 || i + 1 == leg.stopLocations.size();
                OsmAnd::MapMarkerBuilder()
                    .setMarkerId(markerId++)
                    .setPosition(OsmAnd::Utilities::convertLatLonTo31({point.y(), point.x()}))
                    .setBaseOrder(terminal ? -102000 : -101500)
                    .setPinIcon(terminal ? endpoint : intermediate)
                    .setPinIconVerticalAlignment(OsmAnd::MapMarker::CenterVertical)
                    .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
                    .buildAndAddToCollection(m_transitStops);
            }
        }
        m_renderer->addSymbolsProvider(m_routeLines);
        if (m_transitStops)
            m_renderer->addSymbolsProvider(m_transitStops, true);
    }

    void publishCameraDistances()
    {
        const auto size = framebufferObject()->size();
        auto pixel = m_renderer->getState().fixedPixel;
        if (pixel.x < 0 || pixel.y < 0)
            pixel = OsmAnd::PointI(size.width() / 2, size.height() / 2);

        OsmAnd::PointI location;
        double target = 0;
        if (m_renderer->getLocationFromElevatedPoint(pixel, location))
            target = std::round(m_renderer->getMapTargetDistance(location, true) * 1000.0);
        double camera = std::round(m_renderer->getCameraHeightInMeters());
        if (!std::isfinite(camera) || camera < 0)
            camera = 0;
        if (!std::isfinite(target) || target < 0)
            target = 0;
        const std::pair distances(camera, target);
        if (m_lastCameraDistances == distances)
            return;
        m_lastCameraDistances = distances;

        QMetaObject::invokeMethod(qApp, [request = m_request, camera, target,
                                        generation = m_generation, revision = m_cameraDistanceRevision] {
            if (const auto view = request->view; view && view->m_generation == generation
                && view->m_cameraDistanceRevision == revision)
                view->reportCameraDistances(camera, target);
        }, Qt::QueuedConnection);
    }

    void publishViewport()
    {
        const auto location = OsmAnd::Utilities::convert31ToLatLon(m_renderer->getFutureState().target31);
        const QPointF center(location.longitude, location.latitude);
        const float zoom = m_renderer->getZoom();
        const float azimuth = m_renderer->getAzimuth();
        const float elevation = m_renderer->getElevationAngle();
        const auto size = framebufferObject()->size();
        const double metersPerPixel = m_renderer->getState().metersPerPixel
            * size.width() / m_logicalSize.width();
        if (center == m_center && zoom == m_zoom && azimuth == m_azimuth
            && elevation == m_viewportElevation && size == m_viewportSize
            && qFuzzyCompare(metersPerPixel, m_viewportMetersPerPixel)
            && m_boundsMinimumZoom == m_reportedBoundsMinimumZoom)
            return;

        m_center = center;
        m_zoom = zoom;
        m_azimuth = azimuth;
        m_viewportElevation = elevation;
        m_viewportSize = size;
        m_viewportMetersPerPixel = metersPerPixel;
        m_reportedBoundsMinimumZoom = m_boundsMinimumZoom;
        QGeoRectangle bounds;
        if (qRound(zoom) >= m_boundsMinimumZoom) {
            // Unwrap each corner around the camera so dateline-spanning requests stay local.
            double west = 0, east = 0, south = center.y(), north = center.y();
            bool complete = true;
            for (const auto &corner : {OsmAnd::PointI(0, 0), OsmAnd::PointI(size.width() - 1, 0),
                    OsmAnd::PointI(0, size.height() - 1), OsmAnd::PointI(size.width() - 1, size.height() - 1)}) {
                OsmAnd::PointI position;
                if (!m_renderer->getLocationFromScreenPoint(corner, position)) {
                    complete = false;
                    break;
                }
                const auto point = OsmAnd::Utilities::convert31ToLatLon(position);
                const auto offset = std::remainder(point.longitude - center.x(), 360);
                west = std::min(west, offset);
                east = std::max(east, offset);
                south = std::min(south, point.latitude);
                north = std::max(north, point.latitude);
            }
            if (complete) {
                bounds = QGeoRectangle(
                    {north, std::remainder(center.x() + west, 360)},
                    {south, std::remainder(center.x() + east, 360)});
            }
        }
        const auto request = m_request;
        QMetaObject::invokeMethod(qApp, [request, center, zoom, azimuth, bounds, metersPerPixel,
                                      generation = m_generation] {
            if (request->view && request->view->m_generation == generation)
                request->view->reportViewport(center, zoom, azimuth, bounds, metersPerPixel);
        }, Qt::QueuedConnection);
    }

    void report(const QString &name, const QString &error, const QList<QUrl> &openedMaps = {},
                const std::shared_ptr<const OsmAnd::IObfsCollection> &collection = {})
    {
        const auto request = m_request;
        QMetaObject::invokeMethod(qApp, [request, name, error, openedMaps, collection, generation = m_generation] {
            if (request->view && request->view->m_generation == generation)
                request->view->reportMap(name, error, openedMaps, collection);
        }, Qt::QueuedConnection);
    }

    void openMaps(const QSize &size)
    {
        if (m_files.isEmpty()) {
            clearMaps();
            if (m_renderer && m_restoreZoom > 0)
                restoreCamera();
            return;
        }

        auto collection = std::make_shared<OsmAnd::ObfsCollection>();
        QStringList names;
        QList<QUrl> openedMaps;
        QStringList unreadable;
        std::optional<OsmAnd::AreaI> firstArea;
        int firstMinZoom = -1;
        int firstDetailZoom = -1;
        int firstMaxZoom = -1;
        bool firstHasBaseGeometry = false;
        for (const auto &path : std::as_const(m_files)) {
            const QFileInfo file(path);
            if (!file.isFile() || !file.isReadable() ||
                file.suffix().compare(QStringLiteral("obf"), Qt::CaseInsensitive) != 0) {
                unreadable.append(file.fileName());
                continue;
            }

            const auto obf = std::make_shared<OsmAnd::ObfFile>(file.absoluteFilePath());
            const auto info = OsmAnd::ObfReader(obf).obtainInfo();
            if (info && info->isLiveUpdate) {
                collection->addFile(file);
                openedMaps.append(QUrl::fromLocalFile(file.absoluteFilePath()));
                continue;
            }
            std::optional<OsmAnd::AreaI> area;
            int minZoom = 31;
            int detailZoom = -1;
            int maxZoom = -1;
            bool hasBaseGeometry = false;
            if (info) {
                for (const auto &section : info->mapSections) {
                    if (section->levels.isEmpty() || (hasBaseGeometry && section->isContourLines))
                        continue;
                    if (!hasBaseGeometry && !section->isContourLines) {
                        hasBaseGeometry = true;
                        minZoom = 31;
                        maxZoom = -1;
                    }
                    for (const auto &level : section->levels) {
                        minZoom = std::min(minZoom, int(level->minZoom));
                        if (level->maxZoom > maxZoom) {
                            area = level->area31;
                            detailZoom = level->minZoom;
                            maxZoom = level->maxZoom;
                        }
                    }
                }
            }
            if (!area) {
                if (info && (!info->addressSections.isEmpty() || !info->poiSections.isEmpty())) {
                    collection->addFile(file);
                    names.append(file.completeBaseName());
                    openedMaps.append(QUrl::fromLocalFile(file.absoluteFilePath()));
                } else {
                    unreadable.append(file.fileName());
                }
                continue;
            }
            if (!firstArea || (!firstHasBaseGeometry && hasBaseGeometry)) {
                // Map levels can include coastline and other geometry far outside the region.
                firstArea = sectionBounds(info->poiSections);
                if (!firstArea)
                    firstArea = sectionBounds(info->routingSections);
                if (!firstArea)
                    firstArea = area;
                firstMinZoom = minZoom;
                firstDetailZoom = detailZoom;
                firstMaxZoom = maxZoom;
                firstHasBaseGeometry = hasBaseGeometry;
            }
            collection->addFile(file);
            names.append(file.completeBaseName());
            openedMaps.append(QUrl::fromLocalFile(file.absoluteFilePath()));
        }

        if (!firstArea) {
            const auto error = MapView::tr("No readable .obf map with map data was found.");
            if (m_discardPrevious || !m_mapObjects)
                clearMaps(error);
            else
                report(m_mapName, error);
            return;
        }

        if (!initializeMap(size)) {
            report(m_mapName, MapView::tr("Could not load the OsmAnd map style or renderer."));
            return;
        }

        if (m_markers) {
            m_renderer->removeSymbolsProvider(m_markers);
            m_markers.reset();
            m_placeMarker.reset();
        }
        m_collection = collection;
        m_poiPending = true;
        m_stopOverlayPending = true;
        m_mapObjects = std::make_shared<OsmAnd::ObfMapObjectsProvider>(
            collection, OsmAnd::ObfMapObjectsProvider::Mode::BinaryMapObjectsAndRoads, 2);
        m_stylePending = true;

        const auto tileSize = qRound(baseTileSize * m_scale);
        const auto width = std::max<int64_t>(1, firstArea->right() - int64_t(firstArea->left()));
        const auto height = std::max<int64_t>(1, firstArea->bottom() - int64_t(firstArea->top()));
        const double fit = 0.80 * std::min(size.width() / double(width), size.height() / double(height));
        const double maxZoom = std::clamp(firstMaxZoom, 2, 16);
        const double fitZoom = std::log2(std::ldexp(fit / tileSize, 31));
        // Compact regions benefit from street-level detail even if it crops their edges.
        const int minZoom = fitZoom >= 13 ? firstDetailZoom : firstMinZoom;
        if (m_restoreZoom <= 0) {
            m_renderer->resetMapTarget();
            m_renderer->setZoom(std::clamp(fitZoom, std::clamp(double(minZoom), 2.0, maxZoom), maxZoom));
            m_renderer->setTarget(firstArea->center());
        } else {
            restoreCamera();
        }

        m_anchor.reset();
        m_mapName = names.join(QStringLiteral(", "));
        report(m_mapName, unreadable.isEmpty() ? QString() :
            MapView::tr("Could not read: %1").arg(unreadable.join(QStringLiteral(", "))), openedMaps, collection);
    }

    void clearMaps(const QString &error = {})
    {
        if (m_renderer) {
            if (m_symbols)
                m_renderer->removeSymbolsProvider(m_symbols);
            if (m_poiSymbols)
                m_renderer->removeSymbolsProvider(m_poiSymbols);
            if (m_stopOverlay)
                m_renderer->removeSymbolsProvider(m_stopOverlay);
            if (m_markers)
                m_renderer->removeSymbolsProvider(m_markers);
        }
        m_symbols.reset();
        m_poiSymbols.reset();
        m_stopOverlay.reset();
        m_markers.reset();
        m_placeMarker.reset();
        m_mapObjects.reset();
        m_collection.reset();
        m_anchor.reset();
        m_stylePending = true;
        m_mapName.clear();
        report({}, error);
    }

    bool hasRasterLayer() const
    {
        return m_mapSource != MapView::OfflineVector || m_rasterLayers.underlay
            || m_rasterLayers.overlay;
    }

    void updateRasterLayers()
    {
        const bool overlay = m_rasterLayers.overlay;
        const bool underlay = m_rasterLayers.underlay;
        const bool needsOnline = m_mapSource == MapView::OsmAndHd
            || (overlay && !m_localRasterSources[MapView::OverlayRaster] && !m_onlineRasterSources[MapView::OverlayRaster])
            || (underlay && !m_localRasterSources[MapView::UnderlayRaster] && !m_onlineRasterSources[MapView::UnderlayRaster]);
        if (needsOnline && !m_onlineTiles) {
            const auto source = OsmAnd::OnlineTileSources::getBuiltIn()->getSourceByName(
                OsmAnd::OnlineTileSources::BuiltInOsmAndHD);
            m_onlineTiles = std::make_shared<OsmAnd::OnlineRasterMapLayerProvider>(source);
            m_onlineTiles->setLocalCachePath(
                QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
                    .filePath(QStringLiteral("tiles")));
        }
        const auto layer = [this](MapView::RasterRole role) -> std::shared_ptr<OsmAnd::IRasterMapLayerProvider> {
            if (m_localRasterSources[role])
                return m_localRasterSources[role];
            if (m_onlineRasterSources[role])
                return m_onlineRasterSources[role];
            return m_onlineTiles;
        };
        if (underlay)
            m_renderer->setMapLayerProvider(-1, layer(MapView::UnderlayRaster));
        else
            m_renderer->resetMapLayerProvider(-1);
        if (overlay)
            m_renderer->setMapLayerProvider(1, layer(MapView::OverlayRaster));
        else
            m_renderer->resetMapLayerProvider(1);
        m_renderer->setMapLayerConfiguration(0, OsmAnd::MapLayerConfiguration().setOpacityFactor(
            underlay ? m_rasterLayers.vectorOpacity / 255.0f
                     : overlay ? (255 - m_rasterLayers.overlayOpacity) / 255.0f : 1.0f));
        m_renderer->setMapLayerConfiguration(1, OsmAnd::MapLayerConfiguration().setOpacityFactor(
            m_rasterLayers.overlayOpacity / 255.0f));
        if (!needsOnline)
            m_onlineTiles.reset();
    }

    void updateTerrainLayer()
    {
        if (std::exchange(m_terrainSourcesChanged, false)) {
            m_terrainProviders.clear();
            m_terrainCollection = std::make_shared<OsmAnd::GeoTiffCollection>(false);
            for (const auto &file : m_terrainFiles)
                m_terrainCollection->addFile(file.toLocalFile());
        }
        if (m_terrainMode == MapView::NoTerrain || m_terrainFiles.isEmpty()) {
            m_renderer->resetMapLayerProvider(terrainLayer);
            return;
        }

        auto &provider = m_terrainProviders[m_terrainMode];
        if (!provider) {
            // Native GDAL color relief reads the same palette files as Android.
            if (!m_terrainPalettes) {
                auto directory = std::make_unique<QTemporaryDir>();
                const QDir resources(QStringLiteral(":/terrain"));
                if (!directory->isValid())
                    return;
                for (const auto &name : resources.entryList(QDir::Files)) {
                    if (!QFile::copy(resources.filePath(name), directory->filePath(name)))
                        return;
                }
                m_terrainPalettes = std::move(directory);
            }
            const auto paletteFile = [this](qsizetype index, const QString &fallback) {
                return m_terrainPaletteFiles.isEmpty()
                    ? m_terrainPalettes->filePath(fallback) : m_terrainPaletteFiles.at(index);
            };
            switch (m_terrainMode) {
            case MapView::Hillshade:
                 provider = terrainProvider<OsmAnd::HillshadeRasterMapLayerProvider>(m_terrainCollection,
                     m_terrainMinimumZoom, m_terrainMaximumZoom,
                     paletteFile(0, QStringLiteral("hillshade_main_default.txt")),
                     paletteFile(1, QStringLiteral("hillshade_color_default.txt")));
                break;
            case MapView::Slope:
                 provider = terrainProvider<OsmAnd::SlopeRasterMapLayerProvider>(m_terrainCollection,
                     m_terrainMinimumZoom, m_terrainMaximumZoom,
                     paletteFile(0, QStringLiteral("slope_default.txt")));
                break;
            case MapView::Altitude:
                 provider = terrainProvider<OsmAnd::HeightRasterMapLayerProvider>(m_terrainCollection,
                     m_terrainMinimumZoom, m_terrainMaximumZoom,
                     paletteFile(0, QStringLiteral("height_altitude_default.txt")));
                break;
            case MapView::NoTerrain:
                return;
            }
        }
        m_renderer->setMapLayerProvider(terrainLayer, provider);
        m_renderer->setMapLayerConfiguration(terrainLayer,
            OsmAnd::MapLayerConfiguration().setOpacityFactor(m_terrainOpacity / 100.0f));
    }

    void updateCoordinateGrid()
    {
        if (m_gridMarks) {
            m_renderer->removeSymbolsProvider(m_gridMarks);
            m_gridMarks.reset();
        }
        OsmAnd::GridConfiguration configuration;
        if (!m_grid.enabled || !configureCoordinateGrid(m_grid.format, configuration)) {
            m_renderer->setGridConfiguration(configuration);
            return;
        }

        const auto supportedMinimum = configuration.gridParameters[1].minZoom;
        configuration.primaryMinZoomLevel = configuration.secondaryMinZoomLevel =
            std::max(supportedMinimum, OsmAnd::ZoomLevel(m_grid.minZoom));
        configuration.primaryMaxZoomLevel = configuration.secondaryMaxZoomLevel =
            std::max(supportedMinimum, OsmAnd::ZoomLevel(m_grid.maxZoom));
        const auto color = (m_night ? m_grid.nightColor : m_grid.dayColor).rgba();
        configuration.primaryColor = configuration.secondaryColor = OsmAnd::FColorARGB(color);
        configuration.primaryGrid = configuration.secondaryGrid = true;
        m_renderer->setGridConfiguration(configuration);

        const float scale = m_scale * m_appearance.textScale / 100;
        const int brightness = qGray(color);
        OsmAnd::TextRasterizer::Style style;
        style.setColor(OsmAnd::ColorARGB(color))
            .setHaloColor(OsmAnd::ColorARGB(brightness < 128 ? 0xffffffffu : 0xff000000u))
            .setHaloRadius(qRound(3 * scale)).setSize(16 * scale).setBold(true);
        m_gridMarks = std::make_shared<OsmAnd::GridMarksProvider>();
        auto primary = style;
        primary.setTextAlignment(OsmAnd::TextRasterizer::Style::TextAlignment::Under);
        m_gridMarks->setPrimaryStyle(primary, 2 * scale, true);
        m_gridMarks->setPrimary(false, MapView::tr("Equator"), {}, MapView::tr("Prime meridian"), MapView::tr("180° meridian"));
        m_gridMarks->setSecondaryStyle(style, 2 * scale, m_grid.centered);
        if (configuration.secondaryProjection == GridProjection::WGS84)
            m_gridMarks->setSecondary(true, MapView::tr("N"), MapView::tr("S"), MapView::tr("E"), MapView::tr("W"));
        else
            m_gridMarks->setSecondary(true, {}, {}, {}, {});
        m_renderer->addSymbolsProvider(m_gridMarks);
    }

    void updateWeatherLayers()
    {
        if (!m_weather.resources || m_weather.band == WeatherForecast::Off) {
            m_renderer->resetMapLayerProvider(lowWeatherLayer);
            m_renderer->resetMapLayerProvider(highWeatherLayer);
        } else {
            const QList<OsmAnd::BandIndex> bands{static_cast<OsmAnd::BandIndex>(m_weather.band)};
            const auto provider = [&](OsmAnd::WeatherLayer layer) {
                return std::make_shared<OsmAnd::WeatherRasterLayerProvider>(
                    m_weather.resources, layer, m_weather.time, m_weather.time,
                    OsmAnd::HOUR_IN_MILLISECONDS, bands, true);
            };
            m_renderer->setMapLayerProvider(lowWeatherLayer, provider(OsmAnd::WeatherLayer::Low));
            m_renderer->setMapLayerProvider(highWeatherLayer, provider(OsmAnd::WeatherLayer::High));
        }
        updateWeatherContours();
        if (m_weather.resources)
            m_renderer->setDateTime(m_weather.time);
    }

    void clearWeatherContours()
    {
        m_renderer->resetMapLayerProvider(weatherContourLayer);
        if (m_weatherContourSymbols)
            m_renderer->removeSymbolsProvider(m_weatherContourSymbols);
        m_weatherContourSymbols.reset();
    }

    void updateWeatherContours()
    {
        clearWeatherContours();
        if (!m_weather.resources || !m_style || m_weather.contourBand == WeatherForecast::Off)
            return;

        using Band = WeatherForecast::Band;
        using Converter = OsmAnd::WeatherDataConverter;
        const auto band = static_cast<OsmAnd::BandIndex>(m_weather.contourBand);
        auto bands = m_weather.resources->getBandSettings();
        const auto settings = bands.value(band);
        if (!settings)
            return;

        QString type;
        QString option;
        using ConverterFunction = double (*)(double, const QString &, const QString &);
        ConverterFunction convert = nullptr;
        switch (m_weather.contourBand) {
        case Band::Clouds:
            type = QStringLiteral("cloud");
            option = QStringLiteral("weatherCloudContours");
            break;
        case Band::Temperature:
            type = QStringLiteral("temp");
            option = QStringLiteral("weatherTempContours");
            convert = convertContourThreshold<Converter::Temperature>;
            break;
        case Band::Pressure:
            type = QStringLiteral("pressure");
            option = QStringLiteral("weatherPressureContours");
            convert = convertContourThreshold<Converter::Pressure>;
            break;
        case Band::Wind:
            type = QStringLiteral("wind_speed");
            option = QStringLiteral("weatherWindSpeedContours");
            convert = convertContourThreshold<Converter::Speed>;
            break;
        case Band::Precipitation:
            type = QStringLiteral("precip");
            option = QStringLiteral("weatherPrecipitationContours");
            convert = convertContourThreshold<Converter::Precipitation>;
            break;
        case Band::Off:
            return;
        }

        const auto environment = std::make_shared<OsmAnd::MapPresentationEnvironment>(
            m_style, m_scale, m_appearance.magnifier / 100.0f, m_appearance.textScale / 100.0f);
        const QHash<QString, QString> styleSettings{
            {option, QStringLiteral("true")},
            {QStringLiteral("nightMode"), m_night ? QStringLiteral("true") : QStringLiteral("false")}
        };
        environment->setSettings(styleSettings);

        auto unit = m_weather.contourUnit;
        unit.remove(QChar(0x00b0));
        const auto key = type + QLatin1Char('_') + unit;
        QHash<OsmAnd::ZoomLevel, QList<double>> levels;
        const auto minimum = m_weather.resources->getMinTileZoom(OsmAnd::WeatherType::Contour, OsmAnd::WeatherLayer::High);
        const auto maximum = m_weather.resources->getMaxTileZoom(OsmAnd::WeatherType::Contour, OsmAnd::WeatherLayer::High);
        for (int zoom = minimum; zoom <= maximum; ++zoom) {
            const auto level = static_cast<OsmAnd::ZoomLevel>(zoom);
            const auto values = environment->getWeatherContourLevels(key, level).split(QLatin1Char(','));
            QList<double> thresholds;
            for (const auto &value : values) {
                bool ok = false;
                double threshold = value.toDouble(&ok);
                if (!ok)
                    continue;
                if (convert && m_weather.contourUnit != settings->internalUnit)
                    threshold = convert(threshold, m_weather.contourUnit, settings->internalUnit);
                thresholds.append(threshold);
            }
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
            m_weather.resources->setBandSettings(bands);
        }
        const auto tileSize = m_weather.resources->getTileSize();
        const auto objects = m_weather.createContourProvider();
        const auto primitiviser = std::make_shared<OsmAnd::MapPrimitiviser>(environment);
        const auto primitives = std::make_shared<OsmAnd::MapPrimitivesProvider>(objects, primitiviser, tileSize);
        m_weatherContourSymbols = std::make_shared<OsmAnd::MapObjectsSymbolsProvider>(primitives, tileSize, nullptr, true);
        m_renderer->addSymbolsProvider(weatherContourSubsection, m_weatherContourSymbols);
        m_renderer->setSymbolSubsectionConfiguration(weatherContourSubsection,
            OsmAnd::SymbolSubsectionConfiguration().setOpacityFactor(m_weather.contourOpacity));
        m_renderer->setMapLayerProvider(weatherContourLayer,
            std::make_shared<OsmAnd::MapRasterLayerProvider_Software>(primitives, false, true));
        m_renderer->setMapLayerConfiguration(weatherContourLayer,
            OsmAnd::MapLayerConfiguration().setOpacityFactor(m_weather.contourOpacity));
    }

    void applyStyle()
    {
        m_style = m_styles->getResolvedStyleByName(m_appearance.style);
        if (!m_style)
            m_style = m_styles->getResolvedStyleByName(QStringLiteral("default"));
        m_terrainPending = true;
        m_weatherPending = true;
        m_tracksPending = true;
        m_routePending |= !m_route.isEmpty() || !m_transitLegs.isEmpty();
        const float magnifier = m_appearance.magnifier / 100.0f;
        m_renderer->setVisualZoomShift(magnifier - 1.0f);
        const auto environment = std::make_shared<OsmAnd::MapPresentationEnvironment>(
            m_style, m_scale, magnifier, m_appearance.textScale / 100.0f);
        const int zoom = m_renderer->getZoomLevel();
        m_basemapLabels = zoom < MapLabelPreferences::DetailedMapZoom;
        const auto language = QLocale::languageToCode(QLocale().language());
        m_labels.applyTo(*environment, zoom, language);
        QHash<QString, QString> settings{
            {QStringLiteral("nightMode"), m_night ? QStringLiteral("true") : QStringLiteral("false")},
            {QStringLiteral("contourLines"), m_contourZoom ? QString::number(m_contourZoom) : QStringLiteral("disabled")}
        };
        for (const auto &attribute : m_renderOptions) {
            if (attribute != transportStopsOption)
                settings.insert(attribute, QStringLiteral("true"));
        }
        if (m_style) {
            m_routeLayers.addTo(settings, *m_style);
            MapRenderAttributes::apply(settings, *m_style, m_renderAttributes);
        }
        if (m_mapSource == MapView::OfflineVector && m_rasterLayers.underlay
            && !m_rasterLayers.showPolygons) {
            settings.insert(QStringLiteral("noPolygons"), QStringLiteral("true"));
            settings.insert(QStringLiteral("hideWaterPolygons"), QStringLiteral("true"));
        }
        environment->setSettings(settings);
        if (m_symbols)
            m_renderer->removeSymbolsProvider(m_symbols);
        m_symbols.reset();
        updateRasterLayers();
        m_rasterPending = false;
        if (m_mapSource == MapView::OsmAndHd) {
            m_renderer->setMapLayerProvider(0, m_onlineTiles);
        } else if (m_mapSource == MapView::LocalRaster) {
            m_renderer->setMapLayerProvider(0, m_localRasterSources[MapView::BaseRaster]);
        } else if (m_mapSource == MapView::OnlineRaster) {
            m_renderer->setMapLayerProvider(0, m_onlineRasterSources[MapView::BaseRaster]);
        } else if (m_mapObjects) {
            const auto tileSize = qRound(baseTileSize * m_scale * (magnifier > 2 ? 2 : std::min(magnifier, 1.0f)));
            const auto primitiviser = std::make_shared<OsmAnd::MapPrimitiviser>(environment);
            const auto primitives = std::make_shared<OsmAnd::MapPrimitivesProvider>(
                m_mapObjects, primitiviser, tileSize, OsmAnd::MapPrimitivesProvider::Mode::WithSurface);
            m_symbols = std::make_shared<OsmAnd::MapObjectsSymbolsProvider>(primitives, tileSize);
            m_renderer->setMapLayerProvider(0, std::make_shared<OsmAnd::MapRasterLayerProvider_Software>(
                primitives, true, false, true));
            m_renderer->addSymbolsProvider(m_symbols);
        } else {
            m_renderer->resetMapLayerProvider(0);
        }
        const auto color = [](uint32_t argb) { return OsmAnd::FColorRGB(OsmAnd::FColorARGB(argb)); };
        m_renderer->setBackgroundColor(color(environment->getDefaultBackgroundColor(
            OsmAnd::ZoomLevel(qBound(1, qRound(m_renderer->getZoom()), 31))).argb));
        m_renderer->setSkyColor(color(m_night ? 0xff304080 : 0xffffffff));
        m_renderer->setFogColor(color(m_night ? 0xff243060 : 0xffebe7e4));
    }

    void restoreCamera()
    {
        m_renderer->resetMapTarget();
        m_renderer->setZoom(m_restoreZoom);
        m_renderer->setTarget(OsmAnd::Utilities::convertLatLonTo31({m_restoreCenter.y(), m_restoreCenter.x()}));
    }

    bool initializeMap(const QSize &size)
    {
        if (m_renderer)
            return true;
        if (!m_styles)
            m_styles = MapStyles::bundled();
        if (!m_styles->getResolvedStyleByName(QStringLiteral("default")))
            return false;
        if (!initializeRenderer())
            return false;

        auto config = std::static_pointer_cast<OsmAnd::AtlasMapRendererConfiguration>(
            m_renderer->getConfiguration());
        config->referenceTileSizeOnScreenInPixels = qRound(baseTileSize * m_scale);
        m_renderer->setConfiguration(config);
        m_renderer->setWindowSize({size.width(), size.height()});
        m_renderer->setViewport({0, 0, size.height(), size.width()});
        m_renderer->setAzimuth(m_initialAzimuth);
        m_renderer->setElevationAngle(m_initialElevation);
        if (m_restoreZoom > 0) {
            restoreCamera();
        } else {
            m_renderer->setZoom(2);
            m_renderer->setTarget(OsmAnd::Utilities::convertLatLonTo31({0, 0}));
        }
        return true;
    }

    bool initializeRenderer()
    {
        if (m_renderer)
            return true;

#ifdef OSMLIN_USE_GLES
        constexpr auto rendererClass = OsmAnd::MapRendererClass::AtlasMapRenderer_OpenGLES2plus;
        constexpr bool usesGles = true;
#else
        constexpr auto rendererClass = OsmAnd::MapRendererClass::AtlasMapRenderer_OpenGL2plus;
        constexpr bool usesGles = false;
#endif
        if (QOpenGLContext::currentContext()->isOpenGLES() != usesGles) {
            qWarning("osmlin: the OpenGL context does not match the map renderer backend");
            return false;
        }
        const auto renderer = OsmAnd::createMapRenderer(rendererClass);
        if (!renderer)
            return false;

        OsmAnd::MapRendererSetupOptions options;
        options.gpuWorkerThreadEnabled = false;
        options.maxNumberOfRasterMapLayersInBatch = 3;
        options.frameUpdateRequestCallback = [weak = std::weak_ptr<FrameRequest>(m_request)](const auto *) {
            if (const auto request = weak.lock(); request && !request->pending.exchange(true)) {
                QMetaObject::invokeMethod(qApp, [request] {
                    request->pending = false;
                    if (request->view)
                        request->view->update();
                }, Qt::QueuedConnection);
            }
        };
        if (!renderer->setup(options))
            return false;

        m_renderer = renderer;
        return true;
    }

    OsmAnd::PointI pixel(const QPointF &point) const
    {
        return {qRound(point.x() * m_scale), qRound(point.y() * m_scale)};
    }

    void showPlaceMarker(const OsmAnd::PointI &location, const QString &caption = {})
    {
        if (!m_markers) {
            OsmAnd::TextRasterizer::Style captionStyle;
            captionStyle.setSize(14 * m_scale).setBold(true)
                .setColor(OsmAnd::ColorARGB(0xff202020u))
                .setHaloColor(OsmAnd::ColorARGB(0xffffffffu))
                .setHaloRadius(qRound(2 * m_scale));
            m_markers = std::make_shared<OsmAnd::MapMarkersCollection>();
            m_placeMarker = OsmAnd::MapMarkerBuilder()
                .setPosition(location)
                .setBaseOrder(-200001)
                .setPinIcon(placePin(m_scale, QColor(QStringLiteral("#2166ca"))))
                .setPinIconVerticalAlignment(OsmAnd::MapMarker::Bottom)
                .setPinIconHorisontalAlignment(OsmAnd::MapMarker::CenterHorizontal)
                .setCaptionStyle(captionStyle)
                .setCaptionTopSpace(4 * m_scale)
                .buildAndAddToCollection(m_markers);
            m_renderer->addSymbolsProvider(m_markers, true);
        } else if (m_placeMarker) {
            m_placeMarker->setPosition(location);
            m_placeMarker->setIsHidden(false);
        }
        if (m_placeMarker)
            m_placeMarker->setCaption(caption);
    }

    void startAutoZoom(const QPointF &position, double distance)
    {
        const auto size = framebufferObject()->size();
        const OsmAnd::LatLon origin(std::clamp(position.y(), -85.05112878, 85.05112878), position.x());
        const auto bearing = m_renderer->getAzimuth();
        const auto ahead = OsmAnd::Utilities::rhumbDestinationPoint(origin, distance, -bearing);
        const auto start = OsmAnd::Utilities::convertLatLonTo31(origin);
        const auto end = OsmAnd::Utilities::convertLatLonTo31(
            {std::clamp(ahead.latitude, -85.05112878, 85.05112878), ahead.longitude});
        const auto height = [this](const OsmAnd::PointI &point) {
            const auto meters = m_renderer->getHeightOfLocation(point);
            return std::isfinite(meters) && meters > -20000.0f ? meters : 0.0f;
        };
        const auto zoom = m_renderer->getZoom();
        const auto expected = m_renderer->getSurfaceZoomAfterPinchWithParams(
            start, zoom, bearing, start, height(start), {size.width() / 2, size.height() / 2},
            end, height(end), {size.width() / 2, size.height() / 3});
        if (!std::isfinite(expected) || expected < 0)
            return;
        const auto target = std::clamp(expected, m_renderer->getMinZoomLevel(), m_renderer->getMaxZoomLevel());
        if (std::abs(target - zoom) < 0.15f)
            return;
        if (!m_autoZoomTarget)
            m_autoZoomFrame.start();
        m_autoZoomTarget = target;
    }

    void advanceAutoZoom()
    {
        if (!m_autoZoomTarget)
            return;
        const auto zoom = m_renderer->getZoom();
        const auto remaining = *m_autoZoomTarget - zoom;
        // Android's speed zoom uses a constant rate of one zoom level per ten seconds.
        const auto step = m_autoZoomFrame.restart() * 0.0001f;
        if (std::abs(remaining) <= step) {
            m_renderer->setZoom(*m_autoZoomTarget);
            m_autoZoomTarget.reset();
        } else {
            m_renderer->setZoom(zoom + std::copysign(step, remaining));
            update();
        }
    }

    void handleInput(const MapView::Input &input)
    {
        const auto point = pixel(input.position);
        switch (input.type) {
        case MapView::Input::Begin: {
            OsmAnd::PointI location;
            if (m_renderer->getLocationFromScreenPoint(point, location)) {
                m_anchor = location;
                m_gestureZoom = m_renderer->getZoom();
                m_gestureAzimuth = m_renderer->getAzimuth();
                m_pinchZooming = false;
                m_pinchRotating = false;
            }
            break;
        }
        case MapView::Input::Move:
            if (m_anchor) {
                const double zoom = std::abs(input.zoomDelta);
                m_pinchZooming = m_pinchZooming || zoom > 0.15;
                const double threshold = !m_pinchZooming ? 5 : zoom >= 1.5 ? 40 : zoom >= 0.6 ? 20 : 15;
                if (m_orientation != MapView::NorthUp)
                    m_pinchRotating = m_pinchRotating || std::abs(input.rotation) >= threshold;
                m_renderer->setMapTarget(point, *m_anchor);
                if (m_pinchZooming)
                    m_renderer->setZoom(m_gestureZoom + input.zoomDelta);
                if (m_pinchRotating)
                    m_renderer->setAzimuth(m_gestureAzimuth - input.rotation);
            }
            break;
        case MapView::Input::End: {
            if (m_anchor && m_pinchRotating) {
                const auto request = m_request;
                const auto azimuth = m_renderer->getAzimuth();
                QMetaObject::invokeMethod(qApp, [request, azimuth, generation = m_generation,
                                               revision = m_orientationRevision] {
                    auto *view = request->view.data();
                    if (!view || view->m_generation != generation || view->m_orientationRevision != revision)
                        return;
                    view->m_requestedAzimuth = azimuth;
                    if (view->m_orientation == MapView::ManualRotation) {
                        view->m_manualAzimuth = azimuth;
                        emit view->orientationChanged();
                    }
                }, Qt::QueuedConnection);
            }
            m_anchor.reset();
            const auto size = framebufferObject()->size();
            m_renderer->resetMapTargetPixelCoordinates({size.width() / 2, size.height() / 2});
            break;
        }
        case MapView::Input::Rotate:
            m_renderer->setAzimuth(input.rotation);
            break;
        case MapView::Input::Tilt:
            if (m_anchor)
                m_renderer->setMapTarget(point, *m_anchor);
            [[fallthrough]];
        case MapView::Input::Elevate:
            m_renderer->setElevationAngle(input.elevation);
            break;
        case MapView::Input::Zoom: {
            OsmAnd::PointI location;
            if (m_renderer->getLocationFromScreenPoint(point, location))
                m_renderer->setMapTarget(point, location);
            m_renderer->setZoom(m_renderer->getZoom() + input.zoomDelta);
            break;
        }
        case MapView::Input::CenterOnLocation:
            m_anchor.reset();
            m_renderer->resetMapTarget();
            m_renderer->setZoom(std::max(float(input.zoomDelta), m_renderer->getZoom()));
            m_renderer->setTarget(OsmAnd::Utilities::convertLatLonTo31(
                {std::clamp(input.position.y(), -85.05112878, 85.05112878), input.position.x()}));
            break;
        case MapView::Input::AutoZoom:
            startAutoZoom(input.position, input.zoomDelta);
            break;
        case MapView::Input::CancelAutoZoom:
            m_autoZoomTarget.reset();
            break;
        case MapView::Input::PickRoutePoint:
        case MapView::Input::PickMeasurementPoint:
        case MapView::Input::PickMapPoint: {
            OsmAnd::PointI location;
            if (m_renderer->getLocationFromScreenPoint(point, location)) {
                if (input.type == MapView::Input::PickMapPoint)
                    showPlaceMarker(location);
                const auto coordinates = OsmAnd::Utilities::convert31ToLatLon(location);
                const auto request = m_request;
                QMetaObject::invokeMethod(qApp, [request, coordinates, type = input.type, generation = m_generation] {
                    if (!request->view || request->view->m_generation != generation)
                        return;
                    const QPointF location(coordinates.longitude, coordinates.latitude);
                    if (type == MapView::Input::PickRoutePoint)
                        request->view->m_routePlanner.choosePoint(location);
                    else if (type == MapView::Input::PickMeasurementPoint)
                        emit request->view->measurementPointPicked(location);
                    else
                        emit request->view->mapPointSelected(location);
                }, Qt::QueuedConnection);
            }
            break;
        }
        case MapView::Input::PickPoi:
            pickMapSymbol(point);
            break;
        case MapView::Input::MeasureTap:
        case MapView::Input::MeasureTwoFingerTap: {
            OsmAnd::PointI first, second;
            m_rulerFromTwoFingers = input.type == MapView::Input::MeasureTwoFingerTap;
            if (m_renderer->getLocationFromScreenPoint(point, first)
                && (!m_rulerFromTwoFingers
                    || m_renderer->getLocationFromScreenPoint(pixel(input.secondPosition), second))) {
                m_rulerPoints = m_rulerFromTwoFingers ? std::pair{first, second} : std::pair{first, first};
            }
            break;
        }
        case MapView::Input::ShowManeuver:
        case MapView::Input::ShowPlace: {
            const auto location = OsmAnd::Utilities::convertLatLonTo31({input.position.y(), input.position.x()});
            m_anchor.reset();
            m_renderer->resetMapTarget();
            if (input.type == MapView::Input::ShowPlace)
                m_renderer->setZoom(input.zoomDelta > 0
                    ? std::clamp(float(input.zoomDelta), m_renderer->getMinZoomLevel(), m_renderer->getMaxZoomLevel())
                    : std::max(16.0f, m_renderer->getZoom()));
            m_renderer->setTarget(location);
            showPlaceMarker(location, input.caption);
            break;
        }
        case MapView::Input::FitBounds: {
            const auto &bounds = input.bounds;
            const auto north = OsmAnd::Utilities::get31TileNumberY(bounds.topLeft().latitude());
            const auto south = OsmAnd::Utilities::get31TileNumberY(bounds.bottomRight().latitude());
            const auto longitude = bounds.center().longitude();
            const double spanX = std::max(1.0, std::ldexp(bounds.width() / 360.0, 31));
            const double spanY = std::max(1.0, double(south) - north);
            // Fit a circle so compass rotation does not crop either end.
            const double span = std::hypot(spanX, spanY);
            const double fit = 0.80 * std::min(m_logicalSize.width(), m_logicalSize.height()) / span;
            const double zoom = std::log2(std::ldexp(fit / baseTileSize, 31));
            m_anchor.reset();
            m_renderer->resetMapTarget();
            m_renderer->setZoom(std::clamp(zoom, 2.0, 17.0));
            m_renderer->setTarget({OsmAnd::Utilities::get31TileNumberX(longitude),
                                   north + (south - north) / 2});
            if (m_placeMarker)
                m_placeMarker->setIsHidden(true);
            break;
        }
        case MapView::Input::HidePlace:
            if (m_placeMarker && !m_placeMarker->isHidden()) {
                m_placeMarker->setIsHidden(true);
                // Reconsider markers that were obscured by the selection pin.
                m_renderer->refreshSubsections({m_renderer->getSymbolsProviderSubsection(m_markers)});
            }
            break;
        }
    }

    const std::shared_ptr<FrameRequest> m_request;
    std::shared_ptr<std::atomic_uint> m_renderedFrames;
    bool m_measureCameraDistances = false;
    unsigned m_cameraDistanceRevision = 0;
    std::optional<std::pair<double, double>> m_lastCameraDistances;
    std::shared_ptr<OsmAnd::IMapRenderer> m_renderer;
    std::shared_ptr<OsmAnd::MapStylesCollection> m_styles;
    std::shared_ptr<OsmAnd::MapStylesCollection> m_externalStyles;
    std::shared_ptr<const OsmAnd::ResolvedMapStyle> m_style;
    MapView::Appearance m_appearance;
    MapLabelPreferences m_labels;
    bool m_basemapLabels = false;
    MapView::CoordinateGrid m_grid;
    std::optional<std::pair<OsmAnd::PointI, OsmAnd::PointI>> m_rulerPoints;
    MapView::RulerDisplay m_reportedRuler;
    bool m_rulerFromTwoFingers = false;
    uint m_rulerRevision = 0;
    std::shared_ptr<OsmAnd::GridMarksProvider> m_gridMarks;
    bool m_gridPending = false;
    std::shared_ptr<OsmAnd::ObfMapObjectsProvider> m_mapObjects;
    std::shared_ptr<OsmAnd::OnlineRasterMapLayerProvider> m_onlineTiles;
    MapView::MapSource m_mapSource = MapView::OfflineVector;
    std::array<std::shared_ptr<LocalRasterSource>, MapView::UnderlayRaster + 1> m_localRasterSources;
    std::array<std::shared_ptr<OsmAnd::OnlineRasterMapLayerProvider>, MapView::UnderlayRaster + 1> m_onlineRasterSources;
    MapView::RasterLayers m_rasterLayers;
    bool m_rasterPending = false;
    MapView::TerrainMode m_terrainMode = MapView::NoTerrain;
    QStringList m_terrainPaletteFiles;
    quint64 m_terrainPaletteRevision = 0;
    QList<QUrl> m_terrainFiles;
    int m_terrainOpacity = 100;
    int m_terrainMinimumZoom = MapView::TerrainMinimumZoom;
    int m_terrainMaximumZoom = MapView::TerrainDefaultMaximumZoom;
    bool m_terrainPending = false;
    bool m_terrainSourcesChanged = false;
    std::unique_ptr<QTemporaryDir> m_terrainPalettes;
    std::shared_ptr<OsmAnd::GeoTiffCollection> m_terrainCollection;
    QHash<MapView::TerrainMode, std::shared_ptr<OsmAnd::IRasterMapLayerProvider>> m_terrainProviders;
    WeatherForecast::Layer m_weather;
    std::shared_ptr<OsmAnd::MapObjectsSymbolsProvider> m_weatherContourSymbols;
    bool m_weatherPending = false;
    std::optional<bool> m_reportedAvailability;
    QList<QList<QPointF>> m_measurementPaths;
    QList<QPointF> m_measurementPoints;
    int m_measurementSelection = -1;
    bool m_measurementPending = false;
    std::shared_ptr<OsmAnd::VectorLinesCollection> m_measurementLines;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_measurementPins;
    bool m_night = false;
    QStringList m_renderOptions;
    QVariantMap m_renderAttributes;
    RouteLayers m_routeLayers;
    int m_contourZoom = 0;
    std::shared_ptr<const OsmAnd::IObfsCollection> m_collection;
    std::shared_ptr<OsmAnd::AmenitySymbolsProvider> m_poiSymbols;
    std::shared_ptr<OsmAnd::TransportStopSymbolsProvider> m_stopOverlay;
    bool m_stopOverlayPending = false;
    QStringList m_poiCategories;
    QList<MapSearch::PoiQuery> m_poiQueries;
    quint64 m_poiFilterRevision = 0;
    bool m_showPoiLabels = false;
    QStringList m_wikipediaLanguages;
    bool m_poiPending = false;
    bool m_stylePending = false;
    std::shared_ptr<OsmAnd::MapObjectsSymbolsProvider> m_symbols;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_markers;
    std::shared_ptr<OsmAnd::MapMarker> m_placeMarker;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_locationMarkers;
    std::shared_ptr<OsmAnd::MapMarker> m_locationMarker;
    bool m_locationSnapped = false;
    int m_radiusOption = LocationRadius::Both;
    bool m_radiusMoving = false;
    LocationRadius::BearingState m_radiusBearing;
    QGeoPositionInfo m_fix;
    bool m_fixPending = false;
    std::shared_ptr<OsmAnd::VectorLinesCollection> m_routeLines;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_transitStops;
    QList<QPointF> m_route;
    QList<RouteProvider::TransitLeg> m_transitLegs;
    quint64 m_routeRevision = 0;
    bool m_routePending = false;
    int m_routeZoom = 0;
    std::shared_ptr<const OsmAnd::IFavoriteLocationsCollection> m_favoriteLocations;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_favoritePins;
    bool m_favoritesPending = false;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_mapMarkers;
    QList<MapMarkers::Marker> m_mapMarkerItems;
    bool m_mapMarkersPending = false;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_notePins;
    QList<OsmNotes::Pin> m_noteItems;
    quint64 m_notesRevision = 0;
    bool m_notesPending = false;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_mediaPins;
    QList<MediaNotes::Pin> m_mediaItems;
    quint64 m_mediaNotesRevision = 0;
    std::shared_ptr<OsmAnd::PolygonsCollection> m_downloadedRegionPolygons;
    QList<MapDownloads::DownloadedRegion> m_downloadedRegionItems;
    quint64 m_downloadedRegionsRevision = 0;
    bool m_downloadedRegionsPending = false;
    bool m_mediaPending = false;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_aisPins;
    QList<AisReceiver::MapTarget> m_aisItems, m_aisRendered;
    quint64 m_aisRevision = 0;
    bool m_aisPending = false;
    QPointF m_aisCenter;
    float m_aisZoom = -1, m_aisAzimuth = 0;
    ImageryOverlay m_panoramax{Panoramax::SequenceZoom, Panoramax::PictureZoom, 0xff54278f};
    ImageryOverlay m_mapillary{Mapillary::SequenceZoom, Mapillary::ImageDisplayZoom, 0xff05cb63};
    int m_boundsMinimumZoom = std::numeric_limits<int>::max();
    int m_reportedBoundsMinimumZoom = std::numeric_limits<int>::max();
    float m_viewportElevation = 90;
    QSize m_viewportSize;
    std::shared_ptr<OsmAnd::VectorLinesCollection> m_trackLines;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_trackEndpoints;
    int m_trackZoom = -1;
    QList<Tracks::Segment> m_tracks;
    quint64 m_tracksRevision = 0;
    bool m_tracksPending = false;
    std::shared_ptr<OsmAnd::MapMarkersCollection> m_waypointPins;
    QList<Tracks::WaypointPin> m_trackWaypoints;
    quint64 m_trackWaypointsRevision = 0;
    bool m_trackWaypointsPending = false;
    QList<MapView::Input> m_inputs;
    QSizeF m_logicalSize;
    QStringList m_files;
    QString m_mapName;
    uint m_generation = 0;
    bool m_openPending = false;
    bool m_discardPrevious = false;
    qreal m_scale = 1;
    QPointF m_center;
    float m_zoom = 0;
    double m_viewportMetersPerPixel = 0;
    QPointF m_restoreCenter;
    float m_restoreZoom = 0;
    float m_gestureZoom = 0;
    float m_gestureAzimuth = 0;
    float m_azimuth = 0;
    float m_initialAzimuth = 0;
    float m_initialElevation = 90;
    MapView::Orientation m_orientation = MapView::ManualRotation;
    quint64 m_orientationRevision = 0;
    bool m_pinchZooming = false;
    bool m_pinchRotating = false;
    std::optional<OsmAnd::PointI> m_anchor;
    std::optional<float> m_autoZoomTarget;
    QElapsedTimer m_autoZoomFrame;
};

MapView::MapView(QQuickItem *parent) : QQuickFramebufferObject(parent)
{
    connect(&m_search, &MapSearch::categoriesChanged, this, [this] {
        ++m_poiFilterRevision;
        update();
    });
    m_frameRateTimer.setInterval(1000);
    connect(&m_frameRateTimer, &QTimer::timeout, this, [this] {
        const auto elapsed = m_frameRateSample.restart();
        const auto frames = m_renderedFrames->exchange(0, std::memory_order_relaxed);
        const double rate = elapsed > 0 ? qRound(10000.0 * frames / elapsed) / 10.0 : 0.0;
        if (rate == m_framesPerSecond)
            return;
        m_framesPerSecond = rate;
        emit framesPerSecondChanged();
    });
    connect(this, &MapView::mapAppearanceChanged, this, &MapView::routeLayerChoicesChanged);
    connect(this, &MapView::mapStylesChanged, this, &MapView::routeLayerChoicesChanged);
    connect(this, &MapView::mapAppearanceChanged, this, &MapView::renderAttributeGroupsChanged);
    connect(this, &MapView::mapStylesChanged, this, [this] {
        m_attributeGroupsStyle.clear();
        emit renderAttributeGroupsChanged();
    });
    setMirrorVertically(true);
    m_autoFollowTimer.setParent(this);
    m_autoFollowTimer.setObjectName(QStringLiteral("autoFollowTimer"));
    m_autoFollowTimer.setSingleShot(true);
    connect(&m_autoFollowTimer, &QTimer::timeout, this, [this] {
        if (!m_location || m_location->following() || !m_routePlanner.guiding()
            || m_routePlanner.autoFollowDelay() == 0)
            return;
        if (m_gestureActive) {
            m_autoFollowTimer.start(m_routePlanner.autoFollowDelay() * 1000);
            return;
        }
        m_location->recenter();
    });
    connect(&m_routePlanner, &RoutePlanner::autoFollowDelayChanged, this, [this] {
        if (m_autoFollowTimer.isActive()) {
            m_autoFollowTimer.stop();
            if (m_routePlanner.guiding() && m_routePlanner.autoFollowDelay() > 0)
                m_autoFollowTimer.start(m_routePlanner.autoFollowDelay() * 1000);
        }
    });
    m_rulerTimer.setSingleShot(true);
    m_rulerTimer.setInterval(4000);
    connect(&m_rulerTimer, &QTimer::timeout, this, &MapView::clearRuler);
    connect(&m_linkedRoadWorker, &QFutureWatcherBase::finished, this, [this] {
        if (!m_discardLinkedRoad)
            m_linkedRoad = m_linkedRoadWorker.result();
        refreshLinkedSpeedLimit();
    });
    connect(&m_routePlanner, &RoutePlanner::profileChanged, this, &MapView::resetLinkedRoad);
    connect(&m_routePlanner, &RoutePlanner::autoZoomScaleChanged, this, &MapView::resetAutoZoom);
    connect(&m_routePlanner, &RoutePlanner::snapToRoadChanged, this, [this] {
        if (m_location && m_location->following() && m_location->fix().isValid()) {
            const auto coordinate = m_routePlanner.displayPosition(m_location->fix()).coordinate();
            m_inputs.append(Input{Input::CenterOnLocation, {coordinate.longitude(), coordinate.latitude()}, 0});
        }
        update();
    });
    connect(&m_routePlanner, &RoutePlanner::alwaysShowSpeedLimitChanged, this, &MapView::refreshLinkedSpeedLimit);
    connect(&m_routePlanner, &RoutePlanner::unitsChanged, this, &MapView::refreshLinkedSpeedLimit);
    connect(&m_routePlanner, &RoutePlanner::navigationChanged, this, &MapView::refreshLinkedSpeedLimit);
    connect(&m_routePlanner, &RoutePlanner::guidanceChanged, this, &MapView::refreshLinkedSpeedLimit);
    connect(&m_routePlanner, &RoutePlanner::gpsLocationLost, this, [this] {
        if (m_location)
            m_location->clearLostFix();
    });
    connect(&m_routePlanner, &RoutePlanner::routeChanged, this, [this] {
        stopTunnelEstimate();
        if (m_transitLineIsLeg)
            clearTransitLine();
        ++m_routeRevision;
        m_navigationZoom.clearManeuver();
        update();
    });
    connect(&m_routePlanner, &RoutePlanner::guidanceStarted, this, [this] {
        if (!m_location)
            return;
        if (m_gpxSimulationActive)
            return;
        if (m_simulateNavigation) {
            m_routePlanner.setSimulatedNavigation(true);
            const auto edgeSpeeds = m_simulationMode == Realistic ? m_routePlanner.simulationSpeeds() : QList<double>();
            m_simulation.start(m_routePlanner.points(), RouteSimulation::Mode(m_simulationMode),
                               m_simulationSpeed, edgeSpeeds, m_routePlanner.simulationTrafficLights());
            m_location->beginSimulation();
            m_simulationTimer.start();
            advanceSimulation();
        } else {
            m_routePlanner.updatePosition(m_location->fix());
            if (RoutePlanner::isRoutingFixAccurate(m_location->fix()))
                startTunnelEstimate();
            m_location->recenter();
        }
    });
    connect(&m_routePlanner, &RoutePlanner::guidanceChanged, this, [this] {
        m_navigationZoom.clearManeuver();
        if (!m_routePlanner.guiding()) {
            m_autoFollowTimer.stop();
            stopTunnelEstimate();
            if (!m_gpxSimulationActive && m_routePlanner.guidancePaused()) {
                m_simulationPaused = m_simulationTimer.isActive();
                m_simulationTimer.stop();
            } else if (!m_gpxSimulationActive) {
                stopSimulation();
            }
        }
        refreshLinkedSpeedLimit();
        update();
    });
    connect(&m_routePlanner, &RoutePlanner::guidanceResumed, this, [this] {
        if (m_simulationPaused) {
            m_simulationPaused = false;
            m_simulationTimer.start();
        } else if (m_location) {
            if (RoutePlanner::isRoutingFixAccurate(m_location->fix()))
                startTunnelEstimate();
            m_location->recenter();
        }
    });
    connect(&m_routePlanner, &RoutePlanner::guidanceRouteChanged, this, [this] {
        if (m_gpxSimulationActive || (!m_simulationTimer.isActive() && !m_simulationPaused))
            return;
        const auto edgeSpeeds = m_simulationMode == Realistic ? m_routePlanner.simulationSpeeds() : QList<double>();
        m_simulation.start(m_routePlanner.points(), RouteSimulation::Mode(m_simulationMode),
                           m_simulationSpeed, edgeSpeeds, m_routePlanner.simulationTrafficLights());
    });
    m_simulationTimer.setInterval(RouteSimulation::intervalMs);
    connect(&m_simulationTimer, &QTimer::timeout, this, &MapView::advanceSimulation);
    m_tunnelTimer.setSingleShot(true);
    connect(&m_tunnelTimer, &QTimer::timeout, this, &MapView::advanceTunnelEstimate);
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &MapView::refreshPalette);
    qApp->installEventFilter(this);
    m_paletteTimer.setInterval(60000);
    connect(&m_paletteTimer, &QTimer::timeout, this, &MapView::refreshPalette);
    connect(&m_lightSensor, &QLightSensor::readingChanged, this, &MapView::readAmbientLight);
    connect(&m_lightSensor, &QLightSensor::availableSensorsChanged, this, [this] {
        if (effectivePalette() == LightSensor && !m_lightSensor.isActive() && lightSensorAvailable())
            m_lightSensor.start();
        emit lightSensorAvailabilityChanged();
    });
    connect(&m_compass, &QCompass::readingChanged, this, [this] {
        if (!m_compass.reading())
            return;
        const auto angle = m_compass.reading()->azimuth();
        updateCompassHeading(angle);
        if (m_orientation != CompassDirection || !automaticRotationAllowed())
            return;
        if (std::isfinite(angle) && std::abs(std::remainder(angle - m_requestedAzimuth, 360.0)) > 5)
            rotateTo(angle);
    });
    connect(&m_compass, &QCompass::sensorError, this, [this](int) {
        updateCompassHeading(std::numeric_limits<double>::quiet_NaN());
    });
    connect(&m_compass, &QCompass::activeChanged, this, [this] {
        if (!m_compass.isActive())
            updateCompassHeading(std::numeric_limits<double>::quiet_NaN());
    });
}

MapView::~MapView()
{
    cancelWikipediaLookup();
    m_linkedRoadWorker.waitForFinished();
    for (auto *watcher : std::as_const(m_wikipediaWorkers))
        watcher->waitForFinished();
    for (auto *watcher : std::as_const(m_stopWorkers))
        watcher->waitForFinished();
    if (m_location)
        disconnect(m_location, nullptr, this, nullptr);
    stopSimulation();
}

QQuickFramebufferObject::Renderer *MapView::createRenderer() const
{
    return new MapViewRenderer(const_cast<MapView *>(this));
}

QString MapView::mapName() const
{
    return m_mapName;
}

bool MapView::mapAvailable() const
{
    return m_mapAvailable;
}

MapView::MapSource MapView::mapSource() const
{
    return m_mapSource;
}

void MapView::setMapSource(MapSource source)
{
    if (source < OfflineVector || source > OnlineRaster
        || (source == LocalRaster && !m_localRasterSources[BaseRaster])
        || (source == OnlineRaster && !m_onlineRasterSources[BaseRaster]))
        return;
    if (source != LocalRaster && m_suspendedPluginBaseActive) {
        m_suspendedPluginBaseActive = false;
        m_suspendedPluginRasterIdentities[BaseRaster] = QUrl();
        emit suspendedPluginRasterSourcesChanged();
    }
    if (source == m_mapSource)
        return;
    m_mapSource = source;
    if (source == LocalRaster && !m_mapAvailable && !mapsLoading() && m_restoreZoom <= 0) {
        const auto &raster = m_localRasterSources[BaseRaster];
        if (raster->initialZoom() > 0)
            restoreMaps(requestedMaps(), raster->center(), raster->initialZoom());
        else
            restoreMaps(requestedMaps(), m_center, m_zoom > 0 ? m_zoom : std::max(1, int(raster->getMinZoom())));
    }
    update();
    emit mapSourceChanged();
}

void MapView::setRasterLayersEnabled(bool enabled)
{
    if (m_rasterLayersEnabled == enabled)
        return;
    m_rasterLayersEnabled = enabled;
    update();
    emit rasterLayersEnabledChanged();
}

QString MapView::localBaseTitle() const
{
    const auto &source = m_localRasterSources[BaseRaster];
    return source ? source->title() : QString();
}

QString MapView::localOverlayTitle() const
{
    const auto &source = m_localRasterSources[OverlayRaster];
    return source ? source->title() : QString();
}

QString MapView::localUnderlayTitle() const
{
    const auto &source = m_localRasterSources[UnderlayRaster];
    return source ? source->title() : QString();
}

QUrl MapView::localRasterSource(RasterRole role) const
{
    if (role < BaseRaster || role > UnderlayRaster || !m_localRasterSources[role])
        return {};
    return m_localRasterIdentities[role];
}

bool MapView::setLocalRasterSource(RasterRole role, const QUrl &path)
{
    if (role < BaseRaster || role > UnderlayRaster)
        return false;
    QString file = path.toLocalFile();
    if (!path.isEmpty() && !path.isLocalFile()) {
        for (const auto &row : pluginRasterSources()) {
            const auto entry = row.toMap();
            if (entry.value(QStringLiteral("url")).toUrl() == path) {
                file = entry.value(QStringLiteral("path")).toString();
                break;
            }
        }
        if (file.isEmpty())
            return false;
    }
    auto source = path.isEmpty() ? nullptr : LocalRasterSource::open(file);
    if (!path.isEmpty() && !source)
        return false;
    if (!m_suspendedPluginRasterIdentities[role].isEmpty()) {
        m_suspendedPluginRasterIdentities[role] = QUrl();
        if (role == BaseRaster)
            m_suspendedPluginBaseActive = false;
        emit suspendedPluginRasterSourcesChanged();
    }
    const bool clearOnline = role != BaseRaster && m_onlineRasterSources[role];
    if (clearOnline) {
        m_onlineRasterSources[role].reset();
        m_onlineRasterNames[role].clear();
    }
    m_localRasterSources[role] = std::move(source);
    m_localRasterIdentities[role] = path;
    if (role == BaseRaster && path.isEmpty() && m_mapSource == LocalRaster)
        setMapSource(OfflineVector);
    update();
    emit localRasterSourcesChanged();
    if (clearOnline)
        emit onlineRasterSourcesChanged();
    return true;
}

QVariantList MapView::pluginRasterSources() const
{
    QVariantList result;
    for (const auto &sources : m_pluginRasterSources)
        result.append(sources);
    return result;
}

QUrl MapView::suspendedPluginRasterSource(RasterRole role) const
{
    return role >= BaseRaster && role <= UnderlayRaster ? m_suspendedPluginRasterIdentities[role] : QUrl();
}

bool MapView::suspendedPluginBaseActive() const
{
    return m_suspendedPluginBaseActive;
}

void MapView::restoreSuspendedPluginRasterSource(RasterRole role, const QUrl &url, bool baseActive)
{
    if (role < BaseRaster || role > UnderlayRaster || url.scheme() != QStringLiteral("plugin-raster"))
        return;
    m_suspendedPluginRasterIdentities[role] = url;
    if (role == BaseRaster)
        m_suspendedPluginBaseActive = baseActive;
    for (const auto &entry : pluginRasterSources()) {
        if (entry.toMap().value(QStringLiteral("url")).toUrl() == url) {
            if (setLocalRasterSource(role, url) && role == BaseRaster && baseActive)
                setMapSource(LocalRaster);
            return;
        }
    }
}

void MapView::setPluginRasterSources(const QString &owner, const QVariantList &sources)
{
    const auto previous = m_pluginRasterSources.take(owner);
    for (const auto &entry : previous) {
        const auto id = entry.toMap().value(QStringLiteral("url")).toUrl();
        for (auto role : {BaseRaster, OverlayRaster, UnderlayRaster}) {
            if (m_localRasterIdentities[role] == id) {
                const bool active = role == BaseRaster && m_mapSource == LocalRaster;
                setLocalRasterSource(role, {});
                m_suspendedPluginRasterIdentities[role] = id;
                if (active)
                    m_suspendedPluginBaseActive = true;
                emit suspendedPluginRasterSourcesChanged();
            }
        }
    }
    if (!sources.isEmpty())
        m_pluginRasterSources.insert(owner, sources);
    for (auto role : {BaseRaster, OverlayRaster, UnderlayRaster}) {
        const auto id = m_suspendedPluginRasterIdentities[role];
        if (id.isEmpty())
            continue;
        const bool available = std::any_of(sources.cbegin(), sources.cend(), [&id](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("url")).toUrl() == id;
        });
        const bool restoreBase = role == BaseRaster && m_suspendedPluginBaseActive;
        if (available && setLocalRasterSource(role, id) && restoreBase) {
            setMapSource(LocalRaster);
            m_suspendedPluginBaseActive = false;
        }
    }
}

void MapView::discardMissingPluginRasterSources(const QString &owner)
{
    const auto sources = m_pluginRasterSources.value(owner);
    bool changed = false;
    for (auto role : {BaseRaster, OverlayRaster, UnderlayRaster}) {
        const auto id = m_suspendedPluginRasterIdentities[role];
        if (id.scheme() != QStringLiteral("plugin-raster") || !id.path().startsWith(owner + u'/'))
            continue;
        const bool available = std::any_of(sources.cbegin(), sources.cend(), [&id](const QVariant &entry) {
            return entry.toMap().value(QStringLiteral("url")).toUrl() == id;
        });
        if (!available) {
            m_suspendedPluginRasterIdentities[role] = QUrl();
            if (role == BaseRaster)
                m_suspendedPluginBaseActive = false;
            changed = true;
        }
    }
    if (changed)
        emit suspendedPluginRasterSourcesChanged();
}

QString MapView::onlineBaseTitle() const
{
    const auto &source = m_onlineRasterSources[BaseRaster];
    return source ? source->name : QString();
}

QString MapView::onlineOverlayTitle() const
{
    const auto &source = m_onlineRasterSources[OverlayRaster];
    return source ? source->name : QString();
}

QString MapView::onlineUnderlayTitle() const
{
    const auto &source = m_onlineRasterSources[UnderlayRaster];
    return source ? source->name : QString();
}

QString MapView::onlineRasterSource(RasterRole role) const
{
    return role >= BaseRaster && role <= UnderlayRaster ? m_onlineRasterNames[role] : QString();
}

bool MapView::setOnlineRasterSource(RasterRole role, OnlineRasterSources *catalog, const QString &name)
{
    if (role < BaseRaster || role > UnderlayRaster || (!name.isEmpty() && !catalog))
        return false;
    auto source = name.isEmpty() ? nullptr : catalog->provider(name);
    if (!name.isEmpty() && !source)
        return false;
    const bool clearLocal = role != BaseRaster && source && m_localRasterSources[role];
    if (clearLocal) {
        m_localRasterSources[role].reset();
        m_localRasterIdentities[role] = QUrl();
    }
    if (source && !m_suspendedPluginRasterIdentities[role].isEmpty()) {
        m_suspendedPluginRasterIdentities[role] = QUrl();
        if (role == BaseRaster)
            m_suspendedPluginBaseActive = false;
        emit suspendedPluginRasterSourcesChanged();
    }
    m_onlineRasterSources[role] = std::move(source);
    m_onlineRasterNames[role] = name;
    if (role == BaseRaster && name.isEmpty() && m_mapSource == OnlineRaster)
        setMapSource(OfflineVector);
    update();
    if (clearLocal)
        emit localRasterSourcesChanged();
    emit onlineRasterSourcesChanged();
    return true;
}

void MapView::setRasterLayers(const RasterLayers &layers)
{
    if (layers == m_rasterLayers)
        return;
    m_rasterLayers = layers;
    update();
    emit rasterLayersChanged();
}

void MapView::setRasterOverlay(bool enabled)
{
    auto layers = m_rasterLayers;
    layers.overlay = enabled;
    setRasterLayers(layers);
}

void MapView::setRasterUnderlay(bool enabled)
{
    auto layers = m_rasterLayers;
    layers.underlay = enabled;
    setRasterLayers(layers);
    if (enabled && !m_mapAvailable && !mapsLoading() && m_restoreZoom <= 0) {
        if (const auto &underlay = m_localRasterSources[UnderlayRaster]) {
            if (underlay->initialZoom() > 0)
                restoreMaps(requestedMaps(), underlay->center(), underlay->initialZoom());
            else
                restoreMaps(requestedMaps(), m_center, m_zoom > 0 ? m_zoom : std::max(1, int(underlay->getMinZoom())));
        }
    }
}

void MapView::setOverlayOpacity(int opacity)
{
    auto layers = m_rasterLayers;
    layers.overlayOpacity = std::clamp(opacity, 0, 255);
    setRasterLayers(layers);
}

void MapView::setVectorOpacity(int opacity)
{
    auto layers = m_rasterLayers;
    layers.vectorOpacity = std::clamp(opacity, 0, 255);
    setRasterLayers(layers);
}

void MapView::setUnderlayPolygons(bool enabled)
{
    auto layers = m_rasterLayers;
    layers.showPolygons = enabled;
    setRasterLayers(layers);
}

QString MapView::error() const
{
    return m_error;
}

QList<QUrl> MapView::openedMaps() const
{
    return m_openedMaps;
}

bool MapView::hasDepthMaps() const
{
    return std::any_of(m_openedMaps.cbegin(), m_openedMaps.cend(), [](const QUrl &map) {
        return map.fileName().endsWith(QLatin1String(".depth.obf"), Qt::CaseInsensitive);
    });
}

QPointF MapView::center() const
{
    return m_center;
}

QPointF MapView::markerSortReference() const
{
    if (m_location && m_location->following()) {
        const auto coordinate = m_location->fix().coordinate();
        if (coordinate.isValid())
            return {coordinate.longitude(), coordinate.latitude()};
    }
    return center();
}

void MapView::setMeasureFrameRate(bool enabled)
{
    if (measureFrameRate() == enabled)
        return;
    if (enabled) {
        m_renderedFrames = std::make_shared<std::atomic_uint>(0);
        m_frameRateSample.start();
        m_frameRateTimer.start();
    } else {
        m_frameRateTimer.stop();
        m_renderedFrames.reset();
        if (std::exchange(m_framesPerSecond, 0.0) != 0)
            emit framesPerSecondChanged();
    }
    update();
    emit measureFrameRateChanged();
}

void MapView::setMeasureCameraDistances(bool enabled)
{
    if (m_measureCameraDistances == enabled)
        return;
    m_measureCameraDistances = enabled;
    ++m_cameraDistanceRevision;
    if (!enabled)
        reportCameraDistances(0, 0);
    update();
    emit measureCameraDistancesChanged();
}

void MapView::reportCameraDistances(double cameraDistance, double targetDistance)
{
    if (m_cameraDistance == cameraDistance && m_targetDistance == targetDistance)
        return;
    m_cameraDistance = cameraDistance;
    m_targetDistance = targetDistance;
    emit cameraDistancesChanged();
}

float MapView::zoom() const
{
    return m_zoom;
}

MapSearch *MapView::search()
{
    return &m_search;
}

RoutePlanner *MapView::routePlanner()
{
    return &m_routePlanner;
}

Favorites *MapView::favorites() const
{
    return m_favorites;
}

void MapView::setFavorites(Favorites *favorites)
{
    if (m_favorites == favorites)
        return;
    if (m_favorites)
        disconnect(m_favorites, nullptr, this, nullptr);
    m_favorites = favorites;
    m_search.setFavorites(favorites);
    if (m_favorites) {
        connect(m_favorites, &Favorites::locationsChanged, this, &MapView::refreshFavoriteLocations);
        connect(m_favorites, &QObject::destroyed, this, [this] {
            refreshFavoriteLocations();
            emit favoritesChanged();
        });
    }
    refreshFavoriteLocations();
    emit favoritesChanged();
}

void MapView::refreshFavoriteLocations()
{
    m_favoriteLocations = m_favorites ? m_favorites->mapLocations(m_showParking, m_showFavorites) : nullptr;
    update();
}

void MapView::setShowFavorites(bool show)
{
    if (m_showFavorites == show)
        return;
    m_showFavorites = show;
    refreshFavoriteLocations();
    emit showFavoritesChanged();
}

void MapView::setShowParking(bool show)
{
    if (m_showParking == show)
        return;
    m_showParking = show;
    refreshFavoriteLocations();
    emit showParkingChanged();
}

MapMarkers *MapView::markers() const
{
    return m_markers;
}

void MapView::setMarkers(MapMarkers *markers)
{
    if (m_markers == markers)
        return;
    if (m_markers)
        disconnect(m_markers, nullptr, this, nullptr);
    m_markers = markers;
    if (m_markers) {
        connect(m_markers, &MapMarkers::modelReset, this, [this] { update(); });
        connect(m_markers, &QObject::destroyed, this, [this] {
            update();
            emit markersChanged();
        });
    }
    update();
    emit markersChanged();
}

Tracks *MapView::tracks() const
{
    return m_tracks;
}

void MapView::setTracks(Tracks *tracks)
{
    if (m_tracks == tracks)
        return;
    if (m_tracks)
        disconnect(m_tracks, nullptr, this, nullptr);
    m_tracks = tracks;
    if (m_tracks) {
        m_tracks->setMapCollection(m_collection);
        connect(m_tracks, &Tracks::visibilityChanged, this, &MapView::refreshTracks);
        connect(m_tracks, &Tracks::visibilityChanged, this, &MapView::refreshTrackWaypoints);
        connect(m_tracks, &Tracks::waypointsChanged, this, &MapView::refreshTrackWaypoints);
        connect(m_tracks, &Tracks::tracksRelocated, this, &MapView::refreshTrackWaypoints);
        connect(m_tracks, &QObject::destroyed, this, [this] {
            refreshTracks();
            refreshTrackWaypoints();
            emit tracksChanged();
        });
    }
    refreshTracks();
    refreshTrackWaypoints();
    emit tracksChanged();
}

void MapView::refreshTracks()
{
    ++m_tracksRevision;
    update();
}

void MapView::refreshTrackWaypoints()
{
    ++m_trackWaypointsRevision;
    update();
}

MapView::Palette MapView::palette() const
{
    return m_palette;
}

void MapView::setPalette(Palette palette)
{
    if (m_palette == palette || palette < Day || palette > LightSensor)
        return;
    m_palette = palette;
    updatePaletteMode();
    emit paletteChanged();
}

void MapView::toggleDayNight()
{
    setPalette(m_night ? Day : Night);
}

void MapView::previewMapMode(int mode)
{
    if (mode < Day || mode > LightSensor || m_previewPalette == mode)
        return;
    m_previewPalette = mode;
    updatePaletteMode();
}

void MapView::endMapModePreview()
{
    if (m_previewPalette < 0)
        return;
    m_previewPalette = -1;
    updatePaletteMode();
}

void MapView::updatePaletteMode()
{
    const auto palette = effectivePalette();
    if (palette == Automatic)
        m_paletteTimer.start();
    else
        m_paletteTimer.stop();
    if (palette == LightSensor && lightSensorAvailable()) {
        m_ambientPaletteChanged.invalidate();
        m_lightSensor.start();
    } else {
        m_lightSensor.stop();
        m_ambientNight = false;
    }
    refreshPalette();
}

bool MapView::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == qApp && event->type() == QEvent::DynamicPropertyChange
        && static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == EffectiveColorScheme::propertyName)
        refreshPalette();
    return QQuickFramebufferObject::eventFilter(watched, event);
}

void MapView::refreshPalette()
{
    const auto palette = effectivePalette();
    bool night = palette == Night
        || (palette == LightSensor && m_ambientNight)
        || (palette == AppTheme && EffectiveColorScheme::current() == Qt::ColorScheme::Dark);
    if (palette == Automatic) {
        auto coordinate = m_location ? m_location->deviceCoordinate() : QGeoCoordinate();
        if (!coordinate.isValid() && m_mapAvailable)
            coordinate = QGeoCoordinate(m_center.y(), m_center.x());
        night = !SunriseSunset::isDaytime(coordinate, QDateTime::currentDateTimeUtc()).value_or(true);
    }
    if (m_night == night)
        return;
    m_night = night;
    emit nightColorsChanged();
    update();
}

void MapView::readAmbientLight()
{
    if (effectivePalette() != LightSensor || !m_lightSensor.reading())
        return;
    const auto lux = m_lightSensor.reading()->lux();
    if (!std::isfinite(lux) || lux < 0)
        return;
    const bool night = lux <= 100;
    if (night == m_ambientNight || (m_ambientPaletteChanged.isValid() && m_ambientPaletteChanged.elapsed() <= 10000))
        return;
    m_ambientNight = night;
    m_ambientPaletteChanged.start();
    refreshPalette();
}

QStringList MapView::renderOptions() const
{
    return m_renderOptions;
}

void MapView::setRenderOptions(const QStringList &options)
{
    auto attributes = options;
    // The palette is the sole source of nightMode.
    attributes.removeAll(QStringLiteral("nightMode"));
    attributes.removeAll(QStringLiteral("contourLines"));
    attributes.removeDuplicates();
    attributes.sort();
    if (m_renderOptions == attributes)
        return;
    m_renderOptions = std::move(attributes);
    emit renderOptionsChanged();
    emit renderAttributesChanged();
    update();
}

void MapView::setRenderOption(const QString &attribute, bool enabled)
{
    auto options = m_renderOptions;
    if (enabled)
        options.append(attribute);
    else
        options.removeAll(attribute);
    setRenderOptions(options);
}

QVariantMap MapView::renderAttributeGroups() const
{
    const auto name = mapStyle();
    if (m_attributeGroupsStyle == name)
        return m_attributeGroups;

    const auto style = resolvedStyle();
    if (!style)
        return {};
    m_attributeGroups = {
        {QStringLiteral("details"), MapRenderAttributes::choices(*style, QStringLiteral("details"))},
        {QStringLiteral("hide"), MapRenderAttributes::choices(*style, QStringLiteral("hide"))},
        {QStringLiteral("depth"), MapRenderAttributes::choices(*style, QStringLiteral("depth"))},
        {QStringLiteral("transport"), MapRenderAttributes::choices(*style, QStringLiteral("transport"))},
        {QStringLiteral("other"), MapRenderAttributes::choices(*style, QStringLiteral("other"))}
    };
    m_attributeGroupsStyle = name;
    return m_attributeGroups;
}

QVariantMap MapView::renderAttributes() const
{
    QVariantMap attributes;
    for (const auto &option : m_renderOptions)
        attributes.insert(option, QStringLiteral("true"));
    for (auto it = m_renderAttributes.cbegin(); it != m_renderAttributes.cend(); ++it)
        attributes.insert(it.key(), it.value());
    return attributes;
}

void MapView::restoreRenderAttributes(const QVariantMap &attributes)
{
    if (m_renderAttributes == attributes)
        return;
    m_renderAttributes = attributes;
    emit renderAttributesChanged();
    update();
}

bool MapView::setRenderAttribute(const QString &id, const QString &value)
{
    const auto style = resolvedStyle();
    auto attributes = m_renderAttributes;
    if (!style || !MapRenderAttributes::setValue(attributes, *style, id, value,
            m_renderOptions.contains(QStringLiteral("streetLighting"))))
        return false;
    restoreRenderAttributes(attributes);
    emit renderAttributesApplied();
    return true;
}

void MapView::setMapStyleDirectory(const QString &directory)
{
    m_styles.load(directory);
    if (!m_styles.contains(m_appearance.style))
        setMapAppearance(QStringLiteral("default"), m_appearance.magnifier, m_appearance.textScale);
    emit mapStylesChanged();
    update();
}

bool MapView::setPluginMapStyles(const QString &owner, const QMap<QString, QByteArray> &files, QString &error)
{
    if (!m_styles.setPluginStyles(owner, files, error))
        return false;
    if (!m_styles.contains(m_appearance.style))
        setMapAppearance(QStringLiteral("default"), m_appearance.magnifier, m_appearance.textScale);
    emit mapStylesChanged();
    update();
    return true;
}

bool MapView::validatePluginMapStyles(const QString &owner, const QMap<QString, QByteArray> &files, QString &error) const
{
    auto candidate = m_styles;
    return candidate.setPluginStyles(owner, files, error);
}

QString MapView::importMapStyle(const QUrl &file)
{
    QString error;
    const auto id = m_styles.importFile(file, error);
    setMapStyleError(std::move(error));
    if (!id.isEmpty()) {
        emit mapStylesChanged();
        update();
    }
    return id;
}

bool MapView::isExternalMapStyle(const QString &id) const
{
    return m_styles.isExternal(id);
}

bool MapView::removeMapStyle(const QString &id)
{
    QString error;
    const bool removed = m_styles.remove(id, error);
    setMapStyleError(std::move(error));
    if (!removed)
        return false;
    if (m_appearance.style == id)
        setMapAppearance(QStringLiteral("default"), m_appearance.magnifier, m_appearance.textScale);
    emit mapStylesChanged();
    update();
    return true;
}

void MapView::setMapStyleError(QString error)
{
    if (m_mapStyleError == error)
        return;
    m_mapStyleError = std::move(error);
    emit mapStyleErrorChanged();
}

void MapView::restoreMapLabelPreferences(const MapLabelPreferences &labels, bool transliterationConfigured)
{
    if (m_labels == labels && m_transliterationConfigured == transliterationConfigured)
        return;
    m_labels = labels;
    m_transliterationConfigured = transliterationConfigured;
    emit mapLabelPreferencesChanged();
    update();
}

bool MapView::setMapLabelPreferences(const QString &language, bool transliterate, bool showLocal)
{
    if (!MapLabelPreferences::supports(language))
        return false;
    restoreMapLabelPreferences({language, !language.isEmpty() && transliterate,
                                !language.isEmpty() && showLocal}, true);
    emit mapLabelPreferencesApplied();
    return true;
}

std::shared_ptr<const OsmAnd::IMapStyle> MapView::resolvedStyle() const
{
    const auto collection = m_styles.collection();
    static const auto bundled = MapStyles::bundled();
    return (collection ? collection : bundled)->getResolvedStyleByName(mapStyle());
}

QVariantList MapView::routeLayerChoices() const
{
    const auto style = resolvedStyle();
    return style ? RouteLayers::choices(*style) : QVariantList{};
}

QVariantList MapView::routeClassChoices() const
{
    const auto style = resolvedStyle();
    return style ? RouteLayers::classChoices(*style) : QVariantList{};
}

bool MapView::setRouteClassEnabled(const QString &id, bool enabled)
{
    const auto style = resolvedStyle();
    if (!style || !id.startsWith(QLatin1String(".route.")) || !style->getSymbolClass(id))
        return false;
    auto layers = m_routeLayers;
    if (!layers.setClassEnabled(id, enabled))
        return false;
    setRouteLayers(layers);
    emit routeLayerSettingsApplied();
    return true;
}

void MapView::restoreRouteLayers(const QVariantMap &settings)
{
    setRouteLayers(RouteLayers::fromSettings(settings));
}

void MapView::setRouteLayers(const RouteLayers &layers)
{
    if (m_routeLayers == layers)
        return;
    m_routeLayers = layers;
    emit routeLayerSettingsChanged();
    update();
}

bool MapView::setRouteLayerEnabled(const QString &id, bool enabled)
{
    if (enabled) {
        const auto choices = routeLayerChoices();
        const auto supported = std::any_of(choices.cbegin(), choices.cend(), [&id](const QVariant &entry) {
            const auto choice = entry.toMap();
            return choice.value(QStringLiteral("id")).toString() == id
                && choice.value(QStringLiteral("supported")).toBool();
        });
        if (!supported)
            return false;
    }
    auto layers = m_routeLayers;
    if (!layers.setEnabled(id, enabled))
        return false;
    setRouteLayers(layers);
    emit routeLayerSettingsApplied();
    return true;
}

bool MapView::setRouteLayerOption(const QString &id, const QString &value)
{
    auto layers = m_routeLayers;
    if (!layers.setOption(id, value))
        return false;
    setRouteLayers(layers);
    emit routeLayerSettingsApplied();
    return true;
}

bool MapView::setMapAppearance(const QString &style, int magnifier, int textScale)
{
    if (magnifier < 25 || magnifier > 400 || textScale < 33 || textScale > 300)
        return false;
    if (!m_styles.contains(style))
        return false;
    const Appearance appearance{style, magnifier, textScale};
    if (!(m_appearance == appearance)) {
        m_appearance = appearance;
        emit mapAppearanceChanged();
        update();
    }
    return true;
}

bool MapView::previewMapAppearance(const QString &style, int magnifier, int textScale)
{
    if (magnifier < 25 || magnifier > 400 || textScale < 33 || textScale > 300 || !m_styles.contains(style))
        return false;
    m_previewAppearance = {style, magnifier, textScale};
    m_appearancePreview = true;
    update();
    return true;
}

void MapView::endMapAppearancePreview()
{
    if (!m_appearancePreview)
        return;
    m_appearancePreview = false;
    update();
}

QVariantList MapView::coordinateGridFormats() const
{
    QVariantList choices;
    const auto append = [&choices](const QString &id) {
        choices.append(QVariantMap{{QStringLiteral("id"), id},
            {QStringLiteral("title"), CoordinateFormats::title(id)}});
    };
    for (const auto &format : gridFormats)
        append(QString(format.id));
    for (const auto &id : {QStringLiteral("builtin:swiss_grid"), QStringLiteral("builtin:swiss_grid_plus")}) {
        OsmAnd::GridConfiguration grid;
        if (configureCoordinateGrid(id, grid))
            append(id);
    }
    if (ProjectedCoordinates::code(m_grid.format) > 0)
        append(m_grid.format);
    return choices;
}

QVariantList MapView::searchProjectedGridFormats(const QString &query) const
{
    return ProjectedCoordinates::search(query, {QStringLiteral("epsg:21781"), QStringLiteral("epsg:2056")}, true);
}

bool MapView::setCoordinateGrid(bool enabled, const QString &format, int minZoom, int maxZoom,
                                bool centered, const QColor &dayColor, const QColor &nightColor)
{
    OsmAnd::GridConfiguration gridConfiguration;
    if (minZoom < 0 || maxZoom > 22 || minZoom > maxZoom || !dayColor.isValid() || !nightColor.isValid()
        || !configureCoordinateGrid(format, gridConfiguration))
        return false;
    const int epsg = ProjectedCoordinates::code(format);
    const CoordinateGrid grid{enabled, epsg > 0 ? ProjectedCoordinates::id(epsg) : format,
                              minZoom, maxZoom, centered, dayColor, nightColor};
    if (!(m_grid == grid)) {
        m_grid = grid;
        emit coordinateGridChanged();
        update();
    }
    return true;
}

void MapView::setContourZoom(int zoom)
{
    if ((zoom != 0 && (zoom < 11 || zoom > 16)) || m_contourZoom == zoom)
        return;
    m_contourZoom = zoom;
    emit contourZoomChanged();
    update();
}

void MapView::setTopographyEnabled(bool enabled)
{
    if (m_topographyEnabled == enabled)
        return;
    m_topographyEnabled = enabled;
    update();
    emit topographyEnabledChanged();
}

void MapView::setTerrainMode(TerrainMode mode)
{
    if (mode < NoTerrain || mode > Altitude || mode == m_terrainMode)
        return;
    m_terrainMode = mode;
    m_terrainOpacity = mode == Slope || mode == Altitude ? 80 : 100;
    const bool hadPalette = !m_terrainPalette.isEmpty() || !m_requestedTerrainPalette.isEmpty();
    m_terrainPalette.clear();
    m_requestedTerrainPalette.clear();
    m_terrainPaletteFiles.clear();
    emit terrainModeChanged();
    emit terrainChanged();
    emit terrainPalettesChanged();
    if (hadPalette && m_terrainPalette.isEmpty())
        emit terrainPaletteChanged();
    update();
}

QVariantList MapView::terrainPalettes() const
{
    const auto prefixes = terrainPalettePrefixes(m_terrainMode);
    if (prefixes.isEmpty())
        return {};
    QVariantList palettes{QVariantMap{
        {QStringLiteral("key"), QString()},
        {QStringLiteral("name"), tr("Default")}}};
    const auto names = terrainPaletteDirectory().entryList(
        {prefixes.first() + QStringLiteral("*.txt")}, QDir::Files | QDir::Readable, QDir::Name);
    for (const auto &file : names) {
        const auto key = file.mid(prefixes.first().size(), file.size() - prefixes.first().size() - 4);
        if (key.isEmpty() || key == QStringLiteral("default")
            || (m_terrainMode == Altitude && key == QStringLiteral("altitude_default"))
            || terrainPaletteFiles(m_terrainMode, key).isEmpty())
            continue;
        auto name = key;
        name.replace(u'_', u' ');
        name[0] = name[0].toUpper();
        palettes.append(QVariantMap{{QStringLiteral("key"), key}, {QStringLiteral("name"), name}});
    }
    return palettes;
}

void MapView::refreshTerrainPalettes()
{
    setTerrainPalette(m_requestedTerrainPalette);
    // Files can change in place without their paths or selected key changing.
    ++m_terrainPaletteRevision;
    emit terrainPalettesChanged();
    update();
}

QString MapView::terrainPaletteText(bool secondary) const
{
    const int index = secondary ? 1 : 0;
    if (m_terrainPaletteFiles.size() <= index)
        return {};
    QFile file(m_terrainPaletteFiles.at(index));
    if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024)
        return {};
    return QString::fromUtf8(file.readAll());
}

bool MapView::saveTerrainPaletteText(const QString &text, bool secondary)
{
    const int index = secondary ? 1 : 0;
    if (m_terrainPaletteFiles.size() <= index || text.toUtf8().size() > 1024 * 1024)
        return false;
    // GDAL color relief accepts comma- or whitespace-separated numeric rows.
    // Keep comments and additional Android metadata columns intact.
    if (!validTerrainPalette(text))
        return false;
    QSaveFile file(m_terrainPaletteFiles.at(index));
    const auto bytes = text.toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return false;
    refreshTerrainPalettes();
    return true;
}

void MapView::setTerrainPalette(const QString &key)
{
    const auto palettes = terrainPalettes();
    const auto available = std::any_of(palettes.cbegin(), palettes.cend(), [&key](const auto &palette) {
        return palette.toMap().value(QStringLiteral("key")).toString() == key;
    });
    const auto selected = available ? key : QString();
    const auto files = selected.isEmpty() ? QStringList() : terrainPaletteFiles(m_terrainMode, selected);
    if (selected == m_terrainPalette && files == m_terrainPaletteFiles && key == m_requestedTerrainPalette)
        return;
    m_requestedTerrainPalette = key;
    m_terrainPalette = selected;
    m_terrainPaletteFiles = files;
    emit terrainPaletteChanged();
    update();
}

void MapView::setTerrainOpacity(int opacity)
{
    if (opacity < 0 || opacity > 100 || opacity == m_terrainOpacity)
        return;
    m_terrainOpacity = opacity;
    emit terrainChanged();
    update();
}

void MapView::setTerrainMinimumZoom(int zoom)
{
    setTerrainZoomRange(zoom, m_terrainMaximumZoom);
}

void MapView::setTerrainMaximumZoom(int zoom)
{
    setTerrainZoomRange(m_terrainMinimumZoom, zoom);
}

void MapView::setTerrainZoomRange(int minimum, int maximum)
{
    if (minimum < TerrainMinimumZoom || maximum > TerrainMaximumZoom || minimum > maximum
        || (minimum == m_terrainMinimumZoom && maximum == m_terrainMaximumZoom))
        return;
    m_terrainMinimumZoom = minimum;
    m_terrainMaximumZoom = maximum;
    emit terrainZoomRangeChanged();
    update();
}

bool MapView::setTerrainFiles(const QList<QUrl> &files)
{
    QList<QUrl> validated;
    for (const auto &url : files) {
        const QFileInfo file(url.toLocalFile());
        if (!url.isLocalFile() || !file.isFile() || !file.isReadable() || !isElevationGeoTiff(file.absoluteFilePath()))
            return false;
        const auto local = QUrl::fromLocalFile(file.canonicalFilePath());
        if (!validated.contains(local))
            validated.append(local);
    }
    if (m_terrainFiles != validated) {
        m_terrainFiles = validated;
        emit terrainChanged();
        update();
    }
    return true;
}

void MapView::configureGraphics()
{
    QSurfaceFormat format;
#ifdef OSMLIN_USE_GLES
    format.setRenderableType(QSurfaceFormat::OpenGLES);
    format.setVersion(3, 0);
#else
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
#endif
    QSurfaceFormat::setDefaultFormat(format);
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
}

void MapView::configureTerrainProjections()
{
    const auto directory = QFile::encodeName(QCoreApplication::applicationDirPath() + QStringLiteral("/resources/proj"));
    const char *searchPaths[] = {directory.constData(), nullptr};
    OSRSetPROJSearchPaths(searchPaths);
}

QStringList MapView::poiCategories() const
{
    return m_poiCategories;
}

void MapView::setPoiCategories(const QStringList &categories)
{
    auto keys = categories;
    keys.removeAll(QString());
    keys.removeDuplicates();
    keys.sort();
    if (m_poiCategories == keys)
        return;
    m_poiCategories = std::move(keys);
    emit poiCategoriesChanged();
    update();
}

void MapView::setPoiCategory(const QString &category, bool enabled)
{
    auto categories = m_poiCategories;
    if (enabled)
        categories.append(category);
    else
        categories.removeAll(category);
    setPoiCategories(categories);
}

void MapView::setPoiFilters(const QStringList &filters)
{
    auto keys = filters;
    keys.removeAll(QString());
    keys.removeDuplicates();
    keys.sort();
    if (m_poiFilters == keys)
        return;
    m_poiFilters = std::move(keys);
    ++m_poiFilterRevision;
    emit poiFiltersChanged();
    update();
}

void MapView::setShowPoiLabels(bool show)
{
    if (m_showPoiLabels == show)
        return;
    m_showPoiLabels = show;
    emit showPoiLabelsChanged();
    update();
}

void MapView::setShowTransport(bool show)
{
    if (m_showTransport == show)
        return;
    m_showTransport = show;
    emit showTransportChanged();
    update();
}

void MapView::setPoiFilter(const QString &filter, bool enabled)
{
    auto filters = m_poiFilters;
    if (enabled)
        filters.append(filter);
    else
        filters.removeAll(filter);
    setPoiFilters(filters);
}

bool MapView::showWikipedia() const
{
    return m_showWikipedia;
}

void MapView::setShowWikipedia(bool show)
{
    if (m_showWikipedia == show)
        return;
    m_showWikipedia = show;
    emit showWikipediaChanged();
    update();
}

QStringList MapView::wikipediaLanguages() const
{
    return m_wikipediaLanguages;
}

QVariantList MapView::wikipediaLanguageOptions() const
{
    return WikiArticle::overlayLanguages();
}

void MapView::setWikipediaLanguages(QStringList languages)
{
    const auto options = WikiArticle::overlayLanguages();
    languages.removeIf([&options](const QString &language) {
        return std::none_of(options.cbegin(), options.cend(), [&language](const QVariant &option) {
            return option.toMap().value(QStringLiteral("id")).toString() == language;
        });
    });
    languages.removeDuplicates();
    languages.sort();
    if (m_wikipediaLanguages == languages)
        return;
    m_wikipediaLanguages = std::move(languages);
    emit wikipediaLanguagesChanged();
    update();
}

bool MapView::wikipediaEnabled() const
{
    return m_wikipediaEnabled;
}

void MapView::setWikipediaEnabled(bool enabled)
{
    if (m_wikipediaEnabled == enabled)
        return;
    m_wikipediaEnabled = enabled;
    emit wikipediaEnabledChanged();
    update();
}

void MapView::selectPoi(const QPointF &pixel)
{
    const bool mayHaveTrackWaypoints = qRound(m_zoom) >= trackWaypointMinimumZoom && (m_tracks || m_recorder);
    const bool mayHaveAisTargets = m_aisReceiver && m_aisReceiver->enabled() && qRound(m_zoom) >= aisMinimumZoom;
    if (m_poiCategories.isEmpty() && m_poiFilters.isEmpty() && !(m_showWikipedia && m_wikipediaEnabled)
        && !(m_showTransport && m_renderOptions.contains(transportStopsOption))
        && !mayHaveTrackWaypoints && !mayHaveAisTargets
        && (!m_osmNotes || m_osmNotes->pins().isEmpty())
        && (!m_mediaNotes || !m_mediaNotes->showOnMap() || qRound(m_zoom) < MediaNotes::MinimumZoom)
        && (!panoramax() || panoramax()->features().pictures.isEmpty())
        && (!mapillary() || mapillary()->features().pictures.isEmpty()))
        return;
    m_inputs.append({Input::PickPoi, pixel});
    update();
}

MapView::Orientation MapView::orientation() const
{
    return m_orientation;
}

void MapView::setOrientation(Orientation orientation)
{
    if (orientation < NorthUp || orientation > ManualRotation || m_orientation == orientation)
        return;
    applyOrientation(orientation, std::nullopt);
}

void MapView::applyOrientation(Orientation orientation, std::optional<float> restoredAzimuth)
{
    ++m_orientationRevision;
    const bool changed = m_orientation != orientation;
    m_orientation = orientation;
    m_northReset.invalidate();
    m_compass.setActive(orientation == CompassDirection || m_relativeBearingEnabled);
    if (orientation == NorthUp)
        rotateTo(0);
    else if (orientation == ManualRotation)
        rotateTo(m_manualAzimuth);
    else if (orientation == MovementDirection) {
        if (restoredAzimuth)
            rotateTo(*restoredAzimuth);
        else
            followBearing();
    }
    if (changed)
        emit orientationChanged();
}

void MapView::setRelativeBearingEnabled(bool enabled)
{
    if (m_relativeBearingEnabled == enabled)
        return;
    m_relativeBearingEnabled = enabled;
    m_compass.setActive(m_orientation == CompassDirection || enabled);
    if (!m_compass.isActive())
        updateCompassHeading(std::numeric_limits<double>::quiet_NaN());
    emit relativeBearingEnabledChanged();
}

void MapView::updateCompassHeading(double heading)
{
    if (!std::isfinite(heading))
        heading = std::numeric_limits<double>::quiet_NaN();
    if ((std::isnan(heading) && std::isnan(m_compassHeading)) || heading == m_compassHeading)
        return;
    m_compassHeading = heading;
    emit compassHeadingChanged();
}

float MapView::azimuth() const
{
    return m_azimuth;
}

float MapView::manualAzimuth() const
{
    return m_manualAzimuth;
}

void MapView::restoreOrientation(Orientation orientation, float azimuth, float manualAzimuth)
{
    m_manualAzimuth = std::isfinite(manualAzimuth) ? manualAzimuth : 0;
    if (orientation < NorthUp || orientation > ManualRotation)
        orientation = NorthUp;
    applyOrientation(orientation, std::isfinite(azimuth) ? azimuth : 0);
}

void MapView::resetRotation()
{
    if (m_orientation == NorthUp)
        return;
    m_northReset.start();
    rotateTo(0);
    if (m_orientation == ManualRotation) {
        m_manualAzimuth = 0;
        emit orientationChanged();
    }
}

void MapView::cycleOrientation()
{
    switch (m_orientation) {
    case ManualRotation: setOrientation(MovementDirection); break;
    case MovementDirection: setOrientation(CompassDirection); break;
    case CompassDirection: setOrientation(NorthUp); break;
    case NorthUp: setOrientation(ManualRotation); break;
    }
}

bool MapView::automaticRotationAllowed() const
{
    return !m_gestureActive && (!m_northReset.isValid() || m_northReset.hasExpired(1000));
}

void MapView::followBearing()
{
    if (m_orientation != MovementDirection || !m_location || !m_location->following()
        || !automaticRotationAllowed())
        return;
    const auto bearing = m_location->fix().attribute(QGeoPositionInfo::Direction);
    if (std::isfinite(bearing) && bearing != 0
        && std::abs(std::remainder(bearing - m_requestedAzimuth, 360.0)) > 5)
        rotateTo(bearing);
}

void MapView::followSpeed()
{
    const auto scale = m_routePlanner.autoZoomScale();
    if (scale == RoutePlanner::ZoomOff || !m_location->following() || !m_mapAvailable
        || m_gestureActive || (m_manualZoom.isValid() && !m_manualZoom.hasExpired(m_routePlanner.manualZoomPauseMs())))
        return;
    const auto &fix = m_location->fix();
    if (!fix.isValid())
        return;
    const auto distance = m_navigationZoom.lookAhead(
        fix.attribute(QGeoPositionInfo::GroundSpeed),
        scale == RoutePlanner::ZoomClose ? NavigationZoom::close :
            scale == RoutePlanner::ZoomFar ? NavigationZoom::far : NavigationZoom::farthest,
        m_routePlanner.autoZoomManeuver());
    if (distance)
        m_inputs.append(Input{Input::AutoZoom, {fix.coordinate().longitude(), fix.coordinate().latitude()}, *distance});
}

void MapView::pauseAutoZoom()
{
    m_manualZoom.start();
    resetAutoZoom();
}

void MapView::resetAutoZoom()
{
    m_navigationZoom.reset();
    m_inputs.removeIf([](const Input &input) { return input.type == Input::AutoZoom; });
    if (m_inputs.isEmpty() || m_inputs.constLast().type != Input::CancelAutoZoom)
        m_inputs.append(Input{Input::CancelAutoZoom, {}});
    update();
}

void MapView::rotateTo(float azimuth)
{
    ++m_orientationRevision;
    m_requestedAzimuth = azimuth;
    if (!m_inputs.isEmpty() && m_inputs.constLast().type == Input::Rotate)
        m_inputs.removeLast();
    m_inputs.append(Input{Input::Rotate, {}, 0, azimuth});
    update();
}

TrackRecorder *MapView::recorder() const
{
    return m_recorder;
}

void MapView::setRecorder(TrackRecorder *recorder)
{
    if (m_recorder == recorder)
        return;
    if (m_recorder)
        disconnect(m_recorder, nullptr, this, nullptr);
    m_recorder = recorder;
    if (m_recorder) {
        connect(m_recorder, &TrackRecorder::pointsChanged, this, &MapView::refreshTracks);
        connect(m_recorder, &TrackRecorder::waypointsChanged, this, &MapView::refreshTrackWaypoints);
        connect(m_recorder, &TrackRecorder::visibilityChanged, this, &MapView::refreshTracks);
        connect(m_recorder, &TrackRecorder::visibilityChanged, this, &MapView::refreshTrackWaypoints);
        connect(m_recorder, &QObject::destroyed, this, [this] {
            refreshTracks();
            refreshTrackWaypoints();
            emit recorderChanged();
        });
    }
    refreshTracks();
    refreshTrackWaypoints();
    emit recorderChanged();
}

MapLocation *MapView::location() const
{
    return m_location;
}

QString MapView::linkedSpeedLimit() const
{
    return m_linkedSpeedLimit;
}

void MapView::setMaximumSpeedWidgetEnabled(bool enabled)
{
    if (m_maximumSpeedWidgetEnabled == enabled)
        return;
    m_maximumSpeedWidgetEnabled = enabled;
    emit maximumSpeedWidgetEnabledChanged();
    refreshLinkedSpeedLimit();
}

void MapView::resetLinkedRoad()
{
    m_discardLinkedRoad = true;
    m_linkedRoad = {};
    m_linkedRoadQuery = {};
    refreshLinkedSpeedLimit();
}

void MapView::refreshLinkedSpeedLimit()
{
    QString label;
    QString widgetLabel;
    double roadSpeed = 0;
    const auto navigation = m_routePlanner.navigation();
    const bool following = m_location && m_location->following();
    const bool useRoad = following && (!m_routePlanner.guiding()
        || navigation.value(QStringLiteral("maximumSpeedUseLinkedRoad")).toBool());
    const bool showAlert = following && m_routePlanner.alwaysShowSpeedLimit() && !m_routePlanner.guiding();
    if (useRoad && (showAlert || m_maximumSpeedWidgetEnabled)
        && !m_routePlanner.publicTransport() && !m_openedMaps.isEmpty()) {
        const auto fix = m_location->fix();
        if (fix.isValid() && !(fix.attribute(QGeoPositionInfo::HorizontalAccuracy) > 50)) {
            const auto coordinate = fix.coordinate();
            const QPointF point(coordinate.longitude(), coordinate.latitude());
            const bool nearLastRequest = m_linkedRoadQuery.isValid() && m_linkedRoadQuery.distanceTo(coordinate) < 10;
            const auto distance = m_linkedRoad.distanceTo(point);
            if (!nearLastRequest && distance > 15 && !m_linkedRoadWorker.isRunning()) {
                m_discardLinkedRoad = false;
                m_linkedRoadQuery = coordinate;
                m_linkedRoadWorker.setFuture(QtConcurrent::run(RouteProvider::nearbyRoadSpeed,
                                                             m_openedMaps, point, m_routePlanner.profile()));
            }
            if (distance < 70) {
                const auto speed = m_linkedRoad.forBearing(fix.attribute(QGeoPositionInfo::Direction));
                roadSpeed = speed;
                if (speed == 40)
                    label = tr("No limit");
                else if (speed > 0)
                    label = UnitFormatter::speedLimit(speed, m_routePlanner.speedUnit(), true);
            }
        }
    }
    if (!showAlert)
        label.clear();
    if (roadSpeed == 40)
        widgetLabel = tr("No limit");
    else if (roadSpeed > 0 && std::isfinite(roadSpeed))
        widgetLabel = UnitFormatter::speed(roadSpeed, m_routePlanner.speedUnit(), m_routePlanner.fastProfile());
    if (!useRoad && m_routePlanner.guiding()) {
        const double speed = navigation.value(QStringLiteral("maximumSpeed")).toDouble();
        if (speed == 40)
            widgetLabel = tr("No limit");
        else if (speed > 0)
            widgetLabel = UnitFormatter::speed(speed, m_routePlanner.speedUnit(), m_routePlanner.fastProfile());
    }
    if (label != m_linkedSpeedLimit) {
        m_linkedSpeedLimit = label;
        emit linkedSpeedLimitChanged();
    }
    if (widgetLabel != m_maximumSpeedWidget) {
        m_maximumSpeedWidget = widgetLabel;
        emit maximumSpeedWidgetChanged();
    }
}

void MapView::setWeather(WeatherForecast *weather)
{
    if (m_weather == weather)
        return;
    if (m_weather)
        disconnect(m_weather, nullptr, this, nullptr);
    m_weather = weather;
    if (m_weather) {
        connect(m_weather, &WeatherForecast::selectionChanged, this, [this] { update(); });
        connect(m_weather, &QObject::destroyed, this, [this] {
            update();
            emit weatherChanged();
        });
    }
    update();
    emit weatherChanged();
}

void MapView::setLocation(MapLocation *location)
{
    if (m_location == location)
        return;
    m_routePlanner.resetGpsObservation();
    m_autoFollowTimer.stop();
    stopTunnelEstimate();
    if (m_gpxSimulationActive)
        stopGpxSimulation();
    else if (m_simulationTimer.isActive() || m_simulationPaused)
        m_routePlanner.stopGuidance();
    if (m_location)
        disconnect(m_location, nullptr, this, nullptr);
    m_location = location;
    m_radiusFreshnessTimer.stop();
    m_radiusFreshnessTimer.setSingleShot(true);
    disconnect(&m_radiusFreshnessTimer, nullptr, this, nullptr);
    connect(&m_radiusFreshnessTimer, &QTimer::timeout, this, [this] { update(); });
    const auto scheduleRadiusExpiry = [this] {
        m_radiusFreshnessTimer.stop();
        if (!m_location || !m_location->fix().timestamp().isValid())
            return;
        const auto age = m_location->fix().timestamp().msecsTo(QDateTime::currentDateTimeUtc());
        if (age >= 0 && age <= 120000)
            m_radiusFreshnessTimer.start(int(120001 - age));
    };
    scheduleRadiusExpiry();
    resetAutoZoom();
    if (m_location) {
        connect(m_location, &MapLocation::deviceFixChanged, this, [this] {
            if (effectivePalette() == Automatic)
                refreshPalette();
        });
        connect(m_location, &MapLocation::positionForNavigation, this,
                [this](const QGeoPositionInfo &fix, bool estimated) {
            m_routePlanner.updatePosition(fix, estimated);
            if (!estimated && RoutePlanner::isRoutingFixAccurate(fix))
                startTunnelEstimate();
        });
        connect(m_location, &MapLocation::updatesStopped, this, &MapView::stopTunnelEstimate);
        connect(m_location, &MapLocation::suspending, this, &MapView::stopTunnelEstimate);
        connect(m_location, &MapLocation::fixChanged, this, [this, scheduleRadiusExpiry] {
            scheduleRadiusExpiry();
            followBearing();
            followSpeed();
            refreshLinkedSpeedLimit();
            update();
        });
        connect(m_location, &MapLocation::followingChanged, this, &MapView::followBearing);
        connect(m_location, &MapLocation::followingChanged, this, [this] {
            if (!m_location->following())
                resetAutoZoom();
            else
                m_autoFollowTimer.stop();
        });
        connect(m_location, &MapLocation::followingChanged, this, &MapView::refreshLinkedSpeedLimit);
        connect(m_location, &MapLocation::centerRequested, this,
                [this](const QGeoCoordinate &coordinate, float minimumZoom) {
            if (m_gestureActive)
                return;
            if (!m_inputs.isEmpty() && m_inputs.constLast().type == Input::CenterOnLocation)
                minimumZoom = std::max(minimumZoom, float(m_inputs.takeLast().zoomDelta));
            const auto fix = m_location->fix();
            const auto displayed = fix.coordinate() == coordinate
                ? m_routePlanner.displayPosition(fix).coordinate() : coordinate;
            m_inputs.append(Input{Input::CenterOnLocation,
                                 {displayed.longitude(), displayed.latitude()}, minimumZoom});
            update();
        });
        connect(m_location, &QObject::destroyed, this, [this] {
            stopTunnelEstimate();
            resetAutoZoom();
            if (m_simulationTimer.isActive() || m_simulationPaused)
                m_routePlanner.stopGuidance();
            resetLinkedRoad();
            if (effectivePalette() == Automatic)
                refreshPalette();
            update();
            emit locationChanged();
        });
    }
    resetLinkedRoad();
    if (effectivePalette() == Automatic)
        refreshPalette();
    update();
    emit locationChanged();
}

bool MapView::simulateNavigation() const
{
    return m_simulateNavigation;
}

void MapView::setSimulateNavigation(bool enabled)
{
    if (m_simulateNavigation == enabled || m_routePlanner.guiding())
        return;
    m_simulateNavigation = enabled;
    emit simulateNavigationChanged();
}

MapView::SimulationMode MapView::simulationMode() const
{
    return m_simulationMode;
}

void MapView::setSimulationMode(SimulationMode mode)
{
    if (mode == m_simulationMode || mode < FastPreview || mode > Realistic || m_routePlanner.guiding())
        return;
    m_simulationMode = mode;
    emit simulationModeChanged();
}

int MapView::simulationSpeed() const
{
    return m_simulationSpeed;
}

void MapView::setSimulationSpeed(int speedKmh)
{
    speedKmh = std::clamp(speedKmh, RouteSimulation::minimumSpeedKmh, RouteSimulation::maximumSpeedKmh);
    if (speedKmh == m_simulationSpeed || m_routePlanner.guiding())
        return;
    m_simulationSpeed = speedKmh;
    emit simulationSpeedChanged();
}

void MapView::advanceSimulation()
{
    if (m_gpxSimulationActive) {
        if (!m_gpxSimulationRecordedTime) {
            auto fix = m_simulation.next(QDateTime::currentDateTimeUtc());
            if (!fix.isValid()) {
                stopGpxSimulation();
                return;
            }
            if (fix.hasAttribute(QGeoPositionInfo::GroundSpeed))
                fix.setAttribute(QGeoPositionInfo::GroundSpeed,
                                 fix.attribute(QGeoPositionInfo::GroundSpeed) * m_gpxSimulationSpeedup);
            // The first GPX point seeds the synthetic approach. Later
            // interpolation retains the provenance of the reached vertex.
            m_location->setSimulatedFix(fix, m_simulation.reachedSecondPoint());
            m_simulationTimer.start(std::max(1, int(RouteSimulation::intervalMs / m_gpxSimulationSpeedup)));
            return;
        }
        if (m_gpxSimulationIndex >= m_gpxSimulationPoints.size()) {
            stopGpxSimulation();
            return;
        }
        auto fix = m_gpxSimulationPoints.at(m_gpxSimulationIndex++);
        const auto recordedTime = fix.timestamp();
        if (m_gpxSimulationIndex > 1) {
            const auto &previous = m_gpxSimulationPoints.at(m_gpxSimulationIndex - 2);
            const auto distance = previous.coordinate().distanceTo(fix.coordinate());
            const auto elapsed = std::abs(previous.timestamp().msecsTo(recordedTime)) / 1000.0;
            if (!fix.hasAttribute(QGeoPositionInfo::GroundSpeed) && elapsed > 0)
                fix.setAttribute(QGeoPositionInfo::GroundSpeed, distance / elapsed * m_gpxSimulationSpeedup);
            if (!fix.hasAttribute(QGeoPositionInfo::Direction) && distance > 3)
                fix.setAttribute(QGeoPositionInfo::Direction, previous.coordinate().azimuthTo(fix.coordinate()));
        }
        if (!fix.hasAttribute(QGeoPositionInfo::HorizontalAccuracy))
            fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 5);
        int interval = RouteSimulation::intervalMs;
        if (m_gpxSimulationIndex < m_gpxSimulationPoints.size() && recordedTime.isValid()) {
            const auto nextTime = m_gpxSimulationPoints.at(m_gpxSimulationIndex).timestamp();
            if (nextTime.isValid())
                interval = int(std::clamp<qint64>(std::abs(recordedTime.msecsTo(nextTime)), 1, 86400000));
        }
        fix.setTimestamp(QDateTime::currentDateTimeUtc());
        m_location->setSimulatedFix(fix);
        m_simulationTimer.start(std::max(1, int(interval / m_gpxSimulationSpeedup)));
        return;
    }
    const auto fix = m_simulation.next(QDateTime::currentDateTimeUtc());
    if (m_location && fix.isValid())
        m_location->setSimulatedFix(fix);
    else
        m_routePlanner.stopGuidance();
}

bool MapView::startGpxSimulation(const QUrl &file, double speedup, int cutoffMeters, bool currentRecording)
{
    if (!m_location || !std::isfinite(speedup) || speedup < 1 || speedup > 8
        || cutoffMeters < 0)
        return false;
    QList<QGeoPositionInfo> points;
    if (currentRecording) {
        if (!m_recorder)
            return false;
        points = m_recorder->recordedPositions();
    } else {
        if (!file.isLocalFile())
            return false;
        const auto document = OsmAnd::GpxDocument::loadFrom(file.toLocalFile());
        if (!document)
            return false;
        for (const auto &track : document->tracks)
            for (const auto &segment : track->segments)
                for (const auto &point : segment->points) {
                    QGeoCoordinate coordinate(point->position.latitude, point->position.longitude);
                    if (!coordinate.isValid())
                        continue;
                    if (std::isfinite(point->elevation))
                        coordinate.setAltitude(point->elevation);
                    QGeoPositionInfo fix(coordinate, point->timestamp);
                    if (std::isfinite(point->speed) && point->speed > 0)
                        fix.setAttribute(QGeoPositionInfo::GroundSpeed, point->speed);
                    if (std::isfinite(point->heading) && point->heading >= 0 && point->heading < 360)
                        fix.setAttribute(QGeoPositionInfo::Direction, point->heading);
                    if (std::isfinite(point->horizontalDilutionOfPrecision)
                        && point->horizontalDilutionOfPrecision >= 0)
                        fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, point->horizontalDilutionOfPrecision);
                    points.append(fix);
                }
    }
    double distance = 0;
    qsizetype first = 0;
    while (first + 1 < points.size() && distance < cutoffMeters) {
        distance += points.at(first).coordinate().distanceTo(points.at(first + 1).coordinate());
        ++first;
    }
    points.remove(0, first);
    if (points.size() < 2)
        return false;
    stopSimulation();
    m_gpxSimulationPoints = std::move(points);
    m_gpxSimulationIndex = 0;
    m_gpxSimulationSpeedup = speedup;
    m_gpxSimulationRecordedTime = m_gpxSimulationPoints.constFirst().timestamp().isValid()
        && m_gpxSimulationPoints.constFirst().timestamp().toMSecsSinceEpoch() != 0;
    if (m_gpxSimulationRecordedTime)
        m_gpxSimulationIndex = 1; // Use the first point as the previous fix for speed and bearing.
    if (!m_gpxSimulationRecordedTime) {
        QList<QPointF> path;
        path.reserve(m_gpxSimulationPoints.size());
        for (const auto &fix : std::as_const(m_gpxSimulationPoints))
            path.append({fix.coordinate().longitude(), fix.coordinate().latitude()});
        m_simulation.start(path, RouteSimulation::Mode(m_simulationMode), m_simulationSpeed);
    }
    m_gpxSimulationActive = true;
    emit gpxSimulationActiveChanged();
    m_location->beginSimulation(MapLocation::SimulationSource::Gpx);
    advanceSimulation();
    return true;
}

void MapView::stopGpxSimulation()
{
    if (!m_gpxSimulationActive)
        return;
    m_gpxSimulationActive = false;
    m_gpxSimulationPoints.clear();
    m_simulationTimer.stop();
    m_simulationTimer.setInterval(RouteSimulation::intervalMs);
    if (m_location)
        m_location->endSimulation();
    emit gpxSimulationActiveChanged();
}

void MapView::startTunnelEstimate()
{
    m_tunnelTimer.stop();
    if (!m_location || !m_routePlanner.guiding() || m_simulationTimer.isActive()
        || !m_routePlanner.estimateTunnelPosition(2000).isValid())
        return;
    m_tunnelFixAge.restart();
    m_tunnelTimer.start(2000);
}

void MapView::advanceTunnelEstimate()
{
    // Android checks the last observed position again before starting its
    // tunnel simulation, even if the newer observation is inaccurate.
    if (!m_routePlanner.tunnelEstimateActive() && m_routePlanner.hasNewerGpsObservation()) {
        stopTunnelEstimate();
        return;
    }
    const auto estimate = m_routePlanner.estimateTunnelPosition(std::max<qint64>(2000, m_tunnelFixAge.elapsed()));
    if (!m_location || !estimate.isValid()) {
        stopTunnelEstimate();
        return;
    }
    m_location->setEstimatedFix(estimate);
    m_tunnelTimer.start(600);
}

void MapView::stopTunnelEstimate()
{
    m_tunnelTimer.stop();
    m_routePlanner.endTunnelEstimate();
    if (m_location)
        m_location->clearEstimatedFix();
}

void MapView::stopSimulation()
{
    if (m_gpxSimulationActive) {
        stopGpxSimulation();
        return;
    }
    if (!m_simulationTimer.isActive() && !m_simulationPaused)
        return;
    m_simulationPaused = false;
    m_simulationTimer.stop();
    m_routePlanner.setSimulatedNavigation(false);
    m_simulation.start({});
    if (m_location)
        m_location->endSimulation();
}

void MapView::avoidRoadAtPlace(const QPointF &location)
{
    const double tileY = std::ldexp(double(OsmAnd::Utilities::get31TileNumberY(location.y())), -31);
    const double zoomScale = std::exp2(m_zoom);
    const double metersPerPixel = OsmAnd::Utilities::getMetersPerTileUnit(
        m_zoom, tileY * zoomScale, baseTileSize);
    m_routePlanner.avoidRoad(location, 32 * metersPerPixel);
}

void MapView::chooseRoutePoint(const QPointF &pixel)
{
    m_inputs.append(Input{Input::PickRoutePoint, pixel});
    update();
}

void MapView::selectMapPoint(const QPointF &pixel)
{
    m_inputs.append(Input{Input::PickMapPoint, pixel});
    update();
}

void MapView::pickMeasurementPoint(const QPointF &pixel)
{
    m_inputs.append(Input{Input::PickMeasurementPoint, pixel});
    update();
}

void MapView::setDistanceByTap(bool enabled)
{
    if (m_distanceByTap == enabled)
        return;
    m_distanceByTap = enabled;
    if (!enabled)
        clearRuler();
    emit distanceByTapSettingsChanged();
}

void MapView::setDistanceByTapLarge(bool large)
{
    if (m_distanceByTapLarge == large)
        return;
    m_distanceByTapLarge = large;
    emit distanceByTapSettingsChanged();
}

void MapView::measureTap(const QPointF &position)
{
    if (!m_distanceByTap || !m_mapAvailable)
        return;
    clearRuler();
    if (!m_location || !m_location->coordinate().isValid())
        return;
    m_inputs.append(Input{Input::MeasureTap, position});
    m_rulerRequested = true;
    m_rulerTimer.start();
    update();
}

void MapView::measureTwoFingerTap(const QPointF &first, const QPointF &second)
{
    if (!m_mapAvailable)
        return;
    if (!m_distanceByTap) {
        zoomAt({width() / 2, height() / 2}, -1);
        return;
    }
    clearRuler();
    Input input{Input::MeasureTwoFingerTap, first};
    input.secondPosition = second;
    m_inputs.append(input);
    m_rulerRequested = true;
    m_rulerTimer.start();
    update();
}

void MapView::clearRuler()
{
    if (!m_rulerRequested)
        return;
    m_rulerRequested = false;
    m_rulerTimer.stop();
    ++m_rulerRevision;
    m_inputs.removeIf([](const Input &input) {
        return input.type == Input::MeasureTap || input.type == Input::MeasureTwoFingerTap;
    });
    reportRuler({});
    update();
}

void MapView::reportRuler(const RulerDisplay &display)
{
    if (m_rulerDisplay == display)
        return;
    m_rulerDisplay = display;
    emit rulerChanged();
}

void MapView::setMeasurementOverlay(const QVariantList &paths, const QVariantList &points, int selected)
{
    m_measurementPaths.clear();
    for (const auto &path : paths) {
        QList<QPointF> coordinates;
        for (const auto &point : path.toList())
            coordinates.append(point.toPointF());
        m_measurementPaths.append(std::move(coordinates));
    }
    m_measurementPoints.clear();
    m_measurementPoints.reserve(points.size());
    for (const auto &point : points)
        m_measurementPoints.append(point.toPointF());
    m_measurementSelection = selected;
    update();
}

QString MapView::saveMeasurement(const MeasureRoute *editor, const QString &name)
{
    if (editor && (editor->approximating() || editor->approximationPreview()))
        return tr("Apply or cancel the track approximation first.");
    if (editor && editor->calculating())
        return tr("Wait for the route calculation to finish.");
    if (editor && !editor->routingError().isEmpty())
        return editor->routingError();
    const auto document = editor ? editor->toGpx() : nullptr;
    if (!m_tracks || !document)
        return tr("There are no points to save.");
    return m_tracks->saveRoute(*document, name, true) ? QString() : m_tracks->error();
}

bool MapView::loadMeasurement(int trackRow, int segment, int route, MeasureRoute *editor)
{
    const auto document = m_tracks ? m_tracks->document(trackRow) : nullptr;
    if (!document || !editor || !editor->load(*document, segment, route,
                                               QFileInfo(m_tracks->fileName(trackRow)).completeBaseName()))
        return false;
    const auto bounds = m_tracks->bounds(trackRow);
    if (bounds.isValid()) {
        if (m_location)
            m_location->unlink();
        m_inputs.append(Input{Input::FitBounds, {}, 0, 0, bounds});
        update();
    }
    return true;
}

bool MapView::navigateMeasurement(const MeasureRoute *editor)
{
    if (m_openedMaps.isEmpty() || !editor || editor->calculating() || !editor->routingError().isEmpty()
        || editor->approximating() || editor->approximationPreview())
        return false;
    const auto points = editor->points();
    if (points.isEmpty())
        return false;
    if (points.size() == 1) {
        routeToPlace(points.constFirst().toPointF());
        return true;
    }
    if (editor->hasRoutedLegs()) {
        return m_routePlanner.followTrack({editor->toGpx()},
                                          m_location ? m_location->fix() : QGeoPositionInfo());
    }
    QList<QPointF> coordinates;
    coordinates.reserve(points.size());
    for (const auto &point : points)
        coordinates.append(point.toPointF());
    return m_routePlanner.beginThrough(coordinates);
}

void MapView::showPlace(const QPointF &location)
{
    showLinkedPlace(location, 0);
}

void MapView::showLinkedPlace(const QPointF &location, int zoom)
{
    m_autoFollowTimer.stop();
    if (m_location)
        m_location->unlink();
    m_inputs.append(Input{Input::ShowPlace,
        {location.x(), std::clamp(location.y(), -85.05112878, 85.05112878)}, qreal(qBound(0, zoom, 31))});
    update();
}

void MapView::showRouteManeuver(const QPointF &location, const QString &caption)
{
    m_autoFollowTimer.stop();
    if (m_location)
        m_location->unlink();
    Input input{Input::ShowManeuver,
        {location.x(), std::clamp(location.y(), -85.05112878, 85.05112878)}};
    input.caption = caption;
    m_inputs.append(input);
    update();
}

void MapView::showTrack(int row)
{
    m_autoFollowTimer.stop();
    if (!m_tracks)
        return;
    const auto bounds = m_tracks->bounds(row);
    if (!bounds.isValid())
        return;
    m_tracks->setShown(row, true);
    if (m_location)
        m_location->unlink();
    m_inputs.append(Input{Input::FitBounds, {}, 0, 0, bounds});
    update();
}

void MapView::showTransitRoute()
{
    const auto *itinerary = m_routePlanner.transitItinerary();
    if (itinerary) {
        clearTransitLine();
        fitTransitLegs(itinerary->legs);
    }
}

void MapView::showTransitLeg(int index)
{
    const auto *itinerary = m_routePlanner.transitItinerary();
    if (!itinerary || index < 0 || index >= itinerary->legs.size())
        return;
    const bool wasVisible = transitLineVisible();
    m_transitLine = itinerary->legs.at(index);
    m_transitLineIsLeg = true;
    ++m_routeRevision;
    fitTransitLegs({*m_transitLine});
    update();
    if (!wasVisible)
        emit transitLineVisibleChanged();
}

void MapView::lookupWikipedia(const QPointF &location, const QString &title, const QString &reference)
{
    cancelWikipediaLookup();
    const auto request = m_wikipediaRequest;
    const auto generation = m_generation;
    m_wikipediaController = std::make_shared<OsmAnd::SimpleQueryController>();
    auto *watcher = new QFutureWatcher<WikiArticle::Article>(this);
    m_wikipediaWorkers.append(watcher);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, request, generation] {
        m_wikipediaWorkers.removeOne(watcher);
        watcher->deleteLater();
        if (request != m_wikipediaRequest || generation != m_generation)
            return;

        m_wikipediaController.reset();
        const auto article = watcher->result();
        QVariantMap translations;
        for (auto it = article.translations.cbegin(); it != article.translations.cend(); ++it) {
            translations.insert(it.key(), QVariantMap{{QStringLiteral("title"), it->title},
                                                      {QStringLiteral("body"), it->body},
                                                      {QStringLiteral("sections"), it->sections},
                                                      {QStringLiteral("links"), it->links},
                                                      {QStringLiteral("imageCount"), it->imageCount},
                                                      {QStringLiteral("images"), it->images}});
        }
        emit wikipediaLoaded(article.language, translations);
    });
    watcher->setFuture(QtConcurrent::run(WikiArticle::find, m_collection, location, title,
                                       QLocale().name().section(QLatin1Char('_'), 0, 0), reference,
                                       m_wikipediaController));
}

void MapView::cancelWikipediaLookup()
{
    ++m_wikipediaRequest;
    if (m_wikipediaController) {
        m_wikipediaController->abort();
        m_wikipediaController.reset();
    }
}

void MapView::lookupTransitStop(const QPointF &location, const QString &id)
{
    const auto request = ++m_stopRequest;
    const auto generation = m_generation;
    m_stop = {};
    auto *watcher = new QFutureWatcher<TransportStops::Stop>(this);
    m_stopWorkers.append(watcher);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, request, generation] {
        m_stopWorkers.removeOne(watcher);
        watcher->deleteLater();
        if (request != m_stopRequest || generation != m_generation)
            return;
        m_stop = watcher->result();
        QVariantList lines;
        for (const auto &line : std::as_const(m_stop.lines)) {
            QVariantList stops;
            for (qsizetype i = 0; i < line.stopNames.size(); ++i)
                stops.append(QVariantMap{{QStringLiteral("name"), line.stopNames.at(i)},
                                         {QStringLiteral("location"), line.geometry.stopLocations.at(i)}});
            lines.append(QVariantMap{{QStringLiteral("reference"), line.geometry.line},
                                     {QStringLiteral("type"), line.geometry.type},
                                     {QStringLiteral("name"), line.name},
                                     {QStringLiteral("nearby"), line.nearby},
                                     {QStringLiteral("stopName"), line.stopName},
                                     {QStringLiteral("estimated"), line.geometry.estimated},
                                     {QStringLiteral("stops"), stops}});
        }
        emit transitStopLoaded(m_stop.name, lines);
    });
    watcher->setFuture(QtConcurrent::run(TransportStops::find, m_collection, id.toULongLong(), location,
                                       QLocale().name().section(QLatin1Char('_'), 0, 0)));
}

bool MapView::transitLineVisible() const
{
    return m_transitLine.has_value();
}

void MapView::showTransitLine(int index)
{
    if (index < 0 || index >= m_stop.lines.size())
        return;
    const bool wasVisible = transitLineVisible();
    m_transitLine = m_stop.lines.at(index).geometry;
    m_transitLineIsLeg = false;
    ++m_routeRevision;
    fitTransitLegs({*m_transitLine});
    update();
    if (!wasVisible)
        emit transitLineVisibleChanged();
}

void MapView::clearTransitLine()
{
    if (m_transitLine) {
        m_transitLine.reset();
        m_transitLineIsLeg = false;
        ++m_routeRevision;
        update();
        emit transitLineVisibleChanged();
    }
}

void MapView::fitTransitLegs(const QList<RouteProvider::TransitLeg> &legs)
{
    m_autoFollowTimer.stop();
    QList<QGeoCoordinate> coordinates;
    for (const auto &leg : legs) {
        for (const auto &stop : leg.stopLocations)
            coordinates.append(QGeoCoordinate(stop.y(), stop.x()));
        for (const auto &path : leg.paths) {
            for (const auto &point : path)
                coordinates.append(QGeoCoordinate(point.y(), point.x()));
        }
    }
    const QGeoRectangle bounds(coordinates);
    if (!bounds.isValid())
        return;
    if (m_location)
        m_location->unlink();
    m_inputs.append(Input{Input::FitBounds, {}, 0, 0, bounds});
    update();
}

void MapView::clearSelectedPlace()
{
    m_inputs.append(Input{Input::HidePlace, {}});
    update();
}

bool MapView::followTrack(int row, int segment, int route)
{
    return m_routePlanner.followTrack(m_tracks, row, segment, route,
                                      m_location ? m_location->fix() : QGeoPositionInfo());
}

void MapView::copyCoordinates(const QPointF &location, const QString &formatted)
{
    QGuiApplication::clipboard()->setText(!formatted.isEmpty() ? formatted : QStringLiteral("%1, %2")
        .arg(location.y(), 0, 'f', 6).arg(location.x(), 0, 'f', 6));
}

void MapView::routeToPlace(const QPointF &location, const QString &name, bool address)
{
    m_routePlanner.beginTo(location, m_location ? m_location->fix() : QGeoPositionInfo(), name, address);
}

bool MapView::openNavigationLink(const QUrl &url)
{
    const auto link = NavigationLink::parse(url);
    if (!link)
        return false;
    m_routePlanner.beginLinkedRoute(*link, m_location ? m_location->fix() : QGeoPositionInfo());
    if (!link->start.isValid() && m_routePlanner.state() == RoutePlanner::PickStart && m_location)
        m_location->startUpdates();
    return true;
}

void MapView::sortRouteStopsByDistance()
{
    m_routePlanner.sortStopsByDistance(m_location ? m_location->fix().coordinate() : QGeoCoordinate());
}

QString MapView::routeThroughMarkers(const QList<int> &rows, bool fromLocation, bool roundTrip)
{
    if (m_openedMaps.isEmpty())
        return tr("Open an offline map with routing data.");
    auto points = m_markers ? m_markers->selectedActiveLocations(rows) : QList<QPointF>();
    if (points.isEmpty())
        return tr("Select at least one active marker.");
    if (fromLocation) {
        if (m_location)
            m_location->startUpdates();
        const auto fix = m_location ? m_location->fix() : QGeoPositionInfo();
        if (!fix.isValid()) {
            return m_location && !m_location->message().isEmpty()
                ? m_location->message() : tr("Your location is unavailable.");
        }
        points.prepend({fix.coordinate().longitude(), fix.coordinate().latitude()});
    }
    if (roundTrip && points.size() > 1)
        points.append(points.constFirst());
    if (!m_routePlanner.beginThrough(points))
        return tr("Select two different locations to plan a route.");
    return {};
}

void MapView::openMaps(const QList<QUrl> &urls)
{
    if (!urls.isEmpty())
        requestMaps(urls, 0);
}

QList<QUrl> MapView::requestedMaps() const
{
    if (m_reportedGeneration == m_generation)
        return m_openedMaps;
    QList<QUrl> maps;
    for (const auto &path : m_files)
        maps.append(QUrl::fromLocalFile(path));
    return maps;
}

void MapView::activateInstalledMap(const QUrl &file)
{
    auto maps = requestedMaps();
    if (!maps.contains(file))
        maps.append(file);
    if (m_reportedGeneration != m_generation)
        requestMaps(maps, m_restoreZoom, m_discardPrevious);
    else
        restoreMaps(maps, m_center, m_zoom);
}

void MapView::deactivateInstalledMap(const QUrl &file)
{
    auto maps = requestedMaps();
    if (maps.removeAll(file) == 0 && !m_openedMaps.contains(file))
        return;

    if (m_reportedGeneration != m_generation) {
        requestMaps(maps, m_restoreZoom, true);
    } else {
        m_restoreCenter = m_center;
        requestMaps(maps, m_zoom, true);
    }
}

void MapView::restoreMaps(const QList<QUrl> &urls, const QPointF &center, float zoom)
{
    m_restoreCenter = center;
    requestMaps(urls, zoom);
}

void MapView::requestMaps(const QList<QUrl> &urls, float restoredZoom, bool discardPrevious)
{
    QStringList files;
    for (const auto &url : urls) {
        if (url.isLocalFile())
            files.append(QFileInfo(url.toLocalFile()).absoluteFilePath());
    }
    if (files.isEmpty() && !urls.isEmpty())
        return;
    files.removeDuplicates();
    m_files = std::move(files);
    m_restoreZoom = restoredZoom;
    m_discardPrevious = discardPrevious;
    clearRuler();
    const bool alreadyLoading = mapsLoading();
    cancelWikipediaLookup();
    ++m_generation;
    if (!alreadyLoading)
        emit mapsLoadingChanged();
    update();
}

void MapView::beginGesture(const QPointF &position, bool dragging)
{
    clearRuler();
    pauseAutoZoom();
    m_gestureActive = true;
    m_twoFingerMode = TwoFingerMode::Pending;
    if (dragging && m_location) {
        const bool wasFollowing = m_location->following();
        m_location->unlink();
        if (m_routePlanner.guiding() && m_routePlanner.autoFollowDelay() > 0
            && (wasFollowing || m_autoFollowTimer.isActive()))
            m_autoFollowTimer.start(m_routePlanner.autoFollowDelay() * 1000);
    }
    m_inputs.append(Input{Input::Begin, position});
    update();
}

void MapView::moveGesture(const QPointF &position, qreal zoomDelta, qreal rotation)
{
    if (m_autoFollowTimer.isActive())
        m_autoFollowTimer.start(m_routePlanner.autoFollowDelay() * 1000);
    m_inputs.append(Input{Input::Move, position, zoomDelta, rotation});
    update();
}

void MapView::moveTwoFingerGesture(const QPointF &firstStart, const QPointF &secondStart,
                                  const QPointF &first, const QPointF &second,
                                  qreal scale, qreal rotation)
{
    const auto anchor = (firstStart + secondStart) / 2;
    const auto firstDelta = first - firstStart;
    const auto secondDelta = second - secondStart;
    if (m_twoFingerMode == TwoFingerMode::Pending) {
        const auto initial = secondStart - firstStart;
        const auto current = second - first;
        const auto distance = std::hypot(initial.x(), initial.y());
        if (distance == 0)
            return;
        const auto angle = qRadiansToDegrees(std::atan2(initial.y(), initial.x()));
        const auto currentAngle = qRadiansToDegrees(std::atan2(current.y(), current.x()));
        const bool transform = std::abs(std::hypot(current.x(), current.y()) / distance - 1) > 0.04
            || std::abs(std::remainder(currentAngle - angle, 360)) > 4;
        const bool horizontalStart = std::abs(std::remainder(angle, 180)) < 20;
        const bool verticalMotion = std::abs(firstDelta.x()) < 40 && std::abs(secondDelta.x()) < 40
            && std::abs(firstDelta.y()) > 10 && std::abs(secondDelta.y()) > 10
            && firstDelta.y() * secondDelta.y() > 0 && std::abs(secondDelta.y() - firstDelta.y()) < 40;
        if (!transform && horizontalStart && verticalMotion) {
            m_twoFingerMode = TwoFingerMode::Tilt;
            m_gestureElevation = m_elevation;
            m_inputs.append(Input{Input::Begin, anchor});
        } else if (transform || !horizontalStart
                   || std::abs(firstDelta.x()) >= 40 || std::abs(secondDelta.x()) >= 40) {
            m_twoFingerMode = TwoFingerMode::Transform;
        }
    }

    if (m_twoFingerMode == TwoFingerMode::Tilt)
        elevateTo(m_gestureElevation + secondDelta.y() / 8, anchor);
    else if (m_twoFingerMode == TwoFingerMode::Transform)
        moveGesture((first + second) / 2, std::clamp<qreal>(1.5 * std::log2(scale), -4, 4), rotation);
}

void MapView::endGesture()
{
    m_manualZoom.start();
    m_gestureActive = false;
    if (m_twoFingerMode == TwoFingerMode::Tilt) {
        m_preferredTilt = m_elevation;
        emit tiltPreferenceChanged();
    }
    m_twoFingerMode = TwoFingerMode::Pending;
    m_inputs.append(Input{Input::End, {}});
    update();
}

void MapView::elevateTo(float elevation, const std::optional<QPointF> &anchor)
{
    const float angle = std::clamp(elevation, 10.0f, 90.0f);
    if (angle == m_elevation)
        return;
    m_elevation = angle;
    Input input{anchor ? Input::Tilt : Input::Elevate, anchor.value_or(QPointF())};
    input.elevation = angle;
    m_inputs.append(input);
    update();
    emit elevationChanged();
}

void MapView::restoreTilt(float elevation, float preferredTilt)
{
    if (m_gestureActive)
        m_twoFingerMode = TwoFingerMode::Transform;
    m_preferredTilt = std::isfinite(preferredTilt) ? std::clamp(preferredTilt, 10.0f, 90.0f) : 90;
    elevateTo(std::isfinite(elevation) ? elevation : 90);
}

void MapView::toggleTilt()
{
    if (!m_mapAvailable)
        return;
    const float defaultAngle = 90 - (std::clamp(qRound(m_zoom), 3, 17) - 2) * 5;
    const float tiltAngle = m_preferredTilt == 90 ? defaultAngle : m_preferredTilt;
    elevateTo(m_elevation == 90 ? tiltAngle : 90);
    emit tiltPreferenceChanged();
}

void MapView::zoomAt(const QPointF &position, qreal delta)
{
    clearRuler();
    pauseAutoZoom();
    m_inputs.append(Input{Input::Zoom, position, delta});
    update();
}

void MapView::reportMap(const QString &name, const QString &error, const QList<QUrl> &openedMaps,
                        const std::shared_ptr<const OsmAnd::IObfsCollection> &collection)
{
    const bool wasLoading = mapsLoading();
    m_reportedGeneration = m_generation;
    if (collection || name.isEmpty()) {
        clearTransitLine();
        m_stop = {};
        m_collection = collection;
        m_search.setCollection(collection);
        if (m_tracks)
            m_tracks->setMapCollection(collection);
    }
    if (m_mapName != name) {
        m_mapName = name;
        emit mapNameChanged();
    }
    if (m_error != error) {
        m_error = error;
        emit errorChanged();
    }
    if ((!openedMaps.isEmpty() || name.isEmpty()) && m_openedMaps != openedMaps) {
        m_openedMaps = openedMaps;
        m_routePlanner.setMaps(openedMaps);
        emit openedMapsChanged();
    }
    if (collection || name.isEmpty())
        resetLinkedRoad();
    if (wasLoading)
        emit mapsLoadingChanged();
}

void MapView::setOsmNotes(OsmNotes *notes)
{
    if (m_osmNotes == notes)
        return;
    if (m_osmNotes) {
        disconnect(m_osmNotes, nullptr, this, nullptr);
        m_osmNotes->setViewport({}, 0);
    }
    m_osmNotes = notes;
    const auto refresh = [this] {
        ++m_notesRevision;
        update();
    };
    if (notes) {
        connect(notes, &OsmNotes::notesChanged, this, refresh);
        connect(notes, &OsmNotes::preferencesChanged, this, refresh);
        connect(notes, &QObject::destroyed, this, [this, refresh] {
            refresh();
            emit osmNotesChanged();
        });
    }
    refresh();
    emit osmNotesChanged();
}

void MapView::setMediaNotes(MediaNotes *notes)
{
    if (m_mediaNotes == notes)
        return;
    if (m_mediaNotes)
        disconnect(m_mediaNotes, nullptr, this, nullptr);
    m_mediaNotes = notes;
    const auto refresh = [this] {
        ++m_mediaNotesRevision;
        update();
    };
    if (notes) {
        connect(notes, &MediaNotes::notesChanged, this, refresh);
        connect(notes, &MediaNotes::showOnMapChanged, this, refresh);
        connect(notes, &QObject::destroyed, this, [this, refresh] {
            refresh();
            emit mediaNotesChanged();
        });
    }
    refresh();
    emit mediaNotesChanged();
}

void MapView::setAisReceiver(AisReceiver *receiver)
{
    if (m_aisReceiver == receiver)
        return;
    if (m_aisReceiver)
        disconnect(m_aisReceiver, nullptr, this, nullptr);
    m_aisReceiver = receiver;
    const auto refresh = [this] { ++m_aisRevision; update(); };
    if (receiver) {
        connect(receiver, &AisReceiver::targetsChanged, this, refresh);
        connect(receiver, &AisReceiver::changed, this, refresh);
        connect(receiver, &QObject::destroyed, this, [this, refresh] {
            refresh();
            emit aisReceiverChanged();
        });
    }
    refresh();
    emit aisReceiverChanged();
}

void MapView::setMapDownloads(MapDownloads *downloads)
{
    if (m_mapDownloads == downloads)
        return;
    if (m_mapDownloads)
        disconnect(m_mapDownloads, nullptr, this, nullptr);
    m_mapDownloads = downloads;
    const auto refresh = [this] {
        ++m_downloadedRegionsRevision;
        update();
    };
    if (downloads) {
        connect(downloads, &MapDownloads::downloadedRegionsChanged, this, refresh);
        connect(downloads, &MapDownloads::regionBoundariesChanged,
                this, &MapView::downloadedRegionsAvailableChanged);
        connect(downloads, &QObject::destroyed, this, [this, refresh] {
            refresh();
            emit downloadedRegionsAvailableChanged();
        });
    }
    refresh();
    emit downloadedRegionsAvailableChanged();
}

bool MapView::downloadedRegionsAvailable() const
{
    return m_mapDownloads && m_mapDownloads->regionBoundariesAvailable();
}

void MapView::setShowDownloadedRegions(bool show)
{
    if (m_showDownloadedRegions == show)
        return;
    m_showDownloadedRegions = show;
    ++m_downloadedRegionsRevision;
    update();
    emit showDownloadedRegionsChanged();
}

void MapView::setLocationRadiusVisibility(int option)
{
    if (option < 0 || option > 3 || m_locationRadiusVisibility == option)
        return;
    m_locationRadiusVisibility = option;
    emit locationRadiusVisibilityChanged();
    update();
}

void MapView::setPanoramax(StreetImageryLayer *layer)
{
    setImageryLayer(m_panoramax, layer, &MapView::panoramaxChanged);
}

void MapView::setMapillary(StreetImageryLayer *layer)
{
    setImageryLayer(m_mapillary, layer, &MapView::mapillaryChanged);
}

void MapView::setImageryLayer(ImageryInput &input, StreetImageryLayer *layer, void (MapView::*changed)())
{
    if (input.layer == layer)
        return;
    if (input.layer) {
        disconnect(input.layer, nullptr, this, nullptr);
        input.layer->setViewport({}, 0);
    }
    input.layer = layer;
    const auto refresh = [this, &input] {
        ++input.revision;
        update();
    };
    if (layer) {
        connect(layer, &StreetImageryLayer::featuresChanged, this, refresh);
        connect(layer, &StreetImageryLayer::enabledChanged, this, [this] { update(); });
        connect(layer, &StreetImageryLayer::showOnMapChanged, this, [this] { update(); });
        connect(layer, &QObject::destroyed, this, [this, refresh, changed] {
            refresh();
            emit (this->*changed)();
        });
    }
    refresh();
    emit (this->*changed)();
}

void MapView::reportViewport(const QPointF &center, float zoom, float azimuth, const QGeoRectangle &bounds,
                             double metersPerPixel)
{
    if (m_osmNotes)
        m_osmNotes->setViewport(bounds, qRound(zoom));
    for (auto *layer : {panoramax(), mapillary()}) {
        if (layer)
            layer->setViewport(bounds, qRound(zoom));
    }
    if (!qFuzzyCompare(metersPerPixel, m_metersPerPixel)) {
        m_metersPerPixel = metersPerPixel;
        emit mapScaleChanged();
    }
    if (center == m_center && zoom == m_zoom && azimuth == m_azimuth)
        return;
    m_center = center;
    m_zoom = zoom;
    m_azimuth = azimuth;
    m_search.setCenter(center);
    if (effectivePalette() == Automatic && (!m_location || !m_location->deviceCoordinate().isValid()))
        refreshPalette();
    emit viewportChanged();
}

void MapView::reportMapAvailability(bool available)
{
    if (m_mapAvailable == available)
        return;
    m_mapAvailable = available;
    if (m_osmNotes && !available)
        m_osmNotes->setViewport({}, 0);
    if (!available) {
        for (auto *layer : {panoramax(), mapillary()}) {
            if (layer)
                layer->setViewport({}, 0);
        }
    }
    if (!available)
        clearRuler();
    if (effectivePalette() == Automatic)
        refreshPalette();
    emit mapAvailableChanged();
}
