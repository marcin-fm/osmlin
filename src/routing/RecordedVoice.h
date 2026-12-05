#pragma once

#include <QObject>
#include <QQueue>
#include <QTemporaryDir>
#include <QStringList>
#include <QVariantList>
#include <functional>
#include "settings/UnitFormatter.h"

class QAudioOutput;
class QMediaPlayer;

class RecordedVoice : public QObject
{
    Q_OBJECT
public:
    explicit RecordedVoice(const QString &directory, QObject *parent = nullptr);
    QStringList providers() const;
    bool turn(const QString &provider, const QString &direction, double metres, bool prepare, const QString &metric);
    bool dispatchTurn(const QString &provider, bool muted, bool accessible, UnitFormatter::DistanceUnit unit,
                      const QString &direction, double metres, bool prepare);
    bool dispatchCommands(const QString &provider, bool muted, bool accessible, UnitFormatter::DistanceUnit unit,
                          const QVariantList &commands);
    void dispatchCommandsOrSpeak(const QString &provider, bool muted, bool accessible, UnitFormatter::DistanceUnit unit,
                                 const QVariantList &commands, const QString &text,
                                 const std::function<void(const QString &)> &speak);
    void stop();
signals:
    void clipStarted(const QString &name);
    void clipFinished();
    void playbackFailed();
    void queueFinished();
private:
    bool commands(const QString &provider, const QVariantList &commands, const QString &metric);
    void next();
    QString m_directory;
    QTemporaryDir m_clips;
    QQueue<QString> m_queue;
    QMediaPlayer *m_player;
    QAudioOutput *m_audio;
    unsigned m_generation = 0;
    bool m_playing = false;
};
