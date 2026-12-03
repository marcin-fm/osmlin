#include "ScreenWake.h"
#include "settings/ApplicationProfiles.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QEvent>
#include <QGuiApplication>

ScreenWake::ScreenWake(ApplicationProfiles &profiles, ScreenWakeBackend &backend, QObject *parent)
    : QObject(parent), m_profiles(profiles), m_backend(backend)
{
    qApp->installEventFilter(this);
    m_interactionTimer.setSingleShot(true);
    m_instructionTimer.setSingleShot(true);
    connect(&m_interactionTimer, &QTimer::timeout, this, &ScreenWake::refresh);
    connect(&m_instructionTimer, &QTimer::timeout, this, &ScreenWake::refresh);
    const auto changed = [this] {
        m_interactionTimer.stop();
        m_instructionTimer.stop();
        if (m_visible && !m_profiles.systemScreenTimeout() && m_profiles.screenWakeSeconds() > 0)
            m_interactionTimer.start(m_profiles.screenWakeSeconds() * 1000);
        refresh();
    };
    connect(&profiles, &ApplicationProfiles::activeChanged, this, changed);
    connect(&profiles, &ApplicationProfiles::screenWakeChanged, this, changed);
}

bool ScreenWake::eventFilter(QObject *, QEvent *event)
{
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::TouchBegin:
    case QEvent::KeyPress:
    case QEvent::Wheel:
        interaction();
        break;
    default:
        break;
    }
    return false;
}

ScreenWake::~ScreenWake()
{
    if (m_held) m_backend.release();
}

void ScreenWake::setVisible(bool visible)
{
    if (m_visible == visible) return;
    m_visible = visible;
    m_interactionTimer.stop();
    m_instructionTimer.stop();
    if (visible && !m_profiles.systemScreenTimeout() && m_profiles.screenWakeSeconds() > 0)
        m_interactionTimer.start(m_profiles.screenWakeSeconds() * 1000);
    refresh();
}

void ScreenWake::interaction()
{
    if (!m_visible || m_profiles.systemScreenTimeout() || !m_profiles.screenWakeSeconds()) return;
    m_interactionTimer.start(m_profiles.screenWakeSeconds() * 1000);
    refresh();
}

void ScreenWake::instruction()
{
    if (!m_visible || !m_profiles.screenWakeInstructions()) return;
    // Linux desktops do not expose a portable system screen timeout. Bound the
    // temporary hold when using it rather than keeping the display on forever.
    const int seconds = m_profiles.systemScreenTimeout() ? 15 : m_profiles.screenWakeSeconds();
    if (seconds > 0) m_instructionTimer.start(seconds * 1000);
    refresh();
}

void ScreenWake::clearInstruction()
{
    m_instructionTimer.stop();
    refresh();
}

void ScreenWake::refresh()
{
    const bool wanted = m_visible && ((!m_profiles.systemScreenTimeout()
        && (m_profiles.screenWakeSeconds() == 0 || m_interactionTimer.isActive()))
        || m_instructionTimer.isActive());
    if (wanted && !m_held) m_held = m_backend.acquire();
    else if (!wanted && m_held) {
        m_backend.release();
        m_held = false;
    }
}

DesktopScreenWake::~DesktopScreenWake() { release(); }

bool DesktopScreenWake::acquire()
{
    if (m_held) return true;
    QDBusInterface service(QStringLiteral("org.freedesktop.ScreenSaver"),
                           QStringLiteral("/org/freedesktop/ScreenSaver"),
                           QStringLiteral("org.freedesktop.ScreenSaver"),
                           QDBusConnection::sessionBus());
    service.setTimeout(1000);
    const QDBusReply<uint> reply = service.call(QStringLiteral("Inhibit"),
                                                QStringLiteral("osmlin"),
                                                QStringLiteral("Navigation display"));
    if (reply.isValid()) {
        m_cookie = reply.value();
        m_sessionManager = false;
    } else {
        QDBusInterface session(QStringLiteral("org.gnome.SessionManager"),
                               QStringLiteral("/org/gnome/SessionManager"),
                               QStringLiteral("org.gnome.SessionManager"),
                               QDBusConnection::sessionBus());
        session.setTimeout(1000);
        const QDBusReply<uint> fallback = session.call(QStringLiteral("Inhibit"),
            QStringLiteral("osmlin"), uint(0), QStringLiteral("Navigation display"), uint(8));
        if (!fallback.isValid()) return false;
        m_cookie = fallback.value();
        m_sessionManager = true;
    }
    m_held = true;
    return true;
}

void DesktopScreenWake::release()
{
    if (!m_held) return;
    const auto name = m_sessionManager ? QStringLiteral("org.gnome.SessionManager")
                                       : QStringLiteral("org.freedesktop.ScreenSaver");
    const auto path = m_sessionManager ? QStringLiteral("/org/gnome/SessionManager")
                                       : QStringLiteral("/org/freedesktop/ScreenSaver");
    QDBusInterface service(name, path, name,
                           QDBusConnection::sessionBus());
    service.setTimeout(1000);
    service.call(m_sessionManager ? QStringLiteral("Uninhibit") : QStringLiteral("UnInhibit"), m_cookie);
    m_held = false;
}
