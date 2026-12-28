#pragma once

#include <QBluetoothDeviceDiscoveryAgent>
#include <QPointer>

// Each scan has its own signal source. A stopped agent can still deliver
// queued events while a replacement is already discovering devices.
class LowEnergyDiscovery : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    QBluetoothDeviceDiscoveryAgent *pending() const { return m_agent; }

    void prepare()
    {
        if (m_agent)
            return;
        auto *agent = new QBluetoothDeviceDiscoveryAgent(this);
        m_agent = agent;
        agent->setLowEnergyDiscoveryTimeout(10000);
        const QPointer<QBluetoothDeviceDiscoveryAgent> current(agent);
        const auto report = [this, current](const QBluetoothDeviceInfo &device) {
            if (current && m_agent == current)
                emit discovered(device);
        };
        connect(agent, &QBluetoothDeviceDiscoveryAgent::deviceDiscovered, this, report);
        connect(agent, &QBluetoothDeviceDiscoveryAgent::deviceUpdated, this, report);
        const auto done = [this, current] {
            if (current && m_agent == current)
                finish();
        };
        connect(agent, &QBluetoothDeviceDiscoveryAgent::finished, this, done);
        connect(agent, &QBluetoothDeviceDiscoveryAgent::canceled, this, done);
        connect(agent, &QBluetoothDeviceDiscoveryAgent::errorOccurred, this, [this, current] {
            if (!current || m_agent != current)
                return;
            const QPointer<LowEnergyDiscovery> alive(this);
            emit failed(current->errorString());
            if (alive && current && m_agent == current)
                finish();
        });
    }

    void start()
    {
        if (m_agent)
            m_agent->start(QBluetoothDeviceDiscoveryAgent::LowEnergyMethod);
    }

    void finish()
    {
        if (!m_agent)
            return;
        auto *agent = m_agent;
        m_agent = nullptr;
        agent->deleteLater();
        if (agent->isActive())
            agent->stop();
        emit finished();
    }

signals:
    void discovered(const QBluetoothDeviceInfo &device);
    void failed(const QString &message);
    void finished();

private:
    QBluetoothDeviceDiscoveryAgent *m_agent = nullptr;
};
