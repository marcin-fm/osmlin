#pragma once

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

enum class Result { Saved, Changed, Failed };

// A null original appends a point. A null replacement removes the original.
Result write(const QString &path, int index, const Point *original, const Point *replacement);
Result writeBatch(const QString &path, const QMap<int, Point> &originals,
                  const QMap<int, Point> &replacements,
                  const QString &oldGroup = {}, const QString &newGroup = {},
                  bool renameGroup = false, const QVariantMap &groupAppearance = {});
Result setGroupHidden(const QString &path, const QString &group, bool hidden);
}
