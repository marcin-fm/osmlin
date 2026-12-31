#pragma once

#include <QObject>
#include <QSettings>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration>
#include <atomic>
#include <functional>

class StorageLocation : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created by the application")
    Q_PROPERTY(QString dataPath READ dataPath NOTIFY changed)
    Q_PROPERTY(QString mediaPath READ mediaPath NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool pending READ pending NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(QString currentFile READ currentFile NOTIFY changed)
public:
    using LocationCheck = std::function<bool(const QString &, const QString &)>;
    StorageLocation(QSettings &settings, QString defaultPath, LocationCheck check = {});
    QString dataPath() const;
    QString mediaPath() const;
    QString error() const { return m_error; }
    bool pending() const;
    bool busy() const { return m_busy; }
    double progress() const { return m_progress; }
    QString currentFile() const { return m_currentFile; }
    Q_INVOKABLE bool schedule(const QUrl &directory, bool media);
    Q_INVOKABLE QUrl folderUrl(const QString &path) const;
    Q_INVOKABLE QString localFolderPath(const QUrl &directory) const;
    Q_INVOKABLE QUrl parentFolderUrl(const QUrl &directory) const;
    Q_INVOKABLE QString spaceDescription(const QUrl &directory) const;
    Q_INVOKABLE QString pathSpaceDescription(const QString &path) const;
    Q_INVOKABLE bool cancelPending();
    Q_INVOKABLE void cancelCopy();
    // Called before opening any data-owning service.
    Q_INVOKABLE bool migrate();
    Q_INVOKABLE bool available() const;
    Q_INVOKABLE bool retryAvailable();
    void setError(QString error);
#ifdef OSMLIN_STORAGE_TEST_BARRIER
    void setBeforeCommitForTest(std::function<void(const QString &)> barrier) { m_beforeCommitForTest = std::move(barrier); }
#endif
signals:
    void changed();
private:
    QSettings &m_settings;
    QString m_defaultPath;
    LocationCheck m_check;
    QString m_error;
    QString m_currentFile;
    double m_progress = 0;
    bool m_busy = false;
    std::atomic_bool m_cancel{false};
    quint64 m_copyGeneration = 0;
#ifdef OSMLIN_STORAGE_TEST_BARRIER
    std::function<void(const QString &)> m_beforeCommitForTest;
#endif
};
