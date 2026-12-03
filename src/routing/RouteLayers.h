#pragma once

#include <QHash>
#include <QStringList>
#include <QVariantMap>

namespace OsmAnd {
class IMapStyle;
}

class RouteLayers
{
public:
    static QVariantList choices(const OsmAnd::IMapStyle &style);
    static RouteLayers fromSettings(const QVariantMap &settings);

    QVariantMap settings() const;
    bool setEnabled(const QString &id, bool enabled);
    bool setOption(const QString &id, const QString &value);
    void addTo(QHash<QString, QString> &settings, const OsmAnd::IMapStyle &style) const;
    bool operator==(const RouteLayers &other) const
    {
        return m_enabled == other.m_enabled && m_options == other.m_options;
    }

private:
    QStringList m_enabled;
    QHash<QString, QString> m_options;
};
