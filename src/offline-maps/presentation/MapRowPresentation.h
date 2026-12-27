#pragma once

#include "offline-maps/MapCatalog.h"

namespace MapRowPresentation {

QString sizeLabel(qint64 bytes, bool showZero = false);
QString typeLabel(const MapCatalog::Entry &entry);
QString subName(const MapCatalog::Entry &entry);
QString localGroup(const MapCatalog::Entry &entry, bool backedUp);

}
