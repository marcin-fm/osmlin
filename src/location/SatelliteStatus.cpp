#include "SatelliteStatus.h"

#include <QGeoSatelliteInfoSource>

SatelliteStatus::SatelliteStatus(QGeoSatelliteInfoSource *source, QObject *parent)
    : QObject(parent), m_source(source)
{
    if (m_source) {
        m_source->setParent(this);
        connectSource();
    }
}

void SatelliteStatus::setEnabled(bool enabled)
{
    if (m_enabled == enabled)
        return;
    m_enabled = enabled;
    if (enabled) {
        if (!m_source) {
            m_source = QGeoSatelliteInfoSource::createDefaultSource(this);
            if (m_source)
                connectSource();
        }
        if (m_source)
            m_source->startUpdates();
    } else {
        if (m_source)
            m_source->stopUpdates();
        setCounts(-1, -1);
    }
    emit enabledChanged();
}

void SatelliteStatus::connectSource()
{
    connect(m_source, &QGeoSatelliteInfoSource::satellitesInUseUpdated, this, [this](const auto &satellites) {
        if (m_enabled)
            setCounts(int(satellites.size()), m_inView);
    });
    connect(m_source, &QGeoSatelliteInfoSource::satellitesInViewUpdated, this, [this](const auto &satellites) {
        if (m_enabled)
            setCounts(m_used, int(satellites.size()));
    });
    connect(m_source, &QGeoSatelliteInfoSource::errorOccurred, this, [this](auto error) {
        if (error != QGeoSatelliteInfoSource::NoError)
            setCounts(-1, -1);
    });
}

void SatelliteStatus::setCounts(int used, int inView)
{
    if (m_used == used && m_inView == inView)
        return;
    m_used = used;
    m_inView = inView;
    emit countsChanged();
}
