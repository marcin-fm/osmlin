#pragma once

#include <QString>
#include <QVariantMap>
#include <QtGlobal>

namespace MapDownloadStorage {
QString existingPath(const QString &path);
qint64 requiredSpace(qint64 downloadSize, qint64 installedSize);
QVariantMap summary(const QString &path);
}
