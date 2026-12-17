#include <OsmAndCore/QtExtensions.h>

#include "CoordinateGrid.h"
#include "search/CoordinateFormats.h"
#include "search/ProjectedCoordinates.h"

#include <OsmAndCore/Map/GridMarksProvider.h>
#include <OsmAndCore/Map/IMapRenderer.h>
#include <OsmAndCore/Map/MapRendererTypes.h>

#include <algorithm>
#include <QtMath>
#include <QCoreApplication>
#include <QStringList>

namespace MapViewPrivate {
namespace {
using GridProjection = OsmAnd::GridConfiguration::Projection;
using GridFormat = OsmAnd::GridConfiguration::Format;

struct GridFormatChoice {
    QLatin1StringView id;
    int epsg = 0;
    GridProjection projection = GridProjection::WGS84;
    GridFormat format = GridFormat::Decimal;
};

constexpr GridFormatChoice gridFormats[] = {
    {QLatin1StringView("builtin:ddd")},
    {QLatin1StringView("builtin:ddm"), 0, GridProjection::WGS84, GridFormat::DM},
    {QLatin1StringView("builtin:dms"), 0, GridProjection::WGS84, GridFormat::DMS},
    {QLatin1StringView("builtin:utm"), 0, GridProjection::UTM},
    {QLatin1StringView("builtin:olc"), 0, GridProjection::OLC},
    {QLatin1StringView("builtin:mgrs"), 0, GridProjection::MGRS},
    {QLatin1StringView("builtin:maidenhead"), 0, GridProjection::MLS},
    {QLatin1StringView("builtin:swiss_grid"), 21781},
    {QLatin1StringView("builtin:swiss_grid_plus"), 2056},
};
}

namespace CoordinateGridFormats {

QVariantList choices(const QString &currentFormat)
{
    QVariantList choices;
    const auto append = [&choices](const QString &id) {
        choices.append(QVariantMap{{QStringLiteral("id"), id},
            {QStringLiteral("title"), CoordinateFormats::title(id)}});
    };
    OsmAnd::GridConfiguration grid;
    for (const auto &format : gridFormats) {
        if (!format.epsg || ProjectedCoordinates::configureGrid(format.epsg, grid))
            append(QString(format.id));
    }
    if (ProjectedCoordinates::code(currentFormat) > 0)
        append(currentFormat);
    return choices;
}

QVariantList searchProjected(const QString &query)
{
    QStringList excluded;
    for (const auto &format : gridFormats) {
        if (format.epsg)
            excluded.append(ProjectedCoordinates::id(format.epsg));
    }
    return ProjectedCoordinates::search(query, excluded, true);
}

bool normalize(CoordinateGrid &grid)
{
    OsmAnd::GridConfiguration configuration;
    if (grid.minZoom < 0 || grid.maxZoom > 22 || grid.minZoom > grid.maxZoom
        || !grid.dayColor.isValid() || !grid.nightColor.isValid()
        || !configure(grid.format, configuration))
        return false;
    const int epsg = ProjectedCoordinates::code(grid.format);
    if (epsg > 0)
        grid.format = ProjectedCoordinates::id(epsg);
    return true;
}

bool configure(const QString &format, OsmAnd::GridConfiguration &grid)
{
    for (const auto &choice : gridFormats) {
        if (choice.id != format)
            continue;
        if (choice.epsg)
            return ProjectedCoordinates::configureGrid(choice.epsg, grid);
        grid.primaryFormat = grid.secondaryFormat = choice.format;
        grid.secondaryProjection = choice.projection;
        grid.setProjectionParameters();
        return true;
    }
    return ProjectedCoordinates::configureGrid(ProjectedCoordinates::code(format), grid);
}

}

OsmAnd::GridConfiguration configureGrid(const CoordinateGrid &grid, const QColor &color)
{
    OsmAnd::GridConfiguration configuration;
    configuration.primaryGrid = configuration.secondaryGrid = false;
    if (!grid.enabled)
        return configuration;
    if (!CoordinateGridFormats::configure(grid.format, configuration))
        return configuration;

    const auto supportedMinimum = configuration.gridParameters[1].minZoom;
    configuration.primaryMinZoomLevel = configuration.secondaryMinZoomLevel =
        std::max(supportedMinimum, OsmAnd::ZoomLevel(grid.minZoom));
    configuration.primaryMaxZoomLevel = configuration.secondaryMaxZoomLevel =
        std::max(supportedMinimum, OsmAnd::ZoomLevel(grid.maxZoom));
    configuration.primaryColor = configuration.secondaryColor = OsmAnd::FColorARGB(color.rgba());
    configuration.primaryGrid = configuration.secondaryGrid = true;
    return configuration;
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
    const auto color = night ? grid.nightColor : grid.dayColor;
    const auto configuration = configureGrid(grid, color);
    renderer.setGridConfiguration(configuration);
    if (!configuration.primaryGrid || !configuration.secondaryGrid)
        return;

    const auto colorValue = color.rgba();

    const int brightness = qGray(colorValue);
    OsmAnd::TextRasterizer::Style style;
    style.setColor(OsmAnd::ColorARGB(colorValue))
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
