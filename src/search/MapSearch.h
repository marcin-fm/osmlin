#pragma once

#include "PoiConditions.h"
#include "routing/RouteProximity.h"

#include <QAbstractListModel>
#include <QFutureWatcher>
#include <QMap>
#include <QPointF>
#include <QPointer>
#include <QTimer>
#include <QVariant>
#include <QtQmlIntegration>

#include <functional>
#include <memory>
#include <optional>

class QJsonArray;
class QSettings;
class Favorites;
class SearchHistory;
Q_MOC_INCLUDE("search/SearchHistory.h")

namespace OsmAnd {
class Address;
class IObfsCollection;
class SimpleQueryController;
}

class MapSearch : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by the map view")
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged FINAL)
    Q_PROPERTY(int searchRadius READ searchRadius NOTIFY searchRadiusChanged FINAL)
    Q_PROPERTY(bool canSearchMore READ canSearchMore NOTIFY searchRadiusChanged FINAL)
    Q_PROPERTY(QVariantList categories READ categories NOTIFY categoriesChanged FINAL)
    Q_PROPERTY(QVariantList recentCategories READ recentCategories NOTIFY categoriesChanged FINAL)
    Q_PROPERTY(QString category READ category WRITE setCategory NOTIFY categoryChanged FINAL)
    Q_PROPERTY(QString filterError READ filterError NOTIFY filterErrorChanged FINAL)
    Q_PROPERTY(AddressMode addressMode READ addressMode NOTIFY addressScopeChanged FINAL)
    Q_PROPERTY(QString addressScope READ addressScope NOTIFY addressScopeChanged FINAL)
    Q_PROPERTY(QString favoriteScope READ favoriteScope NOTIFY favoriteScopeChanged FINAL)
    Q_PROPERTY(QString lastCityName READ lastCityName NOTIFY lastCityChanged FINAL)
    Q_PROPERTY(bool searchUsesMapCenter READ searchUsesMapCenter NOTIFY searchOriginChanged FINAL)
    Q_PROPERTY(QPointF resultOrigin READ resultOrigin NOTIFY resultOriginChanged FINAL)
    Q_PROPERTY(bool resultUsesMapCenter READ resultUsesMapCenter NOTIFY resultOriginChanged FINAL)

public:
    static QString structuredHouseIdentity(const QString &street, const QString &number, const QString &settlement);
    struct CustomFilter {
        QString title;
        QString name;
        QHash<QString, QStringList> categories;
        PoiConditions conditions;
    };

    static std::optional<QMap<QString, CustomFilter>> readPluginFilters(const QString &owner,
                                                                       const QJsonArray &items);
    void setPluginFilters(const QString &owner, QMap<QString, CustomFilter> filters);

    enum AddressMode { Everywhere, Address, City, Postcode };
    Q_ENUM(AddressMode)

    using AddressSources = QList<std::shared_ptr<const OsmAnd::Address>>;

    struct LastCity {
        QString name;
        QString region;
        quint64 id;
        QPointF location;
    };

    struct Result {
        enum class Source { Local, Poi, Address, Coordinate };
        QString title;
        QString detail;
        QPointF location;
        double distance;
        bool prefix;
        AddressSources addressSources;
        bool wikipedia = false;
        int addressMatch = 0;
        QVariantMap osmPoi;
        std::optional<QString> favoriteGroup;
        QString categorySuggestion;
        int matchedWords = 0;
        Source source = Source::Local;
        QString shareAddress;
        QString navigationAddress;
        bool favorite = false;
        QString poiCategoryKey;
        QString poiSubtypeKey;
        QString alternateName;
        qint64 poiRawId = -1;
        std::optional<quint64> poiObjectId;
        int preferredZoom = 0;

        bool comesBefore(const Result &other) const;
        bool sameSourcePlace(Source otherSource, const QPointF &point, const QString &name,
                             const QString &otherCategory = {}, const QString &otherSubtype = {},
                             std::optional<quint64> otherId = std::nullopt) const;
    };

    struct PoiQuery {
        std::shared_ptr<const OsmAnd::IObfsCollection> collection;
        QHash<QString, QStringList> categories;
        QString name;
        QString language;
        PoiConditions conditions;
        bool matches(const OsmAnd::Amenity &place) const;

        QList<RouteProximity::Match> alongRoute(const QList<QPointF> &route, int radius,
            const std::shared_ptr<OsmAnd::SimpleQueryController> &controller) const;
    };

    explicit MapSearch(QObject *parent = nullptr);
    ~MapSearch() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString query() const;
    void setQuery(const QString &query);
    bool busy() const;
    int searchRadius() const;
    bool canSearchMore() const;
    Q_INVOKABLE void searchMore();
    Q_INVOKABLE void enterCategorySuggestion(int row);
    QVariantList categories() const;
    Q_INVOKABLE QString historyPoiCategory(const QString &categoryKey, const QString &subtypeKey) const;
    Q_INVOKABLE QString historyPoiCategoryTitle(const QString &category) const;
    QVariantList recentCategories() const;
    Q_INVOKABLE void selectCategory(const QString &category);
    Q_INVOKABLE void removeRecentCategory(const QString &category);
    Q_INVOKABLE void clearRecentCategories();
    Q_INVOKABLE bool clearSearchHistory(SearchHistory *history);
    QString category() const;
    Q_INVOKABLE QString categoryTitle(const QString &key) const;
    void setCategory(const QString &category);
    QString filterError() const { return m_filterError; }
    Q_INVOKABLE QVariantList filterableCategories() const;
    Q_INVOKABLE QVariantList filterableConditions(const QVariantMap &categories) const;
    Q_INVOKABLE QVariantMap customFilter(const QString &id) const;
    Q_INVOKABLE QString saveCustomFilter(const QString &id, const QString &title, const QString &name,
                                         const QVariantMap &categories, const QVariantMap &conditions = {});
    Q_INVOKABLE bool removeCustomFilter(const QString &id);
    AddressMode addressMode() const { return m_addressMode; }
    QString addressScope() const;
    Q_INVOKABLE void browseAddresses(AddressMode mode);
    Q_INVOKABLE bool enterAddress(int row);
    QString favoriteScope() const;
    Q_INVOKABLE bool canEnterFavoriteGroup(int row) const;
    Q_INVOKABLE bool enterFavoriteGroup(int row);
    Q_INVOKABLE void leaveFavoriteGroup();
    Q_INVOKABLE bool hasWikipedia(int row) const;
    Q_INVOKABLE QVariantMap osmPoi(int row) const;
    Q_INVOKABLE QVariantMap historyPoiMetadata(int row) const;
    Q_INVOKABLE QString resultAddress(int row) const;
    Q_INVOKABLE bool resultFavorite(int row) const;
    Q_INVOKABLE int resultPreferredZoom(int row) const;
    Q_INVOKABLE QVariant coordinateLocation(const QString &text) const;
    Q_INVOKABLE QVariantMap coordinateMapTarget(const QString &text) const;
    Q_INVOKABLE void lookupQuickActionAddress(const QPointF &location, int requestId);
    void lookupAddress(const QPointF &location, std::function<void(const QString &)> completion);
    Q_INVOKABLE void enterLastCity();
    Q_INVOKABLE void leaveAddress();
    Q_INVOKABLE QString incompleteLatitude(const QString &text) const;
    QString lastCityName() const;
    void setSettings(QSettings &settings);
    void setCenter(const QPointF &center);
    Q_INVOKABLE void beginOriginSession(QObject *owner, const QPointF &origin, bool mapCenter);
    Q_INVOKABLE void searchAround(QObject *owner, const QPointF &origin, bool mapCenter);
    bool searchUsesMapCenter() const { return m_originSessions.isEmpty() || m_originSessions.last().origin.mapCenter; }
    QPointF resultOrigin() const { return m_resultOrigin.point; }
    bool resultUsesMapCenter() const { return m_resultOrigin.mapCenter; }
    void setFavorites(Favorites *favorites);
    void setCollection(std::shared_ptr<const OsmAnd::IObfsCollection> collection);
    std::optional<PoiQuery> poiQuery(const QString &category) const;

signals:
    void quickActionAddressReady(int requestId, const QString &address);
    void queryChanged();
    void busyChanged();
    void searchRadiusChanged();
    void categoryChanged();
    void categoriesChanged();
    void filterErrorChanged();
    void addressScopeChanged();
    void favoriteScopeChanged();
    void lastCityChanged();
    void collectionChanged();
    void searchOriginChanged();
    void resultOriginChanged();

private:
    friend class MapViewTest;

    struct Origin {
        QPointF point;
        bool mapCenter = true;
        bool operator==(const Origin &other) const { return point == other.point && mapCenter == other.mapCenter; }
    };
    struct OriginSession {
        QObject *owner;
        Origin origin;
    };

    enum Role { Title = Qt::UserRole + 1, Detail, Location, CanEnterAddress, FavoriteGroupResult, CategorySuggestion,
                CoordinateResult, NavigationAddress };

    void setFilterError(const QString &error);
    void resetSearchRadius();
    bool saveSetting(const QString &key, const QVariant &value, const QString &error);
    bool saveCustomFilters();
    bool saveRecentCategories(const QStringList &categories);
    void clearQuery();
    void enterAddressSources(AddressSources sources);
    bool coordinatesAllowed() const;
    void queueSearch(bool openingLastCity = false, bool preserveResults = false);
    void startSearch();
    void setBusy(bool busy);
    Origin searchOrigin() const;
    void endOriginSession(QObject *owner);
    void refreshSearchOrigin(const Origin &previous);
    void setResults(QList<Result> results, const Origin &origin);
    QList<Result> favoriteResults() const;
    QList<Result> localResults() const;
    struct PoiSuggestionCandidate {
        QString rawKey;
        QString id;
        QString title;
        QStringList names;
    };
    static QList<Result> matchingPoiSuggestions(const QList<PoiSuggestionCandidate> &candidates,
                                                const QString &query);

    QTimer m_debounce;
    QFutureWatcher<QList<Result>> m_worker;
    std::shared_ptr<const OsmAnd::IObfsCollection> m_collection;
    std::shared_ptr<OsmAnd::SimpleQueryController> m_controller;
    QList<Result> m_results;
    QString m_query;
    QString m_category;
    QPointer<Favorites> m_favorites;
    std::optional<QString> m_favoriteGroup;
    QString m_favoriteGroupQuery;
    QMap<QString, CustomFilter> m_customFilters;
    QMap<QString, QMap<QString, CustomFilter>> m_pluginFilters;
    QStringList m_recentCategories;
    QString m_filterError;
    AddressMode m_addressMode = Everywhere;
    QList<AddressSources> m_addressPath;
    QSettings *m_settings = nullptr;
    std::optional<LastCity> m_lastCity;
    bool m_openingLastCity = false;
    QPointF m_mapCenter;
    QList<OriginSession> m_originSessions;
    Origin m_runningOrigin;
    Origin m_resultOrigin;
    bool m_queued = false;
    quint64 m_queryGeneration = 0;
    bool m_busy = false;
    int m_radiusLevel = 1;
};
