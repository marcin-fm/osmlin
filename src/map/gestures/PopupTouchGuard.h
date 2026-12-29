#pragma once

#include <QEvent>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtQml/qqmlregistration.h>

// Observe window touch lifetime before Controls can dismiss an overlay.
// Input continues to its normal receiver; only the map's handlers use blocked.
class PopupTouchGuard : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool popupVisible READ popupVisible WRITE setPopupVisible NOTIFY popupVisibleChanged FINAL)
    Q_PROPERTY(bool blocked READ blocked NOTIFY blockedChanged FINAL)
public:
    PopupTouchGuard()
    {
        connect(this, &QQuickItem::windowChanged, this, [this](QQuickWindow *window) {
            if (m_window)
                m_window->removeEventFilter(this);
            setBlocked(false);
            m_window = window;
            if (window)
                window->installEventFilter(this);
        });
    }

    bool popupVisible() const { return m_popupVisible; }
    void setPopupVisible(bool visible)
    {
        if (m_popupVisible == visible)
            return;
        m_popupVisible = visible;
        emit popupVisibleChanged();
    }
    bool blocked() const { return m_blocked; }

signals:
    void popupVisibleChanged();
    void blockedChanged();

private:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched != m_window)
            return false;
        if (event->type() == QEvent::TouchBegin && m_popupVisible)
            setBlocked(true);
        else if (event->type() == QEvent::TouchEnd || event->type() == QEvent::TouchCancel)
            setBlocked(false);
        return false;
    }
    void setBlocked(bool blocked)
    {
        if (m_blocked == blocked)
            return;
        m_blocked = blocked;
        emit blockedChanged();
    }
    QPointer<QQuickWindow> m_window;
    bool m_popupVisible = false;
    bool m_blocked = false;
};
