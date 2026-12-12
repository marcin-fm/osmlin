#pragma once

#include <QCoreApplication>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QWheelEvent>
#include <QtQml/qqmlregistration.h>

class TouchpadScroll : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem *view READ view WRITE setView FINAL)
public:
    TouchpadScroll()
    {
        connect(this, &QQuickItem::windowChanged, this, [this](QQuickWindow *window) {
            if (m_window)
                m_window->removeEventFilter(this);
            m_window = window;
            if (window)
                window->installEventFilter(this);
        });
    }

    QQuickItem *view() const { return m_view; }
    void setView(QQuickItem *view)
    {
        if (m_view == view)
            return;
        if (m_view)
            m_view->removeEventFilter(this);
        m_view = view;
        if (view)
            view->installEventFilter(this);
    }

private:
    bool eventFilter(QObject *target, QEvent *event) override
    {
        if (event->type() != QEvent::Wheel || !isEnabled() || !isVisible())
            return false;
        auto *wheel = static_cast<QWheelEvent *>(event);
        const auto delta = wheel->pixelDelta();
        // Wayland can identify a finger scroll as a synthesized mouse event.
        if ((wheel->deviceType() != QInputDevice::DeviceType::TouchPad
             && wheel->source() != Qt::MouseEventSynthesizedBySystem)
            || (wheel->phase() != Qt::ScrollUpdate && wheel->phase() != Qt::ScrollMomentum)
            || wheel->modifiers() || wheel->buttons()
            || qAbs(delta.y()) <= qAbs(delta.x()))
            return false;
        auto *view = m_view.data();
        if (!view || !view->isVisible() || !view->isEnabled() || !view->property("interactive").toBool())
            return false;
        if (target == m_window) {
            if (!view->contains(view->mapFromScene(wheel->position())))
                return false;
            // Qt Quick treats angle-less updates after an accepted event as duplicates.
            if (wheel->angleDelta().isNull() && wheel->phase() == Qt::ScrollUpdate) {
                QWheelEvent update(wheel->position(), wheel->globalPosition(), delta, delta,
                                   wheel->buttons(), wheel->modifiers(), wheel->phase(), wheel->inverted(),
                                   wheel->source(), wheel->pointingDevice());
                update.setTimestamp(wheel->timestamp());
                QCoreApplication::sendEvent(target, &update);
                wheel->setAccepted(update.isAccepted());
                return true;
            }
            return false;
        }
        // Let Qt pick the receiver first: controls, nested views and popups
        // must get their normal chance to accept the event.
        if (target != view)
            return false;
        const auto origin = view->property("originY").toReal();
        const auto top = origin - view->property("topMargin").toReal();
        const auto bottom = origin + view->property("contentHeight").toReal()
                            + view->property("bottomMargin").toReal() - view->height();
        if (bottom <= top)
            return false;
        const auto y = view->property("contentY").toReal();
        const auto next = qBound(top, y - delta.y(), bottom);
        if (next == y)
            return false;
        view->setProperty("contentY", next);
        wheel->accept();
        return true;
    }

    QPointer<QQuickWindow> m_window;
    QPointer<QQuickItem> m_view;
};
