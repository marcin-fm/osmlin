#include "RecordedVoice.h"

#include <QAudioOutput>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJSEngine>
#include <QJSValue>
#include <QMediaPlayer>
#include <QRegularExpression>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <archive.h>
#include <archive_entry.h>
#include <atomic>
#include <chrono>
#include <thread>

RecordedVoice::RecordedVoice(const QString &directory, QObject *parent)
    : QObject(parent), m_directory(directory), m_audio(new QAudioOutput(this))
{
}

bool RecordedVoice::dispatchTurn(const QString &provider, bool muted, bool accessible,
                                 UnitFormatter::DistanceUnit unit, const QString &direction,
                                 double metres, bool prepare)
{
    return dispatchCommands(provider, muted, accessible, unit,
                            {QVariantMap{{QStringLiteral("name"), prepare ? QStringLiteral("prepare_turn") : QStringLiteral("turn")},
                                         {QStringLiteral("args"), QVariantList{direction, metres, QVariantMap{}}}}});
}

bool RecordedVoice::dispatchCommands(const QString &provider, bool muted, bool accessible,
                                     UnitFormatter::DistanceUnit unit, const QVariantList &items)
{
    return dispatch(provider, muted, accessible, unit, items, {});
}

bool RecordedVoice::dispatch(const QString &provider, bool muted, bool accessible,
                             UnitFormatter::DistanceUnit unit, const QVariantList &items,
                             std::function<void()> fallback)
{
    if (!provider.startsWith(QLatin1String("recorded:")) || muted || accessible)
        return false;
    QString metric;
    switch (unit) {
    case UnitFormatter::KilometersMeters: metric = QStringLiteral("km-m"); break;
    case UnitFormatter::MilesFeet: metric = QStringLiteral("mi-f"); break;
    case UnitFormatter::MilesMeters: metric = QStringLiteral("mi-m"); break;
    case UnitFormatter::MilesYards: metric = QStringLiteral("mi-y"); break;
    case UnitFormatter::NauticalMeters:
    case UnitFormatter::NauticalFeet: break;
    }
    return commands(provider.mid(9), items, metric, std::move(fallback));
}

void RecordedVoice::dispatchCommandsOrSpeak(const QString &provider, bool muted, bool accessible,
                                            UnitFormatter::DistanceUnit unit, const QVariantList &items,
                                            const QString &text, const std::function<void(const QString &)> &speak)
{
    dispatchCommandsOrSpeak(provider, muted, accessible, unit, items, [text] { return text; }, speak);
}

void RecordedVoice::dispatchCommandsOrSpeak(const QString &provider, bool muted, bool accessible,
                                            UnitFormatter::DistanceUnit unit, const QVariantList &items,
                                            std::function<QString()> render, const std::function<void(const QString &)> &speak)
{
    const auto fallback = [speak, render = std::move(render)] { speak(render()); };
    if (!dispatch(provider, muted, accessible, unit, items, fallback))
        fallback();
}

QStringList RecordedVoice::providers() const
{
    return QDir(m_directory).entryList({QStringLiteral("*_0.voice.zip")}, QDir::Files | QDir::NoSymLinks);
}

bool RecordedVoice::turn(const QString &provider, const QString &direction, double metres, bool prepare, const QString &metricSystem)
{
    return commands(provider, {QVariantMap{{QStringLiteral("name"), prepare ? QStringLiteral("prepare_turn") : QStringLiteral("turn")},
                                           {QStringLiteral("args"), QVariantList{direction, metres, QVariantMap{}}}}}, metricSystem);
}

namespace {
struct VoicePackage {
    QString scriptName;
    QByteArray script;
    QHash<QString, QByteArray> clips;

    bool load(const QString &directory, const QString &provider);
    QString evaluate(const QVariantList &items, const QString &metricSystem) const;
};

bool VoicePackage::load(const QString &directory, const QString &provider)
{
    scriptName = provider.chopped(QStringLiteral("_0.voice.zip").size()) + QStringLiteral("_tts.js");
    auto *reader = archive_read_new();
    archive_read_support_format_zip(reader);
    if (archive_read_open_filename(reader, QFile::encodeName(QDir(directory).filePath(provider)).constData(), 65536) != ARCHIVE_OK) {
        archive_read_free(reader);
        return false;
    }
    QSet<QString> seen;
    archive_entry *header = nullptr;
    qint64 total = 0;
    int status;
    while ((status = archive_read_next_header(reader, &header)) == ARCHIVE_OK) {
        const auto name = QString::fromUtf8(archive_entry_pathname(header));
        const auto size = archive_entry_size(header);
        if (name == QLatin1String(".nomedia") && size == 0 && seen.size() < 2048
            && archive_entry_filetype(header) == AE_IFREG && !archive_entry_symlink(header)
            && !archive_entry_hardlink(header)) {
            if (seen.contains(name)) {
                status = ARCHIVE_FATAL;
                break;
            }
            seen.insert(name);
            continue;
        }
        if (archive_entry_filetype(header) != AE_IFREG || archive_entry_symlink(header)
            || archive_entry_hardlink(header) || name.isEmpty() || name.contains(u'\\')
            || QFileInfo(name).fileName() != name || name == QLatin1String(".") || name == QLatin1String("..")
            || size <= 0 || size > 16 * 1024 * 1024 || seen.size() >= 2048
            || total > 128 * 1024 * 1024 - size || seen.contains(name)) {
            status = ARCHIVE_FATAL;
            break;
        }
        total += size;
        seen.insert(name);
        QByteArray data;
        char buffer[65536];
        la_ssize_t n;
        while ((n = archive_read_data(reader, buffer, sizeof(buffer))) > 0) {
            data.append(buffer, n);
            if (data.size() > size)
                break;
        }
        if (n < 0 || data.size() != size) {
            status = ARCHIVE_FATAL;
            break;
        }
        if (name == scriptName && size <= 1024 * 1024)
            script = data;
        else if (name.endsWith(QLatin1String(".ogg"), Qt::CaseInsensitive))
            clips.insert(name, data);
    }
    archive_read_free(reader);
    if (status != ARCHIVE_EOF || script.isEmpty() || clips.isEmpty()) {
        qWarning() << "recorded voice package rejected" << status << script.size() << clips.size();
        return false;
    }
    return true;
}

QString VoicePackage::evaluate(const QVariantList &items, const QString &metricSystem) const
{
    QJSEngine engine;
    // The local provider is untrusted: expose no QObject, URL loader or host
    // callback, and interrupt even initialization and string conversion.
    std::atomic<bool> done{false};
    std::thread watchdog([&] {
        for (int i = 0; i < 50 && !done.load(); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        if (!done.load())
            engine.setInterrupted(true);
    });
    auto result = engine.evaluate(QString::fromUtf8(script), scriptName);
    QString output;
    if (!result.isError()) {
        auto mode = engine.globalObject().property(QStringLiteral("setMode"));
        auto metric = engine.globalObject().property(QStringLiteral("setMetricConst"));
        if (mode.isCallable() && metric.isCallable()) {
            result = mode.call({QJSValue(false)});
            if (!result.isError())
                result = metric.call({QJSValue(metricSystem)});
            for (const auto &item : items) {
                const auto command = item.toMap();
                const auto name = command.value(QStringLiteral("name")).toString();
                auto fn = engine.globalObject().property(name);
                auto arguments = command.value(QStringLiteral("args")).toList();
                // Android falls back to the ordinary turn command for older packages.
                if (name == QLatin1String("take_exit") && !fn.isCallable() && arguments.size() == 5) {
                    fn = engine.globalObject().property(QStringLiteral("turn"));
                    arguments = {arguments.at(0), arguments.at(1), arguments.at(4)};
                }
                if (result.isError() || !fn.isCallable()) {
                    result = QJSValue(QJSValue::UndefinedValue);
                    break;
                }
                QJSValueList args;
                for (const auto &arg : arguments)
                    args.append(engine.toScriptValue(arg));
                result = fn.call(args);
                if (!result.isString())
                    break;
                auto fragment = result.toString();
                // A number of Android packages return only a generic attention
                // clip for unknown alarm types. Prefer the descriptive text
                // fallback instead of silently losing the specific warning.
                if (name == QLatin1String("attention") && arguments.size() == 1) {
                    const auto unknown = fn.call({QJSValue(QStringLiteral("__osmlin_unknown_alarm__"))});
                    if (!unknown.isString() || engine.isInterrupted()
                        || fragment.trimmed() == unknown.toString().trimmed()) {
                        result = QJSValue(QJSValue::UndefinedValue);
                        break;
                    }
                }
                // Some upstream recorded packages return the speed limit as a
                // bare number rather than the corresponding clip filename.
                // Resolve only exact numeric speed tokens already in the archive.
                if (name == QLatin1String("speed_alarm")) {
                    auto tokens = fragment.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
                    for (auto &token : tokens) {
                        static const QRegularExpression number(QStringLiteral("^[0-9]+$"));
                        if (number.match(token).hasMatch() && clips.contains(token + QStringLiteral(".ogg")))
                            token += QStringLiteral(".ogg");
                    }
                    fragment = tokens.join(QLatin1Char(' '));
                }
                if (fragment.size() > 4096 - output.size() - 1) {
                    result = QJSValue(QJSValue::UndefinedValue);
                    break;
                }
                output += fragment + QLatin1Char(' ');
            }
        } else {
            result = QJSValue(QJSValue::UndefinedValue);
        }
    }
    done.store(true);
    watchdog.join();
    if (engine.isInterrupted() || !result.isString() || output.trimmed().isEmpty() || output.size() > 4096) {
        qWarning() << "recorded voice script rejected; interrupted:" << engine.isInterrupted();
        return {};
    }
    return output;
}
}

bool RecordedVoice::commands(const QString &provider, const QVariantList &items, const QString &metricSystem,
                             std::function<void()> fallback)
{
    if (m_queue.size() >= 8 || !providers().contains(provider) || metricSystem.isEmpty() || items.isEmpty() || items.size() > 16)
        return false;
    VoicePackage package;
    if (!package.load(m_directory, provider))
        return false;
    const auto output = package.evaluate(items, metricSystem);
    if (output.isEmpty())
        return false;
    const auto &clips = package.clips;
    const auto tokens = output.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    if (tokens.isEmpty() || tokens.size() > 64)
        return false;
    Batch batch;
    batch.directory = std::make_shared<QTemporaryDir>();
    batch.fallback = std::move(fallback);
    if (!batch.directory->isValid())
        return false;
    int totalDelay = 0;
    for (const auto &token : tokens) {
        if (token.startsWith(QLatin1String("delay_"))) {
            bool ok = false;
            const int delay = token.mid(6).toInt(&ok);
            if (!ok || delay < 0 || delay > 5000)
                return false;
            totalDelay += delay;
            if (totalDelay > 10000)
                return false;
            batch.clips.enqueue(token);
        } else {
            if (!clips.contains(token)) {
                qWarning() << "recorded voice clip missing" << token;
                return false;
            }
            const auto path = QDir(batch.directory->path()).filePath(token);
            QFile out(path);
            if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(clips.value(token)) != clips.value(token).size())
                return false;
            batch.clips.enqueue(path);
        }
    }
    m_queue.enqueue(std::move(batch));
    if (!m_active)
        next();
    return true;
}

void RecordedVoice::stop()
{
    ++m_generation;
    m_playing = false;
    m_active = false;
    m_queue.clear();
    if (m_testStop)
        m_testStop();
    else
        retirePlayer();
    m_current = {};
}

void RecordedVoice::next()
{
    if (!m_active) {
        if (m_queue.isEmpty()) {
            emit queueFinished();
            return;
        }
        m_current = m_queue.dequeue();
        m_active = true;
    }
    if (m_current.clips.isEmpty()) {
        m_current = {};
        m_active = false;
        next();
        return;
    }
    const auto item = m_current.clips.dequeue();
    if (item.startsWith(QLatin1String("delay_"))) {
        const auto generation = m_generation;
        QTimer::singleShot(item.mid(6).toInt(), this, [this, generation] {
            if (generation == m_generation)
                next();
        });
    } else {
        const auto generation = m_generation;
        emit clipStarted(QFileInfo(item).fileName());
        if (generation != m_generation)
            return;
        const auto clipGeneration = ++m_clipGeneration;
        m_playing = true;
        if (m_testStart)
            m_testStart(item);
        else {
            auto *player = new QMediaPlayer(this);
            m_player = player;
            player->setAudioOutput(m_audio);
            connect(player, &QMediaPlayer::mediaStatusChanged, this,
                    [this, player, clipGeneration](QMediaPlayer::MediaStatus status) {
                if (player != m_player || clipGeneration != m_clipGeneration || !m_playing)
                    return;
                if (status == QMediaPlayer::EndOfMedia)
                    playbackCompleted(true);
                else if (status == QMediaPlayer::InvalidMedia)
                    playbackCompleted(false);
            });
            connect(player, &QMediaPlayer::errorOccurred, this,
                    [this, player, clipGeneration](QMediaPlayer::Error error) {
                if (player == m_player && clipGeneration == m_clipGeneration && m_playing
                    && error != QMediaPlayer::NoError)
                    playbackCompleted(false);
            });
            m_player->setSource(QUrl::fromLocalFile(item));
            if (generation == m_generation && clipGeneration == m_clipGeneration && m_playing)
                m_player->play();
        }
    }
}

void RecordedVoice::playbackCompleted(bool success)
{
    if (!m_playing)
        return;
    m_playing = false;
    ++m_clipGeneration;
    if (!m_testStart)
        retirePlayer();
    if (success) {
        const auto generation = m_generation;
        emit clipFinished();
        if (generation == m_generation)
            next();
        return;
    }
    const auto generation = m_generation;
    auto fallback = std::move(m_current.fallback);
    m_current = {};
    // Keep ownership of the queue until failure observers and the fallback
    // return. Reentrant dispatches must wait behind already queued batches.
    emit playbackFailed();
    if (generation != m_generation)
        return;
    if (fallback)
        fallback();
    if (generation == m_generation) {
        m_active = false;
        next();
    }
}

void RecordedVoice::setPlaybackForTest(std::function<void(const QString &)> start, std::function<void()> stopBackend)
{
    stop();
    m_testStart = std::move(start);
    m_testStop = std::move(stopBackend);
}

void RecordedVoice::retirePlayer()
{
    auto *player = m_player;
    m_player = nullptr;
    if (!player)
        return;
    disconnect(player, nullptr, this, nullptr);
    player->stop();
    player->setAudioOutput(nullptr);
    player->deleteLater();
}

void RecordedVoice::completePlaybackForTest(bool success, unsigned generation)
{
    if (m_testStart && generation == m_clipGeneration)
        playbackCompleted(success);
}
