#pragma once

#include "tracks/Tracks.h"

#include <QObject>
#include <functional>

class FilteredTrackDisplay : public QObject
{
public:
    struct Request {
        QString file;
        QVariantMap options;
        bool joined;
    };

    bool refresh(const QString &directory, const QList<Request> &requests);
    void start();
    const QHash<QString, QList<Tracks::Segment>> &results() const { return m_results; }
    bool running() const { return m_running; }

    std::function<void()> publish;
    std::function<void()> m_testHook;
    std::function<void()> m_loadedTestHook;

private:
    QString m_directory;
    QList<Request> m_requests;
    QHash<QString, QList<Tracks::Segment>> m_results;
    quint64 m_generation = 0;
    bool m_running = false;
};
