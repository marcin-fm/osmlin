#pragma once

#include "routing/RouteProvider.h"

class QSettings;

// Owns the persisted online-provider configuration. Notifications and route
// calculation remain with the planner.
class OnlineRoutingConfiguration
{
public:
    OnlineRoutingConfiguration(QSettings *settings, const QString &profile)
        : m_settings(settings), m_profile(profile) {}

    QString provider() const;
    QStringList instances() const;
    QString instance() const;
    QString instanceName(const QString &id) const;
    QString value(const QString &provider, const QString &field) const;
    bool flag(const QString &field) const;
    RouteProvider::Options apply(RouteProvider::Options options) const;

    bool setProvider(const QString &provider);
    bool selectInstance(const QString &id);
    bool addInstance();
    bool removeInstance();
    bool setInstanceName(const QString &name);
    bool setValue(const QString &provider, const QString &field, const QString &value);
    bool setFlag(const QString &field, bool value);

private:
    QString key(const QString &provider, const QString &field) const;
    QSettings *m_settings;
    QString m_profile;
};
