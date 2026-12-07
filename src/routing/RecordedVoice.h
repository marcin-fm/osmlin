#pragma once

#include <QObject>
#include <QQueue>
#include <QTemporaryDir>
#include <QStringList>
#include <QVariantList>
#include <functional>
#include <memory>
#include "settings/UnitFormatter.h"

class QAudioOutput;
class QMediaPlayer;

class RecordedVoice : public QObject
{
    Q_OBJECT
public:
    explicit RecordedVoice(const QString &directory, QObject *parent = nullptr);
    // Test backend must report exactly one completion or failure for each start.
    void setPlaybackForTest(std::function<void(const QString &)> start, std::function<void()> stop);
    void completePlaybackForTest(bool success, unsigned generation);
    unsigned playbackGenerationForTest() const { return m_clipGeneration; }
    QStringList providers() const;
    bool turn(const QString &provider, const QString &direction, double metres, bool prepare, const QString &metric);
    bool dispatchTurn(const QString &provider, bool muted, bool accessible, UnitFormatter::DistanceUnit unit,
                      const QString &direction, double metres, bool prepare);
    bool dispatchCommands(const QString &provider, bool muted, bool accessible, UnitFormatter::DistanceUnit unit,
                          const QVariantList &commands);
    void dispatchCommandsOrSpeak(const QString &provider, bool muted, bool accessible, UnitFormatter::DistanceUnit unit,
                                 const QVariantList &commands, const QString &text,
                                 const std::function<void(const QString &)> &speak);
    void dispatchCommandsOrSpeak(const QString &provider, bool muted, bool accessible, UnitFormatter::DistanceUnit unit,
                                 const QVariantList &commands, std::function<QString()> render,
                                 const std::function<void(const QString &)> &speak);
    void stop();
signals:
    void clipStarted(const QString &name);
    void clipFinished();
    void playbackFailed();
    void queueFinished();
private:
    struct Batch {
        QQueue<QString> clips;
        std::shared_ptr<QTemporaryDir> directory;
        std::function<void()> fallback;
    };
    bool commands(const QString &provider, const QVariantList &commands, const QString &metric,
                  std::function<void()> fallback = {});
    bool dispatch(const QString &provider, bool muted, bool accessible, UnitFormatter::DistanceUnit unit,
                  const QVariantList &commands, std::function<void()> fallback);
    void playbackCompleted(bool success);
    void retirePlayer();
    void next();
    QString m_directory;
    QQueue<Batch> m_queue;
    Batch m_current;
    bool m_active = false;
    std::function<void(const QString &)> m_testStart;
    std::function<void()> m_testStop;
    QMediaPlayer *m_player = nullptr;
    QAudioOutput *m_audio;
    unsigned m_generation = 0;
    unsigned m_clipGeneration = 0;
    bool m_playing = false;
};
