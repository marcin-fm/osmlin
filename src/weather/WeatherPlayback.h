#pragma once

#include <QObject>
#include <QTimer>
#include <QVector>

#include <functional>

class WeatherPlayback final : public QObject
{
    Q_OBJECT

public:
    WeatherPlayback(std::function<bool()> blocked, std::function<bool()> processingTiles,
                    std::function<int()> selectedFrame, std::function<void(int)> selectFrame,
                    QObject *parent = nullptr);

    bool playing() const { return m_timer.isActive(); }
    bool canPlay(const QVector<qint64> &times, int selectedFrame) const;
    void toggle(const QVector<qint64> &times, int selectedFrame, bool busy);
    void stop();

signals:
    void playingChanged();

private:
    int lastFrame(const QVector<qint64> &times, int selectedFrame) const;
    void advance();

    QTimer m_timer;
    std::function<bool()> m_blocked;
    std::function<bool()> m_processingTiles;
    std::function<int()> m_selectedFrame;
    std::function<void(int)> m_selectFrame;
    int m_startFrame = 0;
    int m_endFrame = 0;
};
