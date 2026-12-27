#pragma once

#include <QAbstractListModel>
#include <QPointF>
#include <QJsonArray>
#include <QJsonObject>
#include <QGeoCoordinate>
#include <QUuid>
#include <QtQml/qqmlregistration.h>

#include <array>

#include "../tracks/Tracks.h"

class QSettings;

class SearchHistory : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum class Source { Search, Navigation };
    explicit SearchHistory(const QString &path, QSettings *settings = nullptr, QObject *parent = nullptr,
                           Source source = Source::Search);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    QString error() const { return m_error; }
    int count() const { return m_entries.size(); }
    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);

    Q_INVOKABLE bool record(const QString &title, const QString &detail, const QPointF &location);
    bool recordUnnamedNavigationLocation(const QPointF &location);
    bool recordNavigationAddress(const QString &title, const QPointF &location);
    Q_INVOKABLE bool recordPoi(const QString &title, const QString &detail, const QPointF &location,
                               const QVariantMap &metadata);
    Q_INVOKABLE bool accessEntry(const QString &token);
    Q_INVOKABLE QVariantList matching(const QString &query) const;
    Q_INVOKABLE QVariantList matchingWithNavigation(const QString &query, SearchHistory *navigation,
                                                    bool showAllForShortQuery = true) const;
    Q_INVOKABLE QVariantList combinedHistory(SearchHistory *navigation) const;
    Q_INVOKABLE QVariantList filteredHistory(SearchHistory *navigation, const QString &query) const;
    Q_INVOKABLE QVariantList historyByDistance(SearchHistory *navigation, const QString &query,
                                              const QGeoCoordinate &origin, Tracks *tracks = nullptr) const;
    Q_INVOKABLE bool remove(int row);
    Q_INVOKABLE bool removeSelected(const QVariantList &rows);
    Q_INVOKABLE bool removeSelectedTokens(const QVariantList &tokens);
    Q_INVOKABLE bool clear();
    QJsonArray backupEntries() const;
    bool importBackup(const QJsonArray &items, bool validateOnly = false);
    bool available() const { return !m_loadFailed; }

signals:
    void errorChanged();
    void enabledChanged();
    void countChanged();

private:
    friend class PlaceBackup;
    friend class LocalBackupImport;
    enum Role { Title = Qt::UserRole + 1, Detail, Location, CanEnterAddress, RequiresSource, TrackFile };

    struct Entry {
        QString title;
        QString detail;
        QPointF location;
        qint64 lastAccessed = 0;
        std::array<double, 6> frequency{};
        QJsonObject backupMetadata;
        QString token = QUuid::createUuid().toString(QUuid::WithoutBraces);

        void markAccessed(qint64 now);
        double rank(qint64 now) const;
    };

    static void sort(QList<Entry> &entries, qint64 now);
    bool recordNavigationLocation(const QString &title, const QString &description,
                                  const QPointF &location);
    bool planBackup(const QJsonArray &items, QList<Entry> &entries) const;
    static QByteArray serialize(const QList<Entry> &entries);
    bool save(QList<Entry> entries);
    bool fail(const QString &error);

    QString m_path;
    Source m_source;
    QSettings *m_settings;
    QList<Entry> m_entries;
    QString m_error;
    bool m_enabled;
    bool m_loadFailed = false;
    bool m_saving = false;
};
