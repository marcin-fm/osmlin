#include "MapTapRuler.h"

MapTapRuler::MapTapRuler(QObject *parent) : QObject(parent)
{
    m_expiry.setSingleShot(true);
    m_expiry.setInterval(4000);
    connect(&m_expiry, &QTimer::timeout, this, &MapTapRuler::expired);
}

bool MapTapRuler::setEnabled(bool enabled)
{
    if (m_enabled == enabled)
        return false;
    m_enabled = enabled;
    return true;
}

bool MapTapRuler::setLarge(bool large)
{
    if (m_large == large)
        return false;
    m_large = large;
    return true;
}

MapTapRuler::TapAction MapTapRuler::twoFingerTap(bool mapAvailable) const
{
    if (!mapAvailable)
        return TapAction::Ignore;
    return m_enabled ? TapAction::Measure : TapAction::ZoomOut;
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
