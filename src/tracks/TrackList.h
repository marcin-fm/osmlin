#pragma once

#include "Tracks.h"

#include <QCollator>
#include <QGeoCoordinate>
#include <QSortFilterProxyModel>
#include <QtQmlIntegration>

class TrackList : public QSortFilterProxyModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(Tracks *tracks READ tracks WRITE setTracks NOTIFY tracksChanged FINAL)
    Q_PROPERTY(QGeoCoordinate reference READ reference WRITE setReference NOTIFY referenceChanged FINAL)
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY folderChanged FINAL)
    Q_PROPERTY(QString smartFolder READ smartFolder WRITE setSmartFolder NOTIFY smartFolderChanged FINAL)
    Q_PROPERTY(Tracks::SortMode sortMode READ sortMode NOTIFY sortModeChanged FINAL)
    Q_PROPERTY(QVariantList sortOptions READ sortOptions NOTIFY sortScopeChanged FINAL)
    Q_PROPERTY(QVariantMap criteria READ criteria WRITE setCriteria NOTIFY criteriaChanged FINAL)
    Q_PROPERTY(bool searching READ searching WRITE setSearching NOTIFY searchingChanged FINAL)
    Q_PROPERTY(bool validCriteria READ validCriteria NOTIFY criteriaChanged FINAL)
    Q_PROPERTY(QVariantMap organization READ organization WRITE setOrganization NOTIFY organizationChanged FINAL)
    Q_PROPERTY(QString group READ group WRITE setGroup NOTIFY groupChanged FINAL)
    Q_PROPERTY(QVariantList groups READ groups NOTIFY groupsChanged FINAL)
    Q_PROPERTY(QVariantList organizationOptions READ organizationOptions CONSTANT FINAL)
    Q_PROPERTY(QVariantMap statistics READ statistics NOTIFY statisticsChanged FINAL)
    Q_PROPERTY(QVariantMap filterValues READ filterValues NOTIFY statisticsChanged FINAL)

public:
    explicit TrackList(QObject *parent = nullptr);

    Tracks *tracks() const;
    void setTracks(Tracks *tracks);
    QGeoCoordinate reference() const { return m_reference; }
    void setReference(const QGeoCoordinate &coordinate);
    QString folder() const { return m_folder; }
    void setFolder(const QString &folder);
    QString smartFolder() const { return m_smartFolder; }
    void setSmartFolder(const QString &folder);
    Tracks::SortMode sortMode() const;
    QVariantList sortOptions() const;
    Q_INVOKABLE bool setSortMode(Tracks::SortMode mode);
    QVariantMap criteria() const { return m_criteria; }
    void setCriteria(const QVariantMap &criteria);
    bool searching() const { return m_searching; }
    void setSearching(bool searching);
    bool validCriteria() const { return m_validCriteria; }
    QVariantMap organization() const { return m_organization; }
    void setOrganization(const QVariantMap &parameters);
    QString group() const { return m_group; }
    void setGroup(const QString &key);
    QVariantList groups() const;
    QVariantList organizationOptions() const;
    QVariantMap statistics() const;
    QVariantMap filterValues() const;
    Q_INVOKABLE void requestFilterCities();
    Q_INVOKABLE bool checkCriteria(const QVariantMap &criteria) const;
    Q_INVOKABLE QStringList fileNames() const;
    Q_INVOKABLE QStringList filesInGroups(const QStringList &keys) const;

signals:
    void tracksChanged();
    void referenceChanged();
    void folderChanged();
    void smartFolderChanged();
    void sortModeChanged();
    void sortScopeChanged();
    void criteriaChanged();
    void searchingChanged();
    void organizationChanged();
    void groupChanged();
    void groupsChanged();
    void statisticsChanged();

protected:
    bool lessThan(const QModelIndex &left, const QModelIndex &right) const override;
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override;

private:
    struct Group {
        QString key;
        QString name;
        double order = 0;
        int count = 0;
    };
    Group groupFor(const Tracks::Track &track) const;
    Tracks::SortScope sortScope() const;

    QCollator m_collator;
    QGeoCoordinate m_reference;
    QString m_folder;
    QString m_smartFolder;
    QVariantMap m_criteria;
    QVariantMap m_organization;
    QString m_group;
    bool m_searching = false;
    bool m_validCriteria = true;
    QMetaObject::Connection m_sortModeConnection;
    QMetaObject::Connection m_nearestCitiesConnection;
    QList<QMetaObject::Connection> m_statisticsConnections;
};
