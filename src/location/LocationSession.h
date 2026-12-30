#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QGeoPositionInfoSource>
#include <functional>

class LocationSession : public QObject
{
    Q_OBJECT
public:
    LocationSession(QDBusConnection bus, QString service, QObject *parent);
    virtual void start() = 0;
    virtual void close() = 0;

signals:
    void failed(QGeoPositionInfoSource::Error error);
    void position(const QGeoPositionInfo &fix);

protected:
    using Reply = std::function<void(const QDBusMessage &)>;
    void call(const QString &path, const QString &interface, const QString &method,
              const QVariantList &args, Reply reply);
    void send(const QString &path, const QString &interface, const QString &method,
              const QVariantList &args = {});
    void receive(const QVariantMap &properties);
    void authorized();

    QDBusConnection bus;
    const QString service;
    bool stopped = false;

private:
    bool ready = false;
    QGeoPositionInfo pending;
};

LocationSession *nativeLocationSession(QObject *parent);
LocationSession *portalLocationSession(QObject *parent);
