#pragma once

#include <QObject>
#include <QtQmlIntegration>

class QGeoSatelliteInfoSource;

class SatelliteStatus : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged FINAL)
    Q_PROPERTY(int used READ used NOTIFY countsChanged FINAL)
    Q_PROPERTY(int inView READ inView NOTIFY countsChanged FINAL)

public:
    explicit SatelliteStatus(QGeoSatelliteInfoSource *source = nullptr, QObject *parent = nullptr);

    bool enabled() const { return m_enabled; }
    int used() const { return m_used; }
    int inView() const { return m_inView; }
    void setEnabled(bool enabled);

signals:
    void enabledChanged();
    void countsChanged();

private:
    void connectSource();
    void setCounts(int used, int inView);

    QGeoSatelliteInfoSource *m_source;
    bool m_enabled = false;
    int m_used = -1;
    int m_inView = -1;
};
