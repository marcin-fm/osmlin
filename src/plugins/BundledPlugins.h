#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QSettings;
class ApplicationProfiles;

class BundledPlugins final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(QVariantList catalog READ catalog CONSTANT FINAL)
    Q_PROPERTY(QStringList activeIds READ activeIds NOTIFY activeIdsChanged FINAL)

public:
    explicit BundledPlugins(QSettings &settings, ApplicationProfiles *profiles = nullptr);

    QVariantList catalog() const;
    QStringList activeIds() const { return m_activeIds; }
    Q_INVOKABLE bool setEnabled(const QString &id, bool enabled);

signals:
    void activeIdsChanged();

private:
    QSettings &m_settings;
    ApplicationProfiles *m_profiles;
    QStringList m_activeIds;
};
