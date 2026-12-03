#pragma once

#include <QObject>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

class ProcessMemory : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantMap reading READ reading NOTIFY readingChanged FINAL)

public:
    using QObject::QObject;

    QVariantMap reading() const { return m_reading; }
    Q_INVOKABLE void refresh();

signals:
    void readingChanged();

private:
    QVariantMap m_reading;
};
