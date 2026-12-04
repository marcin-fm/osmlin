#pragma once

#include <QPointF>
#include <QStringList>
#include <QVariantList>

#include <optional>

namespace CoordinateFormats {

QStringList defaults();
QStringList sanitize(const QStringList &ids);
QVariantList choices();
QString title(const QString &id);
QString format(const QString &id, const QPointF &location);
std::optional<QPointF> parseGrid(const QString &query);
std::optional<QPointF> recoverShortPlusCode(const QString &query, const QPointF &reference);

}
