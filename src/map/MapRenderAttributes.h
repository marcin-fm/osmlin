#pragma once

#include <QHash>
#include <QStringList>
#include <QVariant>

namespace OsmAnd { class IMapStyle; }

namespace MapRenderAttributes {
QStringList normalizeOptions(QStringList options);
QVariantMap merged(const QStringList &options, const QVariantMap &attributes);
void suppressTransport(QStringList &options, QVariantMap &attributes, const QVariantList &transportChoices);
QVariantList choices(const OsmAnd::IMapStyle &style, const QString &group);
bool setValue(QVariantMap &settings, const OsmAnd::IMapStyle &style,
              const QString &id, const QString &value, bool defaultLighting = false);
void apply(QHash<QString, QString> &renderSettings, const OsmAnd::IMapStyle &style,
           const QVariantMap &settings);
}
