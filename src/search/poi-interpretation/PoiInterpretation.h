#pragma once

#include <QString>
#include <QUrl>
#include <QVariant>

namespace OsmAnd { class Amenity; }

namespace PoiInterpretation {
QVariantList types();
QVariantMap typeTags(const QString &type);
QVariantMap describe(const OsmAnd::Amenity &poi);
QString originId(const OsmAnd::Amenity &poi);
QVariantMap details(const OsmAnd::Amenity &poi);
QUrl contactUrl(const QString &kind, const QString &value);
bool matchesName(const OsmAnd::Amenity &poi, const QString &query, const QString &typeName = {});
QString matchedAlternateName(const OsmAnd::Amenity &poi, const QString &title, const QString &query, bool complete);
}
