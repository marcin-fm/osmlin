#pragma once

#include "RulerDisplay.h"

#include <QObject>
#include <QTimer>

// GUI-thread owner of one distance-by-tap request and its published result.
class MapTapRuler : public QObject
{
    Q_OBJECT

public:
    enum class TapAction { Ignore, Measure, ZoomOut };

    explicit MapTapRuler(QObject *parent = nullptr);

    bool active() const { return m_active; }
    bool enabled() const { return m_enabled; }
    bool large() const { return m_large; }
    bool setEnabled(bool enabled);
    bool setLarge(bool large);
    TapAction twoFingerTap(bool mapAvailable) const;
    unsigned revision() const { return m_revision; }
    const MapViewPrivate::RulerDisplay &display() const { return m_display; }

    unsigned begin();
    void clear();
    bool publish(unsigned revision, const MapViewPrivate::RulerDisplay &display);

signals:
    void changed();
    void expired();

private:
    MapViewPrivate::RulerDisplay m_display;
    bool m_active = false;
    bool m_enabled = false;
    bool m_large = false;
    unsigned m_revision = 0;
    QTimer m_expiry;
};
