#pragma once

#include "MapSearch.h"

#include <OsmAndCore/PointsAndAreas.h>
#include <QRegularExpression>
#include <functional>

namespace OsmAnd {
class IObfsCollection;
class ObfFile;
class SimpleQueryController;
}

namespace AddressSearch {
extern const QRegularExpression addressSeparators;
OsmAnd::AreaI localBox(int radius, const OsmAnd::PointI &origin);
QString regionFor(const OsmAnd::Address &address, const QList<std::shared_ptr<const OsmAnd::ObfFile>> &files);

using Add = std::function<void(QString, QString, const OsmAnd::PointI &,
                               std::shared_ptr<const OsmAnd::Address>, int, int, bool, QString)>;

void find(const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
          const QString &query, const QString &language, const OsmAnd::PointI &origin,
          int searchRadius, MapSearch::AddressMode addressMode,
          const MapSearch::AddressSources &addressSources,
          const std::optional<MapSearch::LastCity> &lastCity, bool nearestCities,
          const std::shared_ptr<OsmAnd::SimpleQueryController> &controller, const Add &add);

void lookupAddress(QObject *owner, const QPointF &location,
                   const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
                   std::function<void(const QString &)> completion);
}
