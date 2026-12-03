#include "BackgroundNotifications.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QVariantMap>

namespace {
const QString service = QStringLiteral("org.freedesktop.Notifications");
const QString path = QStringLiteral("/org/freedesktop/Notifications");
const QString iface = QStringLiteral("org.freedesktop.Notifications");
}

BackgroundNotifications::BackgroundNotifications(const QDBusConnection &bus, QObject *parent)
    : QObject(parent), m_bus(bus)
{
    m_bus.connect(service, path, iface, QStringLiteral("ActionInvoked"),
                  this, SLOT(invoked(uint,QString)));
    m_bus.connect(service, path, iface, QStringLiteral("NotificationClosed"),
                  this, SLOT(closed(uint,uint)));
    m_serviceWatcher = new QDBusServiceWatcher(service, m_bus,
        QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(m_serviceWatcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
        ++m_ownerGeneration;
        for (auto it = m_entries.begin(); it != m_entries.end(); ++it) {
            it->id = 0;
            if (it->active)
                it->dirty = true;
        }
        if (owner.isEmpty()) {
            emit unavailable(tr("The notification service stopped."));
        } else {
            const auto operations = m_entries.keys();
            for (const auto &operation : operations)
                send(operation);
        }
    });
}

BackgroundNotifications::~BackgroundNotifications()
{
    for (const auto &entry : m_entries) {
        if (entry.id) {
            auto message = QDBusMessage::createMethodCall(service, path, iface, QStringLiteral("CloseNotification"));
            message << entry.id;
            m_bus.asyncCall(message);
        }
    }
}

void BackgroundNotifications::update(const QString &operation, const QString &title, const QString &text,
                                     const QStringList &actions, int progress)
{
    auto &entry = m_entries[operation];
    if (entry.active && entry.title == title && entry.text == text && entry.actions == actions
        && entry.progress == progress && (entry.id || entry.pending))
        return;
    entry.active = true;
    entry.title = title;
    entry.text = text;
    entry.actions = actions;
    entry.progress = progress;
    entry.dirty = true;
    send(operation);
}

void BackgroundNotifications::remove(const QString &operation)
{
    auto it = m_entries.find(operation);
    if (it == m_entries.end())
        return;
    it->active = false;
    it->dirty = true;
    send(operation);
}

void BackgroundNotifications::showResult(const QString &title, const QString &text)
{
    const QVariantMap hints{{QStringLiteral("desktop-entry"), QStringLiteral("osmlin")}};
    auto message = QDBusMessage::createMethodCall(service, path, iface, QStringLiteral("Notify"));
    message << QStringLiteral("osmlin") << uint(0) << QStringLiteral("osmlin")
            << title << text.toHtmlEscaped() << QStringList{} << hints << -1;
    m_bus.asyncCall(message);
}

void BackgroundNotifications::send(const QString &operation)
{
    auto it = m_entries.find(operation);
    if (it == m_entries.end() || it->pending || !it->dirty)
        return;
    it->dirty = false;
    if (!it->active) {
        if (it->id) {
            auto message = QDBusMessage::createMethodCall(service, path, iface, QStringLiteral("CloseNotification"));
            message << it->id;
            m_bus.asyncCall(message);
        }
        m_entries.erase(it);
        reportAvailability();
        return;
    }
    QVariantMap hints;
    hints.insert(QStringLiteral("desktop-entry"), QStringLiteral("osmlin"));
    hints.insert(QStringLiteral("resident"), true);
    if (it->progress >= 0)
        hints.insert(QStringLiteral("value"), qBound(0, it->progress, 100));
    auto message = QDBusMessage::createMethodCall(service, path, iface, QStringLiteral("Notify"));
    message << QStringLiteral("osmlin") << it->id << QStringLiteral("osmlin")
            << it->title << it->text << it->actions << hints << 0;
    it->pending = true;
    const auto generation = m_ownerGeneration;
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, operation, generation] {
        QDBusPendingReply<uint> reply = *watcher;
        watcher->deleteLater();
        auto entry = m_entries.find(operation);
        if (entry == m_entries.end())
            return;
        entry->pending = false;
        if (generation != m_ownerGeneration) {
            send(operation);
            return;
        }
        if (reply.isError()) {
            emit unavailable(reply.error().message());
        } else {
            entry->id = reply.value();
            reportAvailability();
        }
        send(operation);
    });
}

void BackgroundNotifications::reportAvailability()
{
    bool active = false;
    for (const auto &entry : m_entries) {
        if (entry.active) {
            active = true;
            if (!entry.id || entry.pending || entry.dirty)
                return;
        }
    }
    if (active)
        emit available();
}

void BackgroundNotifications::invoked(uint id, const QString &actionName)
{
    for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it) {
        if (it->active && it->id == id && (actionName == QLatin1String("default")
            || (it->actions.contains(actionName) && it->actions.indexOf(actionName) % 2 == 0))) {
            emit action(it.key(), actionName);
            return;
        }
    }
}

void BackgroundNotifications::closed(uint id, uint)
{
    for (auto it = m_entries.begin(); it != m_entries.end(); ++it) {
        if (it->id == id) {
            it->id = 0;
            if (it->active)
                emit unavailable(tr("An active operation notification was closed."));
            return;
        }
    }
}
