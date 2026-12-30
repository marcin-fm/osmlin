#include "LocationSession.h"

#include <QDBusArgument>
#include <QDBusPendingReply>
#include <QGuiApplication>
#include <QPointer>

namespace {
const QString manager = QStringLiteral("org.freedesktop.GeoClue2.Manager");
const QString managerPath = QStringLiteral("/org/freedesktop/GeoClue2/Manager");
const QString client = QStringLiteral("org.freedesktop.GeoClue2.Client");
const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");

class NativeLocationSession final : public LocationSession
{
    Q_OBJECT
public:
    explicit NativeLocationSession(QObject *parent)
        : LocationSession(QDBusConnection::systemBus(), "org.freedesktop.GeoClue2", parent) {}

    void start() override
    {
        // A cancelled creation can still return a new server-side client.
        // Keep only the cleanup callback alive across a stop/restart.
        const auto message = QDBusMessage::createMethodCall(service, managerPath, manager, "CreateClient");
        auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(message), qApp);
        connect(watcher, &QDBusPendingCallWatcher::finished, watcher,
                [self = QPointer(this), connection = bus, destination = service](auto *completed) {
            completed->deleteLater();
            const QDBusPendingReply<QDBusObjectPath> reply = *completed;
            if (!self || self->stopped) {
                if (reply.isValid()) {
                    auto remove = QDBusMessage::createMethodCall(destination, managerPath, manager, "DeleteClient");
                    remove.setAutoStartService(false);
                    connection.send(remove << QVariant::fromValue(reply.value()));
                }
                return;
            }
            if (!reply.isValid()) {
                emit self->failed(QGeoPositionInfoSource::ClosedError);
                return;
            }
            self->configure(reply.value().path());
        });
    }

    void close() override
    {
        if (stopped)
            return;
        stopped = true;
        if (!path.isEmpty()) {
            send(path, client, "Stop");
            send(managerPath, manager, "DeleteClient", {QVariant::fromValue(QDBusObjectPath(path))});
        }
    }

private:
    QString path;

    void configure(const QString &clientPath)
    {
        path = clientPath;
        if (!bus.connect(service, path, client, "LocationUpdated", this,
                         SLOT(updated(QDBusObjectPath,QDBusObjectPath)))
            || !bus.connect(service, path, properties, "PropertiesChanged", this,
                            SLOT(changed(QString,QVariantMap,QStringList)))) {
            emit failed(QGeoPositionInfoSource::ClosedError);
            return;
        }
        set("DesktopId", QGuiApplication::desktopFileName(), [this](const auto &) {
            // GeoClue EXACT is 8, even when only CITY is currently available.
            set("RequestedAccuracyLevel", 8u, [this](const auto &) {
                call(path, client, "Start", {}, [this](const auto &) { authorized(); });
            });
        });
    }

    void set(const QString &key, const QVariant &value, Reply reply)
    {
        call(path, properties, "Set", {client, key, QVariant::fromValue(QDBusVariant(value))}, reply);
    }

private slots:
    void updated(const QDBusObjectPath &, const QDBusObjectPath &location)
    {
        if (stopped || location.path() == "/")
            return;
        call(location.path(), properties, "GetAll", {QStringLiteral("org.freedesktop.GeoClue2.Location")},
             [this](const QDBusMessage &reply) {
            receive(qdbus_cast<QVariantMap>(reply.arguments().value(0)));
        });
    }

    void changed(const QString &interface, const QVariantMap &values, const QStringList &)
    {
        if (interface == client && values.contains("Active") && !values.value("Active").toBool())
            emit failed(QGeoPositionInfoSource::AccessError);
    }
};
}

LocationSession *nativeLocationSession(QObject *parent)
{
    return new NativeLocationSession(parent);
}

#include "NativeLocationSession.moc"
