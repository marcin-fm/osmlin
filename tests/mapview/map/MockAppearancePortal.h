#pragma once

#include <QDBusVariant>
#include <QDBusContext>
#include <QDBusMessage>
#include <QObject>
#include <functional>

class MockAppearancePortal : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.Settings")
public:
    std::function<void(QDBusMessage)> defer;
public slots:
    QDBusVariant Read(const QString &, const QString &)
    {
        if (defer) {
            setDelayedReply(true);
            defer(message());
        }
        return QDBusVariant(QVariant::fromValue(uint(1)));
    }
signals:
    void SettingChanged(const QString &group, const QString &key, const QDBusVariant &value);
};
