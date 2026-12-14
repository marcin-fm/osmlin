#pragma once

#include <OsmAndCore/Map/IMapStyle.h>

#include <QString>
#include <QList>
#include <QPair>
#include <QHash>
#include <memory>
#include <optional>
#include "RouteInfoRange.h"

class RouteInfoClassifier
{
public:
    using Tags = QList<QPair<QString, QString>>;
    struct Result {
        QString name;
        unsigned int color = 0;
        bool usedFallback = false;
    };

    struct ColorInput {
        const QList<RouteInfoRange> &ranges;
        const QList<int> &indices;
        const QList<int> &firstIndices;
        qsizetype pointCount;
        const QString &attribute;
        const std::shared_ptr<const OsmAnd::IMapStyle> &style;
        const std::shared_ptr<const OsmAnd::IMapStyle> &fallbackStyle;
        bool night;
        const QHash<QString, QString> &settings;
    };

    // Returns a complete point-color list or no mapping; never a partial list.
    static std::optional<QList<quint32>> colorsForPoints(const ColorInput &input);

    static std::optional<Result> classify(const std::shared_ptr<const OsmAnd::IMapStyle> &current,
                                          const std::shared_ptr<const OsmAnd::IMapStyle> &fallback,
                                          const QString &attribute, const Tags &tags, bool night,
                                          const QHash<QString, QString> &settings = {});
};
