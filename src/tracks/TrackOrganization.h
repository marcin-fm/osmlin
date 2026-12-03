#pragma once

#include <QGeoCoordinate>
#include <QHash>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QVariantList>

#include <memory>

namespace OsmAnd { class IObfsCollection; class SimpleQueryController; }

namespace TrackOrganization {

struct Range {
    const char *type;
    const char *field;
    const char *label;
    const char *unit;
    double displayScale; // Display units per metre, second, or other base unit.
    double defaultStep;  // In display units.
};

const Range *range(const QString &type);
QString unitLabel(const Range &range);
QVariantList options();
bool isSupported(const QJsonObject &parameters);
QHash<QGeoCoordinate, QString> nearestCities(
    const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
    const QSet<QGeoCoordinate> &starts,
    const std::shared_ptr<OsmAnd::SimpleQueryController> &controller);

}
