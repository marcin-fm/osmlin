#pragma once

#include <QVariantMap>

namespace TrackAppearancePolicy {
enum class BatchError { None, Appearance, Interval };

struct BatchValidation {
    BatchError error = BatchError::None;
    QVariantMap split;
};

bool validColor(const QString &color);
bool validWidth(const QString &width);
bool gradientColoring(const QString &coloring);
bool routeInfoColoring(const QString &coloring);
QVariantMap validatedSplit(const QString &type, double interval);
BatchValidation validateBatch(const QVariantMap &changes);
}
