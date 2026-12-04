#pragma once

#include <QObject>
#include <QQueue>
#include <QTemporaryDir>
#include <QStringList>

class QAudioOutput;
class QMediaPlayer;

class RecordedVoice : public QObject
{
    Q_OBJECT
public:
    explicit RecordedVoice(const QString &directory, QObject *parent = nullptr);
    QStringList providers() const;
    bool turn(const QString &provider, const QString &direction, double metres, bool prepare, const QString &metric);
    void stop();
signals:
    void clipStarted(const QString &name);
    void queueFinished();
private:
    void next();
    QString m_directory;
    QTemporaryDir m_clips;
    QQueue<QString> m_queue;
    QMediaPlayer *m_player;
    QAudioOutput *m_audio;
    unsigned m_generation = 0;
};
