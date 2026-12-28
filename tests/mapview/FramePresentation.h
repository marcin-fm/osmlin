#pragma once

#include <QQuickWindow>
#include <QTest>

namespace MapViewTestSupport {

enum class FrameRequest { Update, RequestUpdate };

// Use a fresh receiver for every observation. A previous frame's queued
// notification must not satisfy a later wait after another gesture.
inline bool waitForFramePresentation(QQuickWindow *window,
                                     FrameRequest request = FrameRequest::Update)
{
    // frameSwapped may originate on the render thread. Deliver on the test
    // thread and discard any queued notifications before the flag expires.
    bool presented = false;
    QObject context;
    if (!QObject::connect(window, &QQuickWindow::frameSwapped, &context,
                          [&presented] { presented = true; }, Qt::QueuedConnection))
        return false;
    if (request == FrameRequest::RequestUpdate)
        window->requestUpdate();
    else
        window->update();
    return QTest::qWaitFor([&presented] { return presented; });
}

} // namespace MapViewTestSupport
