#include "MediaCapture.h"

#include "MediaNotes.h"

#include <QAudioDevice>
#include <QCameraDevice>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QMediaDevices>
#include <QMediaFormat>
#include <QPermissions>
#include <QTemporaryDir>

#include <cmath>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
struct AudioFormat {
    QMediaFormat::FileFormat container;
    QMediaFormat::AudioCodec codec;
    const char *suffix;
};

constexpr AudioFormat audioFormats[]{
    {QMediaFormat::Mpeg4Audio, QMediaFormat::AudioCodec::AAC, "m4a"},
    {QMediaFormat::Ogg, QMediaFormat::AudioCodec::Opus, "ogg"},
    {QMediaFormat::Wave, QMediaFormat::AudioCodec::Wave, "wav"},
};

std::unique_ptr<QCamera> defaultCamera()
{
    const auto device = QMediaDevices::defaultVideoInput();
    return device.isNull() ? nullptr : std::make_unique<QCamera>(device);
}
}

MediaCapture::MediaCapture(MediaNotes &notes, CameraFactory cameraFactory,
                           AudioDeviceProvider audioDeviceProvider)
    : m_notes(notes),
      m_cameraFactory(cameraFactory ? std::move(cameraFactory) : defaultCamera),
      m_audioDeviceProvider(audioDeviceProvider ? std::move(audioDeviceProvider)
                                               : QMediaDevices::defaultAudioInput)
{
    m_session.setAudioInput(&m_microphone);
    m_session.setRecorder(&m_recorder);
    connect(&m_recorder, &QMediaRecorder::durationChanged, this, [this](qint64 duration) {
        m_receivedMedia |= duration > 0;
        emit durationChanged();
    });
    connect(&m_recorder, &QMediaRecorder::recorderStateChanged, this, [this](QMediaRecorder::RecorderState) {
        // The backend may emit state changes while it is still finalizing the recorder.
        if (m_recorder.recorderState() == QMediaRecorder::RecordingState
            && (m_state == Starting || m_state == StartingVideo))
            setState(Recording);
        else if (m_recorder.recorderState() == QMediaRecorder::StoppedState && m_staging
                 && (m_state == Starting || m_state == StartingVideo || m_state == Recording || m_state == Finishing))
            finish();
    }, Qt::QueuedConnection);
    connect(&m_recorder, &QMediaRecorder::errorOccurred, this, [this](QMediaRecorder::Error, const QString &error) {
        if (!m_staging || (m_state != Starting && m_state != StartingVideo && m_state != Recording
                           && m_state != Finishing))
            return;
        setError(error.isEmpty() ? tr("Could not record the media note.") : error);
        stop(false);
    }, Qt::QueuedConnection);
    connect(&m_imageCapture, &QImageCapture::readyForCaptureChanged, this, &MediaCapture::photoReadyChanged);
    connect(&m_imageCapture, &QImageCapture::imageSaved, this, [this](int request, const QString &path) {
        if (m_state != TakingPhoto || request != m_imageRequest)
            return;
        if (path != m_photoPath || !QFileInfo(path).isFile() || QFileInfo(path).size() == 0) {
            setError(tr("The camera did not produce a photo."));
            finishPhoto(false);
            return;
        }
        releaseCamera();
        setState(ReviewingPhoto);
        emit photoPreviewChanged();
    });
    connect(&m_imageCapture, &QImageCapture::errorOccurred, this,
            [this](int request, QImageCapture::Error, const QString &error) {
        if (m_state != TakingPhoto || (request >= 0 && request != m_imageRequest))
            return;
        setError(error.isEmpty() ? tr("Could not take a photo.") : error);
        finishPhoto(false);
    }, Qt::QueuedConnection);
}

MediaCapture::~MediaCapture()
{
    // Keep the stage and its descriptors alive through backend teardown.
    if (m_staging && !stagingAvailable())
        m_staging->setAutoRemove(false);
}

void MediaCapture::DirectoryPins::reset()
{
    if (stage >= 0)
        ::close(stage);
    if (library >= 0)
        ::close(library);
    stage = library = -1;
}

bool MediaCapture::stagingAvailable() const
{
    if (!m_notes.m_check)
        return true;
    struct stat expected {}, actual {};
    return m_staging && m_pins.stage >= 0 && ::fstat(m_pins.stage, &expected) == 0
        && ::lstat(QFile::encodeName(m_staging->path()).constData(), &actual) == 0
        && actual.st_dev == expected.st_dev && actual.st_ino == expected.st_ino;
}

void MediaCapture::clearStaging()
{
    // Never recursively remove a substituted directory. The pinned parent
    // keeps cleanup on the original library when its pathname disappears.
    if (m_staging && !stagingAvailable())
        m_staging->setAutoRemove(false);
    m_staging.reset();
    m_pins.reset();
}

bool MediaCapture::prepare(const QPointF &location)
{
    if (m_state != Idle)
        return false;
    setError({});
    if (!std::isfinite(location.x()) || std::abs(location.x()) > 180
        || !std::isfinite(location.y()) || std::abs(location.y()) > 90) {
        setError(tr("Choose a valid map location."));
        return false;
    }

    m_location = location;
    return true;
}

bool MediaCapture::prepareStaging()
{
    if (m_notes.prepareDirectory()) {
        QString parent = m_notes.m_directory;
        if (m_notes.m_check) {
            m_pins.library = ::open(QFile::encodeName(parent).constData(), O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_RDONLY);
            parent = QStringLiteral("/proc/self/fd/%1").arg(m_pins.library);
        }
        if (!m_notes.m_check || (m_pins.library >= 0 && QFileInfo(parent).isDir() && m_notes.prepareDirectory()))
            m_staging = std::make_unique<QTemporaryDir>(QDir(parent).filePath(".capture-XXXXXX"));
        if (m_notes.m_check && m_staging && m_staging->isValid())
            m_pins.stage = ::open(QFile::encodeName(m_staging->path()).constData(),
                                 O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_RDONLY);
    }
    if (m_staging && m_staging->isValid() && stagingAvailable())
        return true;
    clearStaging();
    setError(m_notes.error().isEmpty() ? tr("Could not create the media notes folder.") : m_notes.error());
    setState(Idle);
    return false;
}

void MediaCapture::startAudio(const QPointF &location)
{
    if (!prepare(location))
        return;
    const QMicrophonePermission permission;
    switch (qApp->checkPermission(permission)) {
    case Qt::PermissionStatus::Granted:
        beginAudio();
        break;
    case Qt::PermissionStatus::Denied:
        setError(tr("Microphone access was denied."));
        break;
    case Qt::PermissionStatus::Undetermined:
        setState(Starting);
        const auto request = ++m_permissionRequest;
        qApp->requestPermission(permission, this, [this, request](const QPermission &result) {
            if (m_state != Starting || request != m_permissionRequest)
                return;
            if (result.status() == Qt::PermissionStatus::Granted) {
                beginAudio();
            } else {
                setError(tr("Microphone access was denied."));
                setState(Idle);
            }
        });
        break;
    }
}

void MediaCapture::beginAudio()
{
    const auto device = m_audioDeviceProvider();
    if (device.isNull() || !m_recorder.isAvailable()) {
        setError(tr("No microphone is available."));
        setState(Idle);
        return;
    }

    for (const auto &candidate : audioFormats) {
        QMediaFormat format(candidate.container);
        format.setAudioCodec(candidate.codec);
        if (!format.isSupported(QMediaFormat::Encode))
            continue;

        if (!prepareStaging())
            return;

        m_microphone.setDevice(device);
        m_recorder.setMediaFormat(format);
        m_recorder.setOutputLocation(QUrl::fromLocalFile(m_staging->filePath(
            QStringLiteral("recording.%1").arg(QLatin1StringView(candidate.suffix)))));
        m_receivedMedia = false;
        setState(Starting);
        m_recorder.record();
        return;
    }

    setError(tr("No supported audio recording format is available."));
    setState(Idle);
}

void MediaCapture::startPhoto(const QPointF &location, QVideoSink *preview)
{
    startCamera(location, preview, StartingPhoto);
}

void MediaCapture::startVideo(const QPointF &location, QVideoSink *preview)
{
    startCamera(location, preview, StartingVideo);
}

void MediaCapture::startCamera(const QPointF &location, QVideoSink *preview, State starting)
{
    if (!prepare(location))
        return;
    if (!preview) {
        setError(tr("The camera preview is unavailable."));
        return;
    }
    m_preview = preview;
    setState(starting);
    const auto request = ++m_permissionRequest;
    const auto resume = [this, request, starting](Qt::PermissionStatus status) {
        if (m_state != starting || request != m_permissionRequest)
            return;
        if (status == Qt::PermissionStatus::Granted) {
            if (starting == StartingPhoto)
                beginPhoto();
            else
                requestVideoAudio();
            return;
        }
        setError(tr("Camera access was denied."));
        finishPhoto(false);
    };
    const QCameraPermission permission;
    const auto status = qApp->checkPermission(permission);
    if (status == Qt::PermissionStatus::Undetermined) {
        qApp->requestPermission(permission, this, [resume](const QPermission &result) {
            resume(result.status());
        });
    } else {
        resume(status);
    }
}

void MediaCapture::requestVideoAudio()
{
    const auto request = m_permissionRequest;
    const auto resume = [this, request](Qt::PermissionStatus status) {
        if (m_state != StartingVideo || request != m_permissionRequest)
            return;
        if (status == Qt::PermissionStatus::Granted) {
            beginVideo();
            return;
        }
        setError(tr("Microphone access was denied."));
        finish();
    };
    const QMicrophonePermission permission;
    const auto status = qApp->checkPermission(permission);
    if (status == Qt::PermissionStatus::Undetermined) {
        qApp->requestPermission(permission, this, [resume](const QPermission &result) {
            resume(result.status());
        });
    } else {
        resume(status);
    }
}

bool MediaCapture::prepareCamera()
{
    m_camera = m_cameraFactory();
    if (!m_camera) {
        setError(tr("No camera is available."));
        return false;
    }
    if (!m_preview) {
        setError(tr("The camera preview is unavailable."));
        return false;
    }

    connect(m_camera.get(), &QCamera::errorOccurred, this, [this](QCamera::Error, const QString &error) {
        if (sender() != m_camera.get())
            return;
        setError(error.isEmpty() ? tr("Could not use the camera.") : error);
        if (m_state == PhotoPreview || m_state == TakingPhoto)
            finishPhoto(false);
        else if (m_state == StartingVideo || m_state == Recording || m_state == Finishing)
            stop(false);
    }, Qt::QueuedConnection);
    m_session.setCamera(m_camera.get());
    m_session.setVideoSink(m_preview);
    return true;
}

void MediaCapture::beginPhoto()
{
    if (!prepareCamera() || !prepareStaging()) {
        finishPhoto(false);
        return;
    }
    m_session.setImageCapture(&m_imageCapture);
    m_imageCapture.setFileFormat(QImageCapture::JPEG);
    setState(PhotoPreview);
    m_camera->start();
}

void MediaCapture::beginVideo()
{
    if (!prepareCamera()) {
        finish();
        return;
    }
    const auto microphone = QMediaDevices::defaultAudioInput();
    if (microphone.isNull()) {
        setError(tr("No microphone is available."));
        finish();
        return;
    }
    QMediaFormat format(QMediaFormat::MPEG4);
    format.resolveForEncoding(QMediaFormat::RequiresVideo);
    if (!m_recorder.isAvailable() || !format.isSupported(QMediaFormat::Encode)
        || format.fileFormat() != QMediaFormat::MPEG4
        || format.audioCodec() == QMediaFormat::AudioCodec::Unspecified
        || format.videoCodec() == QMediaFormat::VideoCodec::Unspecified) {
        setError(tr("No supported MP4 recording format is available."));
        finish();
        return;
    }
    if (!prepareStaging()) {
        finish();
        return;
    }
    m_microphone.setDevice(microphone);
    m_recorder.setMediaFormat(format);
    m_recorder.setOutputLocation(QUrl::fromLocalFile(m_staging->filePath(QStringLiteral("recording.mp4"))));
    m_receivedMedia = false;
    m_camera->start();
    m_recorder.record();
}

void MediaCapture::takePhoto()
{
    if (m_state != PhotoPreview || !photoReady())
        return;
    if (!stagingAvailable()) {
        setError(tr("The capture folder is unavailable."));
        return;
    }
    m_photoPath = m_staging->filePath(QStringLiteral("photo.jpg"));
    setState(TakingPhoto);
    m_imageRequest = m_imageCapture.captureToFile(m_photoPath);
    if (m_imageRequest < 0) {
        setError(tr("Could not take a photo."));
        finishPhoto(false);
    }
}

void MediaCapture::save()
{
    if (m_state == Recording)
        stop(true);
    else if (m_state == ReviewingPhoto)
        finishPhoto(true);
}

void MediaCapture::discard()
{
    if (m_state == StartingPhoto || m_state == PhotoPreview || m_state == TakingPhoto || m_state == ReviewingPhoto)
        finishPhoto(false);
    else if (m_state == Starting || m_state == StartingVideo || m_state == Recording)
        stop(false);
}

void MediaCapture::releaseCamera()
{
    if (m_camera)
        m_camera->stop();
    m_session.setImageCapture(nullptr);
    m_session.setVideoSink(nullptr);
    m_session.setCamera(nullptr);
    m_camera.reset();
    m_preview.clear();
}

void MediaCapture::finishPhoto(bool keep)
{
    ++m_permissionRequest;
    m_imageRequest = -1;
    releaseCamera();
    QString savedId;
    if (keep) {
        if (!stagingAvailable()) {
            setError(tr("The capture folder is unavailable."));
            return;
        }
        savedId = m_notes.saveCapture(m_photoPath, m_location);
        if (savedId.isEmpty()) {
            setError(m_notes.error());
            return;
        }
    }
    m_photoPath.clear();
    clearStaging();
    setState(Idle);
    emit photoPreviewChanged();
    if (!savedId.isEmpty())
        emit saved(savedId);
}

void MediaCapture::stop(bool keep)
{
    ++m_permissionRequest;
    m_keep = keep;
    setState(Finishing);
    if (m_recorder.recorderState() == QMediaRecorder::StoppedState)
        finish();
    else
        m_recorder.stop();
}

void MediaCapture::finish()
{
    QString savedId;
    const bool video = m_camera != nullptr;
    if (m_keep && m_staging) {
        if (!stagingAvailable() || (m_notes.m_check && !m_notes.prepareDirectory())) {
            setError(tr("The capture folder is unavailable."));
            m_keep = false;
            setState(Recording);
            return;
        }
        if (m_receivedMedia && m_recorder.error() == QMediaRecorder::NoError) {
            const auto recording = m_recorder.actualLocation().toLocalFile();
            if (QFileInfo(recording).absolutePath() == m_staging->path())
                savedId = m_notes.saveCapture(recording, m_location);
        }
        if (savedId.isEmpty()) {
            setError(m_notes.error().isEmpty()
                         ? (video ? tr("Could not save a video note.") : tr("Could not save an audio note."))
                         : m_notes.error());
            const QFileInfo staged(m_recorder.actualLocation().toLocalFile());
            if (m_receivedMedia && m_recorder.error() == QMediaRecorder::NoError
                && staged.absolutePath() == m_staging->path() && staged.isFile()) {
                m_keep = false;
                setState(Recording);
                return;
            }
        }
    }
    if (video || m_preview)
        releaseCamera();
    m_keep = false;
    clearStaging();
    setState(Idle);
    if (!savedId.isEmpty())
        emit saved(savedId);
}

void MediaCapture::setState(State state)
{
    if (m_state == state)
        return;
    m_state = state;
    emit stateChanged();
}

void MediaCapture::setError(const QString &error)
{
    if (m_error == error)
        return;
    m_error = error;
    emit errorChanged();
}
