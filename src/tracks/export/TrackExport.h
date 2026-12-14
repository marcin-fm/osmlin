#pragma once

#include <QString>
#include <QVariantMap>

namespace TrackExport {
QVariantMap overrides(const QVariantMap &appearance, const QVariantMap &importedAppearance,
                      bool basicAppearanceInMetadata);
bool writeStyledGpx(const QString &sourcePath, const QString &destinationPath,
                    const QVariantMap &appearance, const QVariantMap &split);
}
