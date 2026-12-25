#include "MapTapRuler.h"

MapTapRuler::MapTapRuler(QObject *parent) : QObject(parent)
{
    m_expiry.setSingleShot(true);
    m_expiry.setInterval(4000);
    connect(&m_expiry, &QTimer::timeout, this, &MapTapRuler::expired);
}
unsigned MapTapRuler::begin()
{
    ++m_revision;
    m_active = true;
    m_display = {};
    m_expiry.start();
    emit changed();
    return m_revision;
}

void MapTapRuler::clear()
{
    if (!m_active)
        return;
    m_active = false;
    m_expiry.stop();
    ++m_revision;
    if (!(m_display == MapViewPrivate::RulerDisplay{})) {
        m_display = {};
        emit changed();
    }
}

bool MapTapRuler::publish(unsigned revision, const MapViewPrivate::RulerDisplay &display)
{
    if (!m_active || revision != m_revision || m_display == display)
        return false;
    m_display = display;
    emit changed();
    return true;
}
