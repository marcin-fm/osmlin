#pragma once

#include <OsmAndCore/Map/IMapStyle.h>

#include <QString>
#include <QList>
#include <QPair>
#include <QHash>
#include <memory>
#include <optional>

class RouteInfoClassifier
{
public:
    using Tags = QList<QPair<QString, QString>>;
    struct Result {
        QString name;
        unsigned int color = 0;
        bool usedFallback = false;
    };

    static std::optional<Result> classify(const std::shared_ptr<const OsmAnd::IMapStyle> &current,
                                          const std::shared_ptr<const OsmAnd::IMapStyle> &fallback,
                                          const QString &attribute, const Tags &tags, bool night,
                                          const QHash<QString, QString> &settings = {});
};
