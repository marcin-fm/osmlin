#pragma once

#include <QPoint>
#include <QtGlobal>

class QPointingDevice;
class QQuickWindow;

namespace CloudBackupTestSupport {
enum class TapInputMode { QtTouch, CompositorWhenConfigured };

bool compositorTap(const QPoint &position, qreal scale);
bool deliverTap(QQuickWindow *window, QPointingDevice *touch, const QPoint &position,
                TapInputMode inputMode);
bool tapControl(QQuickWindow *window, QPointingDevice *touch, const char *name,
                TapInputMode inputMode = TapInputMode::QtTouch);
}
