#pragma once

#include <QHash>
#include <QVariant>

namespace OsmAnd { class IMapStyle; }

namespace MapRenderAttributes {
QVariantList choices(const OsmAnd::IMapStyle &style, const QString &group);
bool setValue(QVariantMap &settings, const OsmAnd::IMapStyle &style,
              const QString &id, const QString &value, bool defaultLighting = false);
void apply(QHash<QString, QString> &renderSettings, const OsmAnd::IMapStyle &style,
           const QVariantMap &settings);
}
