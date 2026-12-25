#pragma once

#include "RulerDisplay.h"

#include <QObject>
#include <QTimer>

// GUI-thread owner of one distance-by-tap request and its published result.
class MapTapRuler : public QObject
{
    Q_OBJECT

public:
    explicit MapTapRuler(QObject *parent = nullptr);

    bool active() const { return m_active; }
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
    unsigned m_revision = 0;
    QTimer m_expiry;
};
