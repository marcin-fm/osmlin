#pragma once

#include <QObject>
#include <QByteArray>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration>

class ApplicationProfiles;
class Favorites;
class SearchHistory;
class RoutePlanner;
class Tracks;

namespace CloudGpx {
struct Appearance;
}

class PlaceBackup : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the application")
    Q_PROPERTY(QString error READ error NOTIFY resultChanged FINAL)
    Q_PROPERTY(QString result READ result NOTIFY resultChanged FINAL)
    Q_PROPERTY(bool supportsProfiles READ supportsProfiles CONSTANT FINAL)

public:
    struct CloudItem {
        QString type;
        QString name;
        qint64 modified = 0;
        QByteArray data;
        QByteArray info;
    };

    PlaceBackup(Favorites &favorites, Tracks &tracks, ApplicationProfiles *profiles = nullptr);
    void setSearchHistory(SearchHistory *history);
    void setNavigationHistory(SearchHistory *history);
    Q_PROPERTY(bool supportsNavigationHistory READ supportsNavigationHistory CONSTANT FINAL)
    bool supportsNavigationHistory() const { return m_navigationHistory != nullptr; }
    void setRoutePlanner(RoutePlanner *planner) { m_routePlanner = planner; emit routePlannerChanged(); }
    Q_PROPERTY(bool supportsAvoidedRoads READ supportsAvoidedRoads NOTIFY routePlannerChanged FINAL)
    bool supportsAvoidedRoads() const { return m_routePlanner != nullptr; }
    void setStyleDirectory(const QString &directory) { m_styleDirectory = directory; }
    Q_PROPERTY(bool supportsStyles READ supportsStyles CONSTANT FINAL)
    bool supportsStyles() const { return !m_styleDirectory.isEmpty(); }
    void setMapDirectory(const QString &directory) { m_mapDirectory = directory; }
    void setMetadataFile(const QString &path) { m_metadataFile = path; }
    static bool recoverResources(const QString &journal, const QString &mapDirectory, const QString &styleDirectory);
    Q_PROPERTY(bool supportsMaps READ supportsMaps CONSTANT FINAL)
    bool supportsMaps() const { return !m_mapDirectory.isEmpty(); }

    static bool isImportFileName(const QString &name);
    QString error() const { return m_error; }
    QString result() const { return m_result; }
    bool supportsProfiles() const { return m_profiles != nullptr; }
    Q_PROPERTY(bool supportsSearchHistory READ supportsSearchHistory CONSTANT FINAL)
    bool supportsSearchHistory() const { return m_searchHistory != nullptr; }
    bool importCloudGpx(const QString &path, bool favorites, const QString &folder,
                        const CloudGpx::Appearance &appearance, bool &appearanceSaved,
                        qint64 sourceTime, bool &timeSaved);
    QVariantList cloudItems() const;
    CloudItem prepareCloudItem(const QString &type, const QString &key);
    bool importCloudHistory(const QByteArray &data, bool navigation = false);
    bool replaceCloudFavorites(const QByteArray &data, const QString &group);
    Q_INVOKABLE bool exportArchive(const QUrl &destination);
    Q_INVOKABLE bool exportSelected(const QUrl &destination, bool favorites, bool tracks, bool smartFolders,
                                    bool profile = false, bool searchHistory = false, bool styles = false, bool maps = false, bool avoidedRoads = false, bool navigationHistory = false);
    Q_INVOKABLE bool exportTracks(const QStringList &files, const QUrl &destination);
    Q_INVOKABLE bool importArchive(const QUrl &source);
    Q_INVOKABLE bool importSelected(const QUrl &source, bool favorites, bool tracks, bool smartFolders,
                                    bool profiles = false, bool searchHistory = false, bool styles = false, bool maps = false, bool avoidedRoads = false, bool navigationHistory = false);

signals:
    void resultChanged();
    void cloudItemsChanged();
    void cloudFavoritesStaged();
    void routePlannerChanged();

private:
    bool applyTrackAppearance(int row, const QString &color, const QString &width);
    bool writeArchive(const QStringList &files, bool favorites, bool smartFolders, bool profile, bool searchHistory, bool styles, bool maps, bool avoidedRoads, bool navigationHistory,
                      const QUrl &destination);
    bool finish(const QString &error, const QString &result = {});

    Favorites &m_favorites;
    Tracks &m_tracks;
    bool m_importingCloudTrackSettings = false;
    ApplicationProfiles *const m_profiles;
    SearchHistory *m_searchHistory = nullptr;
    SearchHistory *m_navigationHistory = nullptr;
    RoutePlanner *m_routePlanner = nullptr;
    QString m_styleDirectory;
    QString m_mapDirectory;
    QString m_metadataFile;
    QString m_error;
    QString m_result;
};
