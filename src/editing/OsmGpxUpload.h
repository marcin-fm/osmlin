#pragma once

#include "OsmAccount.h"

#include <QNetworkAccessManager>
#include <QUrl>
#include <QtQmlIntegration>

class QNetworkReply;
class QSettings;
class Tracks;

// Android's UploadGPXFilesTask: submit selected traces one at a time.
class OsmGpxUpload : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by the application")
    Q_PROPERTY(OsmAccount *account READ account CONSTANT FINAL)
    Q_PROPERTY(QString visibility READ visibility NOTIFY visibilityChanged FINAL)
    Q_PROPERTY(bool uploading READ uploading NOTIFY changed FINAL)
    Q_PROPERTY(QString status READ status NOTIFY changed FINAL)
    Q_PROPERTY(QStringList failures READ failures NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList savedUploads READ savedUploads NOTIFY changed FINAL)

public:
    OsmGpxUpload(Tracks &tracks, OsmAccount &account, QSettings &settings,
                 QUrl endpoint = QUrl(QStringLiteral("https://api.openstreetmap.org/api/0.6/gpx/create")));

    OsmAccount *account() const { return &m_account; }
    QString visibility() const { return m_visibility; }
    bool uploading() const { return m_uploading; }
    QString status() const { return m_status; }
    QStringList failures() const { return m_failures; }
    QVariantList savedUploads() const { return m_savedUploads; }

    Q_INVOKABLE QString defaultActivity(const QStringList &files) const;
    Q_INVOKABLE bool upload(const QStringList &files, const QString &description, const QString &tags,
                            const QString &visibility);
    Q_INVOKABLE bool retrySaved(const QString &file, bool checkedPrevious);
    Q_INVOKABLE bool dismissSaved(const QString &file);

signals:
    void visibilityChanged();
    void changed();

private:
    void next();
    void finishItem(const QString &error = {});
    bool saveQueue(const QVariantList &entries);
    QVariantMap saved(const QString &file) const;
    bool updateSaved(const QString &file, const QString &state, const QString &error = {});

    Tracks &m_tracks;
    OsmAccount &m_account;
    QSettings &m_settings;
    QUrl m_endpoint;
    QNetworkAccessManager m_network;
    QString m_visibility;
    QString m_status;
    QStringList m_failures;
    QStringList m_pending;
    QStringList m_tags;
    QString m_description;
    QString m_defaultActivity;
    QString m_current;
    QVariantList m_savedUploads;
    qsizetype m_total = 0;
    qsizetype m_uploaded = 0;
    bool m_uploading = false;
    bool m_retryUncertain = false;
};
