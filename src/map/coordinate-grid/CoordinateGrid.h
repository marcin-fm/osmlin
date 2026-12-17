#pragma once

#include <QColor>
#include <QString>
#include <QVariantList>

#include <memory>

namespace OsmAnd {
class GridMarksProvider;
class IMapRenderer;
struct GridConfiguration;
}

namespace MapViewPrivate {

struct CoordinateGrid {
    bool enabled = false;
    QString format = QStringLiteral("builtin:ddd");
    int minZoom = 0;
    int maxZoom = 22;
    bool centered = false;
    QColor dayColor{26, 0, 204};
    QColor nightColor{26, 0, 204};

    bool operator==(const CoordinateGrid &other) const
    {
        return enabled == other.enabled && format == other.format && minZoom == other.minZoom
            && maxZoom == other.maxZoom && centered == other.centered
            && dayColor == other.dayColor && nightColor == other.nightColor;
    }
};

namespace CoordinateGridFormats {
QVariantList choices(const QString &currentFormat);
QVariantList searchProjected(const QString &query);
bool normalize(CoordinateGrid &grid);
bool configure(const QString &format, OsmAnd::GridConfiguration &grid);
}

OsmAnd::GridConfiguration configureGrid(const CoordinateGrid &grid, const QColor &color);

class CoordinateGridRenderer
{
public:
    void update(OsmAnd::IMapRenderer &renderer, const CoordinateGrid &grid,
                bool night, float scale);

private:
    void clear(OsmAnd::IMapRenderer &renderer);

    std::shared_ptr<OsmAnd::GridMarksProvider> m_gridMarks;
};

}
