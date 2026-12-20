#pragma once

#include "library/GpxEdit.h"

#include <QPointF>
#include <QString>
#include <QMap>
#include <QVariantMap>

#include <memory>

namespace OsmAnd { class GpxDocument; }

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

enum class GroupPlanResult { Ready, DuplicateName, InvalidColor };
GroupPlanResult planGroupEdit(const QString &group, const QVariantMap &changes,
                              const QStringList &categories, const QVariantList &items, GroupEdit &edit);

enum class VisitResult { Saved, Missing, Changed, DirectoryFailed, SaveFailed };
struct VisitUpdate {
    VisitResult result;
    std::shared_ptr<OsmAnd::GpxDocument> document;
};
VisitUpdate setVisitedAt(const QString &directory, const QString &path, int index,
                         const QString &name, const QString &category, const QPointF &location, qint64 visitedAt);

Result writeGroupEdit(const QString &path, const GroupEdit &edit);
Result setGroupHidden(const QString &path, const QString &group, bool hidden);
}
