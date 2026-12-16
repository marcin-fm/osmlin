#pragma once

#include <QHash>
#include <QStringList>
#include <QVariant>

namespace OsmAnd { class IMapStyle; }

namespace MapRenderAttributes {
inline const QString transportStopsOption = QStringLiteral("transportStops");

QStringList normalizeOptions(QStringList options);
QVariantMap merged(const QStringList &options, const QVariantMap &attributes);
void suppressTransport(QStringList &options, QVariantMap &attributes, const QVariantList &transportChoices);
QVariantList choices(const OsmAnd::IMapStyle &style, const QString &group);
bool setValue(QVariantMap &settings, const OsmAnd::IMapStyle &style,
              const QString &id, const QString &value, bool defaultLighting = false);
QHash<QString, QString> baseSettings(const QStringList &options, bool night, int contourZoom);
void apply(QHash<QString, QString> &renderSettings, const OsmAnd::IMapStyle &style,
           const QVariantMap &settings);
}
