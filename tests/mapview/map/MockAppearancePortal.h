#pragma once

#include <QDBusVariant>
#include <QObject>

class MockAppearancePortal : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.Settings")
public slots:
    QDBusVariant Read(const QString &, const QString &) { return QDBusVariant(QVariant::fromValue(uint(1))); }
signals:
    void SettingChanged(const QString &group, const QString &key, const QDBusVariant &value);
};
