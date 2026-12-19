#pragma once

#include <QVariantMap>

namespace GpxAppearanceImport {
struct Result
{
    QVariantMap appearance;
    QVariantMap split;
};

Result fromExtensions(const QMultiHash<QString, QVariant> &extensions);
}
