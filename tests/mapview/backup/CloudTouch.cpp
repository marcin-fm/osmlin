#include "mapview/backup/CloudTouch.h"
#include "mapview/TestSupport.h"

#include <QPointingDevice>
#include <QQuickWindow>
#include <QtTest>

#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

using namespace MapViewTestSupport;

namespace CloudBackupTestSupport {
bool compositorTap(const QPoint &position, qreal scale)
{
    const auto path = qgetenv("XDG_RUNTIME_DIR") + "/osmlin-touch.sock";
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.size() >= int(sizeof(address.sun_path)))
        return false;
    memcpy(address.sun_path, path.constData(), path.size() + 1);
    const int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return false;
    const auto message = QByteArray::number(qRound(position.x() * scale)) + ' '
        + QByteArray::number(qRound(position.y() * scale));
    const bool ok = sendto(fd, message.constData(), message.size(), 0,
                           reinterpret_cast<sockaddr *>(&address), sizeof(address)) == message.size();
    close(fd);
    return ok;
}

bool deliverTap(QQuickWindow *window, QPointingDevice *touch, const QPoint &position,
                TapInputMode inputMode)
{
    if (!window->contentItem()->contains(position))
        return false;
    if (inputMode == TapInputMode::CompositorWhenConfigured
        && qEnvironmentVariableIsSet("OSMLIN_COMPOSITOR_TOUCH"))
        return compositorTap(position, window->devicePixelRatio());

    QTest::touchEvent(window, touch).press(0, position, window);
    QTest::touchEvent(window, touch).release(0, position, window);
    return true;
}

bool tapControl(QQuickWindow *window, QPointingDevice *touch, const char *name,
                TapInputMode inputMode)
{
    QQuickItem *control = nullptr;
    const bool ready = QTest::qWaitFor([&] {
        control = sceneItem(window->contentItem(), QString::fromLatin1(name));
        return control && control->isVisible() && control->isEnabled();
    }, 5000);
    if (!ready)
        return false;

    return deliverTap(window, touch, sceneCenter(control), inputMode);
}

}
