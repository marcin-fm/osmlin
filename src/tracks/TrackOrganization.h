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

struct Group {
    QString key;
    QString name;
    double order = 0;
    int count = 0;
};

Group groupFor(const QVariantMap &organization, const QString &activity, const QString &city,
               qint64 created, qint64 modified, const QVariantMap &overview);
const Range *range(const QString &type);
QString unitLabel(const Range &range);
QVariantList options();
bool isSupported(const QJsonObject &parameters);
QHash<QGeoCoordinate, QString> nearestCities(
    const std::shared_ptr<const OsmAnd::IObfsCollection> &collection,
    const QSet<QGeoCoordinate> &starts,
    const std::shared_ptr<OsmAnd::SimpleQueryController> &controller);

}
