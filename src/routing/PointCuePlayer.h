#pragma once

#include <QObject>
#include <QPointer>
#include <QVector>
#include <functional>
#include <utility>

// Each backend object owns one independent playback and deletes itself when it
// finishes or fails. Destroying it must stop playback.
class PointCuePlayer : public QObject
{
public:
    using Factory = std::function<QObject *(QObject *)>;

    explicit PointCuePlayer(Factory factory, QObject *parent = nullptr)
        : QObject(parent), m_factory(std::move(factory)) {}

    void play(bool muted, bool providerAvailable)
    {
        // Existing streams continue when the speech provider changes, just as
        // Android's independent SoundPool is not stopped by setPlayer().
        if (muted || !providerAvailable)
            return;
        for (auto it = m_streams.begin(); it != m_streams.end();) {
            if (it->isNull())
                it = m_streams.erase(it);
            else
                ++it;
        }
        // All streams have equal priority: evict the oldest when full.
        if (m_streams.size() == 5) {
            delete m_streams.takeFirst().data();
        }
        if (QObject *stream = m_factory(this))
            m_streams.append(stream);
    }

    void stop()
    {
        const auto streams = std::exchange(m_streams, {});
        for (const auto &stream : streams)
            delete stream.data();
    }

private:
    Factory m_factory;
    QVector<QPointer<QObject>> m_streams;
};
