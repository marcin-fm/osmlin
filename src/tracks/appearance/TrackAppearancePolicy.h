#pragma once

#include <QVariantMap>

namespace TrackAppearancePolicy {
enum class BatchError { None, Appearance, Interval };

struct BatchValidation {
    BatchError error = BatchError::None;
    QVariantMap split;
};

struct RestoredAppearance {
    QString color;
    QString width;
    bool hasValue = false;
};

bool validColor(const QString &color);
bool validWidth(const QString &width);
RestoredAppearance restoredAppearance(const QString &color, const QString &width);
bool gradientColoring(const QString &coloring);
bool routeInfoColoring(const QString &coloring);
QVariantMap validatedSplit(const QString &type, double interval);
BatchValidation validateBatch(const QVariantMap &changes);
}
