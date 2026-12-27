#pragma once

#include "offline-maps/MapCatalog.h"

#include <QSet>
#include <QStringList>
#include <QVariantMap>
#include <functional>

namespace MapRowPresentation {

QString displayDescription(const QString &regionId, const QString &description);
QStringList catalogTypes();
QVariantMap itemDetails(const QString &archiveName, const QList<MapCatalog::Entry> &entries,
                        const QSet<QString> &updates,
                        const std::function<QString(const MapCatalog::Entry &)> &localPath);
QString sizeLabel(qint64 bytes, bool showZero = false);
QString typeLabel(const MapCatalog::Entry &entry);
QString subName(const MapCatalog::Entry &entry);
QString localGroup(const MapCatalog::Entry &entry, bool backedUp);

}
