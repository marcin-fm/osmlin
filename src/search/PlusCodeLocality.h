#pragma once

#include "MapSearch.h"

#include <QList>
#include <QPointF>
#include <QString>

#include <memory>
#include <optional>

namespace PlusCodeLocalitySearch {
struct PlusCodeLocality {
    QString code;
    QString name;
    QPointF fallback;
};

std::optional<PlusCodeLocality> parse(const QString &query, const QPointF &center);

QList<MapSearch::Result> findLocation(
    const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
    const PlusCodeLocality &locality, const QPointF &center, const QString &language,
    const std::shared_ptr<OsmAnd::SimpleQueryController> &controller);
}
