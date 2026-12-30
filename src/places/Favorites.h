#pragma once

#include <QAbstractListModel>
#include <QColor>
#include <QPointF>
#include <QSortFilterProxyModel>
#include <QUrl>
#include <QtQmlIntegration>

#include <memory>

namespace OsmAnd {
class GpxDocument;
class IFavoriteLocationsCollection;
}

class Favorites : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
    Q_PROPERTY(int count READ count NOTIFY locationsChanged FINAL)
    Q_PROPERTY(QStringList groups READ groups NOTIFY locationsChanged FINAL)
    Q_PROPERTY(QAbstractItemModel *grouped READ grouped CONSTANT FINAL)
    Q_PROPERTY(QVariantMap parking READ parking NOTIFY locationsChanged FINAL)

public:
    struct MarkerPoint {
        QString name;
        QPointF location;
        bool passed;
        qint64 createdAt;
        qint64 visitedAt;
        QString id;
    };

    struct SearchPoint {
        QString name;
        QString group;
        QPointF location;
        QString address;
    };

    explicit Favorites(const QString &path, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    int count() const { return rowCount(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    QString error() const;
    QStringList groups() const;
    QAbstractItemModel *grouped();
    QVariantMap parking() const;
    std::shared_ptr<const OsmAnd::IFavoriteLocationsCollection> mapLocations(bool showParking = true, bool showFavorites = true) const;
    QList<SearchPoint> searchPoints() const;
    QList<MarkerPoint> markerPoints(const QString &group) const;
    QList<QPair<QString, QString>> markerGroupChanges() const;
    bool setMarkerVisitedAt(const QString &group, const QString &name, const QPointF &location, qint64 visitedAt);
    bool ensureMarkerIds();
    bool setMarkerVisitedAtById(const QString &id, qint64 visitedAt);
    bool importBackup(const QList<std::shared_ptr<const OsmAnd::GpxDocument>> &documents);
    bool replaceCloudGroup(const std::shared_ptr<const OsmAnd::GpxDocument> &incoming, const QString &group);
    bool exportGroupGpx(const QString &group, const QString &path);
    qint64 modifiedTime() const;

    Q_INVOKABLE bool add(const QString &name, const QString &group, const QPointF &location);
    Q_INVOKABLE bool addFavorite(const QString &name, const QString &group, const QPointF &location,
                                 const QString &description, const QString &address, const QVariantMap &appearance);
    Q_INVOKABLE bool remove(int row);
    Q_INVOKABLE bool importGpx(const QUrl &file);
    Q_INVOKABLE bool exportGpx(const QUrl &file);
    Q_INVOKABLE bool move(int row, const QString &group);
    Q_INVOKABLE bool moveIfUnchanged(int row, const QVariantMap &original, const QString &group);
    Q_INVOKABLE QVariantMap favoriteDetails(int row) const;
    Q_INVOKABLE QVariantList mediaAttachmentTargets() const;
    QVariantList favoritesWithMedia(const QUrl &href) const;
    Q_INVOKABLE QVariantMap mediaAttachmentSummaries() const;
    bool attachMedia(int row, const QVariantMap &original, const QUrl &href, const QString &title);
    bool detachMedia(const QString &favoriteId, const QUrl &href);
    bool replaceMediaLink(const QUrl &oldUrl, const QUrl &newUrl, const QString &title);
    bool hasMediaLink(const QUrl &href) const;
    Q_INVOKABLE bool editFavorite(int row, const QVariantMap &original, const QString &name,
                                  const QString &group, const QString &description,
                                  const QString &address);
    Q_INVOKABLE bool editFavoriteAppearance(int row, const QVariantMap &original, const QString &name,
                                            const QString &group, const QString &description,
                                            const QString &address, const QVariantMap &appearance);
    Q_INVOKABLE bool editGroup(const QString &group, const QString &name, const QString &color,
                               bool visible, bool recolorFavorites);
    Q_INVOKABLE bool editGroupAppearance(const QString &group, const QString &name, const QString &color,
                                         const QString &icon, const QString &background,
                                         bool visible, bool applyToExisting);
    Q_INVOKABLE int removableGroupCount(const QString &group) const;
    Q_INVOKABLE bool removeGroup(const QString &group);
    Q_INVOKABLE QColor groupColor(const QString &group) const;
    Q_INVOKABLE QColor appearanceColor(const QString &value, const QColor &fallback) const;
    Q_INVOKABLE QString groupIcon(const QString &group) const;
    Q_INVOKABLE QString groupBackground(const QString &group) const;
    Q_INVOKABLE bool groupVisible(const QString &group) const;
    Q_INVOKABLE QVariant specialLocation(const QString &type) const;
    Q_INVOKABLE bool setParking(const QPointF &location, int durationMinutes);
    Q_INVOKABLE bool exportParkingReminder(const QUrl &file);
    Q_INVOKABLE bool removeParking();
    Q_INVOKABLE QVariantList nearby(const QPointF &reference, int limit) const;
    Q_INVOKABLE void setSearchText(const QString &text);

signals:
    void errorChanged();
    void locationsChanged();
    void groupRenamed(const QString &oldName, const QString &newName);
    void groupRemoved(const QString &group);

private:
    enum Role { Name = Qt::UserRole + 1, Group, Location, SourceRow, GroupSection, Editable, Search };

    bool save(std::shared_ptr<OsmAnd::GpxDocument> document,
              const QString &renamedGroup = {}, const QString &newGroup = {});
    bool fail(const QString &message);
    void clearError();

    QString m_path;
    QString m_error;
    std::shared_ptr<OsmAnd::GpxDocument> m_document;
    QSortFilterProxyModel m_grouped;
    bool m_loadFailed = false;
};
