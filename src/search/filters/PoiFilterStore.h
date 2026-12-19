#pragma once

#include "search/MapSearch.h"
#include "PoiFilterRules.h"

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
    const QMap<QString, MapSearch::CustomFilter> &filters() const { return m_filters; }
    const QStringList &recent() const { return m_recent; }
    void setLoadedRecent(const QStringList &recent) { m_recent = recent; }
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
    bool saveFilters();
    bool saveSetting(const QString &key, const QVariant &value, const QString &error);

    const PoiFilterRules &m_rules;
    QSettings *m_settings = nullptr;
    QMap<QString, MapSearch::CustomFilter> m_filters;
    QStringList m_recent;
    QString m_error;
};
