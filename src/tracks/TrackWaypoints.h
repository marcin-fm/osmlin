#pragma once

#include "library/GpxEdit.h"

#include <QPointF>
#include <QString>
#include <QMap>
#include <QVariantMap>

namespace TrackWaypoints {
struct Point {
    QPointF location;
    QString name;
    QString category;
    QString description;
    QString color;
    QString icon;
    QString background;
    QString address;
};

using GpxEdit::Result;

enum class EditResult { Saved, Changed, LastGeometry, InvalidColor, InvalidLocation, Failed };

// Validate the caller's original and replacement, then publish only if the
// source read by the writer still matches the file.
EditResult edit(const QString &path, const QVariantMap &original, const QVariantMap &replacement,
                bool lastGeometry);

// A null original appends a point. A null replacement removes the original.
Result write(const QString &path, int index, const Point *original, const Point *replacement);
struct PointEdit {
    Point original;
    Point replacement;
};

struct GroupEdit {
    QString originalName;
    QString name;
    QVariantMap appearance;
    QMap<int, PointEdit> points;
};

Result writeGroupEdit(const QString &path, const GroupEdit &edit);
Result setGroupHidden(const QString &path, const QString &group, bool hidden);
}
