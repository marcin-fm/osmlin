#pragma once

#include <QByteArray>
#include <QFile>
#include <QMap>
#include <QString>
#include <QVector>
#include <cerrno>
#include <cstring>
#include <sys/inotify.h>
#include <unistd.h>

// Test-only, non-recursive watches. Each directory of interest is registered
// separately; callers must drain and validate the probe before exercising copy.
class CopyEventWatch
{
public:
    struct Event {
        int watch;
        quint32 mask;
        quint32 cookie;
        QByteArray name;
    };

    CopyEventWatch() : m_fd(::inotify_init1(IN_NONBLOCK | IN_CLOEXEC)) {}
    ~CopyEventWatch() { if (m_fd >= 0) ::close(m_fd); }
    CopyEventWatch(const CopyEventWatch &) = delete;
    CopyEventWatch &operator=(const CopyEventWatch &) = delete;

    int add(const QString &path)
    {
        if (m_fd < 0)
            return -1;
        constexpr auto mask = IN_CREATE | IN_DELETE | IN_MODIFY | IN_CLOSE_WRITE
            | IN_MOVED_FROM | IN_MOVED_TO | IN_ATTRIB;
        const int wd = ::inotify_add_watch(m_fd, QFile::encodeName(path).constData(), mask);
        if (wd < 0 || m_watches.contains(wd))
            return -1;
        m_watches.insert(wd, path);
        return wd;
    }

    bool drain(QVector<Event> &events, QString &error)
    {
        alignas(inotify_event) char buffer[8192];
        for (;;) {
            const auto count = ::read(m_fd, buffer, sizeof(buffer));
            if (count < 0 && errno == EINTR)
                continue;
            if (count < 0 && errno == EAGAIN)
                return true;
            if (count <= 0) {
                error = QStringLiteral("inotify read failed");
                return false;
            }
            for (ssize_t offset = 0; offset < count;) {
                if (count - offset < ssize_t(sizeof(inotify_event))) {
                    error = QStringLiteral("truncated inotify header");
                    return false;
                }
                const auto *event = reinterpret_cast<const inotify_event *>(buffer + offset);
                const auto size = ssize_t(sizeof(inotify_event)) + event->len;
                if (size > count - offset || (event->mask & (IN_Q_OVERFLOW | IN_IGNORED))
                    || !m_watches.contains(event->wd)
                    || (event->len && !std::memchr(event->name, '\0', event->len))) {
                    error = QStringLiteral("invalid, unknown or lost inotify event");
                    return false;
                }
                events.append({event->wd, event->mask, event->cookie,
                               event->len ? QByteArray(event->name) : QByteArray{}});
                offset += size;
            }
        }
    }

private:
    int m_fd;
    QMap<int, QString> m_watches;
};
