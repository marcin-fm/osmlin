#pragma once

#include "PoiFilterRules.h"

#include <QMap>
#include <QObject>

class QSettings;

// Owns the persisted user filters and recent filter keys. Search selection and
// scheduling remain with MapSearch.
class PoiFilterStore : public QObject
{
    Q_OBJECT
public:
    explicit PoiFilterStore(const PoiFilterRules &rules);

    void setSettings(QSettings &settings);
    const QMap<QString, PoiFilterDefinition> &filters() const { return m_filters; }
    const QStringList &recent() const { return m_recent; }
    quint64 recentRevision() const { return m_recentRevision; }
    quint64 binding() const { return m_binding; }
    const QMap<QString, PoiFilterDefinition> &committed() const
    {
        return m_previous ? *m_previous : m_filters;
    }
    quint64 version(const QString &key) const { return m_versions.value(key); }
    void setLoadedRecent(const QStringList &recent);
    QString error() const { return m_error; }
    void setError(const QString &error);
    QVariantMap filter(const QString &id) const;
    QString save(const QString &id, const QString &title, const QString &name,
                 const QVariantMap &categories, const QVariantMap &conditions);
    bool remove(const QString &id);
    bool saveRecent(const QStringList &recent);

signals:
    void errorChanged();
    void recentChanged();

private:
    bool beginEdit();
    bool commitEdit(const QMap<QString, PoiFilterDefinition> &previous);
    bool saveSetting(const QString &key, const QVariant &value, const QString &error);

    const PoiFilterRules &m_rules;
    QSettings *m_settings = nullptr;
    QMap<QString, PoiFilterDefinition> m_filters;
    quint64 m_filterRevision = 0;
    quint64 m_binding = 0;
    QMap<QString, quint64> m_versions;
    const QMap<QString, PoiFilterDefinition> *m_previous = nullptr;
    QStringList m_recent;
    quint64 m_recentRevision = 0;
    QString m_error;
};
