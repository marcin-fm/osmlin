#pragma once

#include "AisDecoder.h"
#include <QObject>
#include <QPointF>
#include <QHash>
#include <QVariantList>
#include <QtQmlIntegration>
#include <QTcpSocket>
#include <QUdpSocket>
#include <QTimer>

class QSettings;

class AisReceiver : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(QString protocol READ protocol WRITE setProtocol NOTIFY changed)
    Q_PROPERTY(QString host READ host WRITE setHost NOTIFY changed)
    Q_PROPERTY(int port READ port WRITE setPort NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QVariantList targets READ targets NOTIFY targetsChanged)
public:
    struct MapTarget {
        QPointF location;
        QVariantMap details;
    };
    explicit AisReceiver(QSettings &settings);
    bool enabled() const { return m_enabled; }
    QString protocol() const { return m_protocol; }
    QString host() const { return m_host; }
    int port() const { return m_port; }
    QString status() const { return m_status; }
    QVariantList targets() const;
    QList<MapTarget> mapTargets() const;
    void setEnabled(bool value);
    void setProtocol(const QString &value);
    void setHost(const QString &value);
    void setPort(int value);
    // Exposed for deterministic fixture tests; times are milliseconds since epoch.
    void ingest(const QByteArray &line, qint64 now);
    void expire(qint64 now);
signals:
    void changed();
    void targetsChanged();
private:
    struct Target { AisUpdate update; qint64 seen = 0; };
    void restart();
    void consumeTcp(const QByteArray &bytes);
    QSettings &m_settings;
    bool m_enabled = false;
    QString m_protocol, m_host, m_status;
    int m_port;
    QUdpSocket m_udp;
    QTcpSocket m_tcp;
    QTimer m_timer;
    QByteArray m_buffer;
    bool m_discardingLine = false;
    AisDecoder m_decoder;
    QHash<quint32, Target> m_targets;
};
