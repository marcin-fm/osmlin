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
    static QVariantList classChoices(const OsmAnd::IMapStyle &style);
    static RouteLayers fromSettings(const QVariantMap &settings);

    QVariantMap settings() const;
    bool setEnabled(const QString &id, bool enabled, const OsmAnd::IMapStyle *style = nullptr);
    bool setOption(const QString &id, const QString &value);
    bool setClassEnabled(const QString &id, bool enabled);
    void addTo(QHash<QString, QString> &settings, const OsmAnd::IMapStyle &style) const;
    bool operator==(const RouteLayers &other) const
    {
        return m_enabled == other.m_enabled && m_options == other.m_options && m_classes == other.m_classes;
    }

private:
    QStringList m_enabled;
    QHash<QString, QString> m_options;
    QVariantMap m_classes;
};
