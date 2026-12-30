#include "LocationSession.h"

#include <QDBusObjectPath>
#include <QUuid>

namespace {
const QString desktop = QStringLiteral("/org/freedesktop/portal/desktop");
const QString location = QStringLiteral("org.freedesktop.portal.Location");
const QString session = QStringLiteral("org.freedesktop.portal.Session");
const QString request = QStringLiteral("org.freedesktop.portal.Request");

class PortalLocationSession final : public LocationSession
{
    Q_OBJECT
public:
    explicit PortalLocationSession(QObject *parent)
        : LocationSession(QDBusConnection::sessionBus(), "org.freedesktop.portal.Desktop", parent) {}

    void start() override
    {
        const auto token = QUuid::createUuid().toString(QUuid::Id128);
        const auto sender = bus.baseService().mid(1).replace('.', '_');
        sessionPath = desktop + "/session/" + sender + "/" + token;
        requestPath = desktop + "/request/" + sender + "/" + token;
        // Subscribe before Start: Response may arrive before the method reply.
        if (!bus.connect(service, desktop, location, "LocationUpdated", this,
                         SLOT(updated(QDBusObjectPath,QVariantMap)))
            || !bus.connect(service, sessionPath, session, "Closed", this, SLOT(closed()))
            || !bus.connect(service, requestPath, request, "Response", this, SLOT(response(uint,QVariantMap)))) {
            emit failed(QGeoPositionInfoSource::ClosedError);
            return;
        }
        const QVariantMap options{{"session_handle_token", token}, {"accuracy", 5u}};
        call(desktop, location, "CreateSession", {options}, [this, token](const QDBusMessage &reply) {
            const auto handle = reply.arguments().value(0).value<QDBusObjectPath>();
            if (handle.path() != sessionPath) {
                sessionPath = handle.path();
                emit failed(QGeoPositionInfoSource::ClosedError);
                return;
            }
            requesting = true;
            const QVariantMap options{{"handle_token", token}};
            call(desktop, location, "Start", {QVariant::fromValue(handle), QString(), options},
                 [this](const QDBusMessage &started) {
                const auto path = started.arguments().value(0).value<QDBusObjectPath>().path();
                if (path != requestPath) {
                    requestPath = path;
                    emit failed(QGeoPositionInfoSource::ClosedError);
                }
            });
        });
    }

    void close() override
    {
        if (stopped)
            return;
        stopped = true;
        if (requesting && !requestPath.isEmpty())
            send(requestPath, request, "Close");
        if (!sessionPath.isEmpty())
            send(sessionPath, session, "Close");
    }

private slots:
    void updated(const QDBusObjectPath &handle, const QVariantMap &values)
    {
        if (!stopped && handle.path() == sessionPath)
            receive(values);
    }

    void response(uint result, const QVariantMap &)
    {
        if (!requesting || stopped)
            return;
        requesting = false;
        if (result == 0)
            authorized();
        else
            emit failed(result == 1 ? QGeoPositionInfoSource::AccessError : QGeoPositionInfoSource::ClosedError);
    }

    void closed() { emit failed(QGeoPositionInfoSource::ClosedError); }

private:
    QString sessionPath, requestPath;
    bool requesting = false;
};
}

LocationSession *portalLocationSession(QObject *parent)
{
    return new PortalLocationSession(parent);
}

#include "PortalLocationSession.moc"
