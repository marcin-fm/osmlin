#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include <atomic>
#include <memory>

class FrameRateMonitor : public QObject
{
    Q_OBJECT

public:
    using Counter = std::shared_ptr<std::atomic_uint>;

    explicit FrameRateMonitor(QObject *parent = nullptr);
    bool enabled() const { return m_timer.isActive(); }
    double rate() const { return m_rate; }
    Counter snapshot() const { return m_counter; }
    void setEnabled(bool enabled);

signals:
    void rateChanged();

private:
    friend class FrameRateMonitorTest;
    void sample();
    void sampleElapsed(qint64 elapsed);

    QTimer m_timer;
    QElapsedTimer m_sample;
    Counter m_counter;
    double m_rate = 0;
};
