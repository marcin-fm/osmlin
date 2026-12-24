#include "WeatherPlayback.h"

#include <QDateTime>
#include <QTimeZone>

#include <algorithm>

WeatherPlayback::WeatherPlayback(std::function<bool()> blocked, std::function<bool()> processingTiles,
                                 std::function<int()> selectedFrame, std::function<void(int)> selectFrame,
                                 QObject *parent)
    : QObject(parent), m_blocked(std::move(blocked)), m_processingTiles(std::move(processingTiles)),
      m_selectedFrame(std::move(selectedFrame)), m_selectFrame(std::move(selectFrame))
{
    m_timer.setInterval(1000);
    connect(&m_timer, &QTimer::timeout, this, &WeatherPlayback::advance);
}

int WeatherPlayback::lastFrame(const QVector<qint64> &times, int selectedFrame) const
{
    if (times.isEmpty() || selectedFrame < 0 || selectedFrame >= times.size())
        return selectedFrame;
    const auto start = QDateTime::fromMSecsSinceEpoch(times.at(selectedFrame), QTimeZone::LocalTime);
    const auto nextDay = start.date().addDays(1).startOfDay(start.timeZone());
    const auto end = qMin(start.addSecs(6 * 60 * 60), nextDay).toMSecsSinceEpoch();
    const auto afterLast = std::lower_bound(times.cbegin(), times.cend(), end);
    return qMax(selectedFrame, int(afterLast - times.cbegin()) - 1);
}

bool WeatherPlayback::canPlay(const QVector<qint64> &times, int selectedFrame) const
{
    return lastFrame(times, selectedFrame) > selectedFrame;
}

void WeatherPlayback::toggle(const QVector<qint64> &times, int selectedFrame, bool busy)
{
    if (playing()) {
        stop();
        return;
    }
    const int end = lastFrame(times, selectedFrame);
    if (busy || end <= selectedFrame)
        return;
    m_startFrame = selectedFrame;
    m_endFrame = end;
    m_timer.start();
    emit playingChanged();
}

void WeatherPlayback::stop()
{
    if (!playing())
        return;
    m_timer.stop();
    emit playingChanged();
}

void WeatherPlayback::advance()
{
    if ((m_blocked && m_blocked()) || (m_processingTiles && m_processingTiles()))
        return;
    const int selected = m_selectedFrame ? m_selectedFrame() : m_startFrame;
    if (m_selectFrame)
        m_selectFrame(selected < m_endFrame ? selected + 1 : m_startFrame);
}
