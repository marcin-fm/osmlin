#pragma once

#include <QPointF>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <optional>

namespace OsmAnd {
struct GridConfiguration;
}

namespace ProjectedCoordinates {

int code(const QString &id);
QString id(int code);
QString title(int code);
QVariantList search(const QString &query, const QStringList &excluded, bool forGrid = false);
QString format(int code, const QPointF &location);
std::optional<QPointF> parse(const QString &query);
bool configureGrid(int code, OsmAnd::GridConfiguration &grid);

}
