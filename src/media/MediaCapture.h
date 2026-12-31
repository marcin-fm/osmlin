#pragma once

#include <QAudioInput>
#include <QAudioDevice>
#include <QCamera>
#include <QImageCapture>
#include <QMediaCaptureSession>
#include <QMediaRecorder>
#include <QPointF>
#include <QPointer>
#include <QQmlEngine>
#include <QVideoSink>

#include <functional>
#include <memory>

class MediaNotes;
class QTemporaryDir;

class MediaCapture final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Media capture is created by the application")
    Q_PROPERTY(State state READ state NOTIFY stateChanged FINAL)
    Q_PROPERTY(qint64 duration READ duration NOTIFY durationChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
    Q_PROPERTY(bool photoReady READ photoReady NOTIFY photoReadyChanged FINAL)
    Q_PROPERTY(QUrl photoPreview READ photoPreview NOTIFY photoPreviewChanged FINAL)

public:
    enum State {
        Idle, Starting, Recording, Finishing, StartingPhoto, PhotoPreview, TakingPhoto, ReviewingPhoto, StartingVideo
    };
    Q_ENUM(State)

    using CameraFactory = std::function<std::unique_ptr<QCamera>()>;
    using AudioDeviceProvider = std::function<QAudioDevice()>;

    explicit MediaCapture(MediaNotes &notes, CameraFactory cameraFactory = {},
                          AudioDeviceProvider audioDeviceProvider = {});
    ~MediaCapture() override;

    State state() const { return m_state; }
    qint64 duration() const { return m_recorder.duration(); }
    QString error() const { return m_error; }
    bool photoReady() const { return m_imageCapture.isReadyForCapture(); }
    QUrl photoPreview() const { return QUrl::fromLocalFile(m_photoPath); }

    Q_INVOKABLE void startAudio(const QPointF &location);
    Q_INVOKABLE void startPhoto(const QPointF &location, QVideoSink *preview);
    Q_INVOKABLE void startVideo(const QPointF &location, QVideoSink *preview);
    Q_INVOKABLE void takePhoto();
    Q_INVOKABLE void save();
    Q_INVOKABLE void discard();

signals:
    void stateChanged();
    void durationChanged();
    void errorChanged();
    void photoReadyChanged();
    void photoPreviewChanged();
    void saved(const QString &id);

private:
    friend class MediaNotesTest;
    bool prepare(const QPointF &location);
    bool prepareStaging();
    bool stagingAvailable() const;
    void clearStaging();
    void startCamera(const QPointF &location, QVideoSink *preview, State starting);
    void requestVideoAudio();
    bool prepareCamera();
    void releaseCamera();
    void beginAudio();
    void beginPhoto();
    void beginVideo();
    void finishPhoto(bool keep);
    void stop(bool keep);
    void finish();
    void setState(State state);
    void setError(const QString &error);

    MediaNotes &m_notes;
    CameraFactory m_cameraFactory;
    AudioDeviceProvider m_audioDeviceProvider;
    struct DirectoryPins {
        int library = -1;
        int stage = -1;
        void reset();
        ~DirectoryPins() { reset(); }
    } m_pins;
    std::unique_ptr<QTemporaryDir> m_staging;
    QAudioInput m_microphone;
    QMediaRecorder m_recorder;
    std::unique_ptr<QCamera> m_camera;
    QImageCapture m_imageCapture;
    QMediaCaptureSession m_session;
    QPointer<QVideoSink> m_preview;
    QPointF m_location;
    QString m_error;
    QString m_photoPath;
    State m_state = Idle;
    quint64 m_permissionRequest = 0;
    int m_imageRequest = -1;
    bool m_keep = false;
    bool m_receivedMedia = false;
};
