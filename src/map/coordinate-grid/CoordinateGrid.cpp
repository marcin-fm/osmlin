#include <OsmAndCore/QtExtensions.h>

#include "CoordinateGrid.h"
#include "search/ProjectedCoordinates.h"

#include <OsmAndCore/Map/GridMarksProvider.h>
#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Map/MapRendererTypes.h>

#include <algorithm>
#include <QtMath>
#include <QCoreApplication>

namespace MapViewPrivate {
namespace {
using GridProjection = OsmAnd::GridConfiguration::Projection;
using GridFormat = OsmAnd::GridConfiguration::Format;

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
}

namespace CoordinateGridFormats {

QStringList builtinIds()
{
    QStringList ids;
    for (const auto &format : gridFormats)
        ids.append(QString(format.id));
    return ids;
}

bool configure(const QString &format, OsmAnd::GridConfiguration &grid)
{
    if (const auto *choice = coordinateGridChoice(format)) {
        grid.primaryFormat = grid.secondaryFormat = choice->format;
        grid.secondaryProjection = choice->projection;
        grid.setProjectionParameters();
        return true;
    }
    return ProjectedCoordinates::configureGrid(coordinateGridEpsgCode(format), grid);
}

}

void CoordinateGridRenderer::clear(OsmAnd::IMapRenderer &renderer)
{
    if (!m_gridMarks)
        return;
    renderer.removeSymbolsProvider(m_gridMarks);
    m_gridMarks.reset();
}

void CoordinateGridRenderer::update(OsmAnd::IMapRenderer &renderer,
                                    const CoordinateGrid &grid, bool night, float scale)
{
    clear(renderer);
    OsmAnd::GridConfiguration configuration;
    if (!grid.enabled || !CoordinateGridFormats::configure(grid.format, configuration)) {
        renderer.setGridConfiguration(configuration);
        return;
    }

    const auto supportedMinimum = configuration.gridParameters[1].minZoom;
    configuration.primaryMinZoomLevel = configuration.secondaryMinZoomLevel =
        std::max(supportedMinimum, OsmAnd::ZoomLevel(grid.minZoom));
    configuration.primaryMaxZoomLevel = configuration.secondaryMaxZoomLevel =
        std::max(supportedMinimum, OsmAnd::ZoomLevel(grid.maxZoom));
    const auto color = (night ? grid.nightColor : grid.dayColor).rgba();
    configuration.primaryColor = configuration.secondaryColor = OsmAnd::FColorARGB(color);
    configuration.primaryGrid = configuration.secondaryGrid = true;
    renderer.setGridConfiguration(configuration);

    const int brightness = qGray(color);
    OsmAnd::TextRasterizer::Style style;
    style.setColor(OsmAnd::ColorARGB(color))
        .setHaloColor(OsmAnd::ColorARGB(brightness < 128 ? 0xffffffffu : 0xff000000u))
        .setHaloRadius(qRound(3 * scale)).setSize(16 * scale).setBold(true);
    m_gridMarks = std::make_shared<OsmAnd::GridMarksProvider>();
    auto primary = style;
    primary.setTextAlignment(OsmAnd::TextRasterizer::Style::TextAlignment::Under);
    m_gridMarks->setPrimaryStyle(primary, 2 * scale, true);
    m_gridMarks->setPrimary(false,
        QCoreApplication::translate("MapView", "Equator"), {},
        QCoreApplication::translate("MapView", "Prime meridian"),
        QCoreApplication::translate("MapView", "180° meridian"));
    m_gridMarks->setSecondaryStyle(style, 2 * scale, grid.centered);
    if (configuration.secondaryProjection == GridProjection::WGS84)
        m_gridMarks->setSecondary(true,
            QCoreApplication::translate("MapView", "N"),
            QCoreApplication::translate("MapView", "S"),
            QCoreApplication::translate("MapView", "E"),
            QCoreApplication::translate("MapView", "W"));
    else
        m_gridMarks->setSecondary(true, {}, {}, {}, {});
    renderer.addSymbolsProvider(m_gridMarks);
}

}
