#pragma once

#include <QObject>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QStringList>
#include <QVariantMap>
#include <QtQmlIntegration>
#include <optional>

class SmartTrackFolders : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by the saved track library")
    Q_PROPERTY(QStringList names READ names NOTIFY changed FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)

public:
    explicit SmartTrackFolders(const QString &path, QObject *parent = nullptr);

    QStringList names() const;
    QString error() const { return m_error; }
    Q_INVOKABLE QVariantMap criteria(const QString &name) const;
    Q_INVOKABLE bool isSupported(const QString &name) const;
    Q_INVOKABLE QVariantMap organization(const QString &name) const;
    Q_INVOKABLE bool setOrganization(const QString &name, const QString &type, double step);
    Q_INVOKABLE bool save(const QString &previous, const QString &name, const QVariantMap &criteria);
    Q_INVOKABLE bool remove(const QString &name);

signals:
    void changed();
    void errorChanged();

private:
    friend class PlaceBackup;
    friend class LocalBackupExport;
    friend class LocalBackupImport;
    friend class Tracks;
    struct Folder {
        std::optional<QVariantMap> criteria;
        QJsonObject android;
        QJsonObject sortModes;
    };
    using Folders = QMap<QString, Folder>;
    QString sortMode(const QString &name, const QString &key) const;
    bool setSortMode(const QString &name, const QString &key, const QString &mode);
    static std::optional<Folders> decodeBackup(const QJsonArray &entries);
    QJsonArray backupEntries() const;
    bool importBackup(const Folders &entries);
    bool commit(const Folders &folders);
    void setError(const QString &error);
    bool fail(const QString &error);

    QString m_path;
    Folders m_folders;
    QString m_error;
    bool m_loaded = false;
};
