#pragma once

#include <QPointF>
#include <QString>
#include <optional>

namespace CoordinateQueryParser {
struct CoordinateTarget {
    QPointF location;
    int zoom = 0;
};

std::optional<CoordinateTarget> parseWithCenter(const QString &text, const QPointF &center);
QString incompleteLatitude(const QString &text);
}
