#pragma once

#include <QFutureWatcher>
#include <QHash>
#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration>

#include <memory>
#include <functional>

class QSettings;
class QPointF;
class ApplicationProfiles;
namespace OsmAnd {
class IWebClient;
class GeoTileObjectsProvider;
class WeatherTileResourcesManager;
}

class WeatherForecast : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Weather forecasts use the application settings.")
    Q_PROPERTY(QString title READ title NOTIFY forecastChanged FINAL)
    Q_PROPERTY(QVariantList times READ times NOTIFY forecastChanged FINAL)
    Q_PROPERTY(int selectedTime READ selectedTime WRITE setSelectedTime NOTIFY selectionChanged FINAL)
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged FINAL)
    Q_PROPERTY(bool canPlay READ canPlay NOTIFY selectionChanged FINAL)
    Q_PROPERTY(Band band READ band WRITE setBand NOTIFY selectionChanged FINAL)
    Q_PROPERTY(float opacity READ opacity WRITE setOpacity NOTIFY selectionChanged FINAL)
    Q_PROPERTY(Band contourBand READ contourBand WRITE setContourBand NOTIFY selectionChanged FINAL)
    Q_PROPERTY(float contourOpacity READ contourOpacity WRITE setContourOpacity NOTIFY selectionChanged FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged FINAL)
    Q_PROPERTY(bool downloading READ downloading NOTIFY busyChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
    Q_PROPERTY(QString downloadSummary READ downloadSummary NOTIFY forecastChanged FINAL)
    Q_PROPERTY(bool stale READ stale NOTIFY staleChanged FINAL)
    Q_PROPERTY(bool ecmwfSelected READ ecmwfSelected WRITE setEcmwfSelected NOTIFY modelChanged FINAL)
    Q_PROPERTY(QString downloadedRegion READ downloadedRegion NOTIFY forecastChanged FINAL)
    Q_PROPERTY(QVariantList installedRegions READ installedRegions NOTIFY forecastChanged FINAL)
    Q_PROPERTY(UpdateInterval updateInterval READ updateInterval WRITE setUpdateInterval NOTIFY updatesChanged FINAL)
    Q_PROPERTY(bool wifiOnly READ wifiOnly WRITE setWifiOnly NOTIFY updatesChanged FINAL)

public:
    enum Band { Off, Clouds, Temperature, Pressure, Wind, Precipitation };
    Q_ENUM(Band)
    enum UpdateInterval { Manual, TwiceDaily, Daily, Weekly };
    Q_ENUM(UpdateInterval)

    explicit WeatherForecast(QSettings &settings, QObject *parent = nullptr);
    WeatherForecast(QSettings &settings, const QString &downloadDirectory,
                    std::shared_ptr<const OsmAnd::IWebClient> webClient = {}, QObject *parent = nullptr,
                    ApplicationProfiles *profiles = nullptr);
    WeatherForecast(QSettings &settings, const QString &downloadDirectory,
                    std::shared_ptr<const OsmAnd::IWebClient> webClient, QObject *parent,
                    ApplicationProfiles *profiles, std::function<bool()> wifiConnected,
                    std::function<qint64()> clock = {});
    ~WeatherForecast() override;

    QString title() const;
    QVariantList times() const;
    int selectedTime() const { return m_selectedTime; }
    bool playing() const { return m_playback.isActive(); }
    bool canPlay() const;
    Band band() const { return m_band; }
    float opacity() const;
    Band contourBand() const;
    float contourOpacity() const;
    bool busy() const { return m_busy; }
    bool downloading() const { return bool(m_download); }
    QString error() const { return m_error; }
    QString downloadSummary() const;
    bool stale() const;
    bool ecmwfSelected() const;
    void setEcmwfSelected(bool selected);
    QString downloadedRegion() const { return m_regionId; }
    QVariantList installedRegions() const;
    UpdateInterval updateInterval() const;
    void setUpdateInterval(UpdateInterval interval);
    bool wifiOnly() const;
    void setWifiOnly(bool enabled);

    void setSelectedTime(int selection);
    Q_INVOKABLE void togglePlayback();
    Q_INVOKABLE void stopPlayback();
    void setBand(Band band);
    void setOpacity(float opacity);
    void setContourBand(Band band);
    void setContourOpacity(float opacity);
    Q_INVOKABLE bool supportsContourBand(int band) const;

    Q_INVOKABLE bool openForecast(const QUrl &file, bool ecmwf);
    QString localRemovalError(const QUrl &file) const;
    void localFileRemoved(const QUrl &file);
    std::function<QString(const QString &)> beginCatalogReplacement(const QUrl &file);
    void finishCatalogReplacement(bool installed);
    Q_INVOKABLE bool downloadAt(const QPointF &center, bool ecmwf);
    Q_INVOKABLE bool downloadRegion(const QString &id, const QVariantList &bounds, bool ecmwf,
                                    const QString &title = {});
    Q_INVOKABLE bool openRegion(const QString &id);
    Q_INVOKABLE void cancelDownload();
    Q_INVOKABLE void clear();
    Q_INVOKABLE QStringList availableUnits(int band) const;
    Q_INVOKABLE QString unitChoice(int band) const;
    Q_INVOKABLE bool setUnitChoice(int band, const QString &unit);
    Q_INVOKABLE QString effectiveUnit(int band) const;

    struct Layer {
        std::shared_ptr<OsmAnd::WeatherTileResourcesManager> resources;
        Band band = Off;
        qint64 time = 0;
        Band contourBand = Off;
        float contourOpacity = .5f;
        QString contourUnit;
        std::shared_ptr<OsmAnd::GeoTileObjectsProvider> createContourProvider() const;
        bool operator==(const Layer &other) const
        {
            return resources == other.resources && band == other.band && time == other.time
                && contourBand == other.contourBand && contourOpacity == other.contourOpacity
                && contourUnit == other.contourUnit;
        }
    };
    Layer layer() const;

signals:
    void forecastChanged();
    void staleChanged();
    void selectionChanged();
    void playingChanged();
    void busyChanged();
    void errorChanged();
    void modelChanged();
    void updatesChanged();

private:
    class Download;
    struct Forecast {
        std::shared_ptr<OsmAnd::WeatherTileResourcesManager> resources;
        QString path;
        QList<qint64> times;
        bool ecmwf = false;
        int requestedTimes = 0;
    };
    std::shared_ptr<Forecast> m_catalogReplacement;
    static Forecast load(const QString &path, bool ecmwf,
                         const std::shared_ptr<const OsmAnd::IWebClient> &importWebClient = {});
    static Forecast fetch(const QList<QRectF> &bounds, bool ecmwf, const QString &directory,
                          const std::shared_ptr<const OsmAnd::IWebClient> &webClient,
                          const std::shared_ptr<Download> &download, qint64 startedAt);
    void setError(const QString &error);
    void refreshRegionIfDue();
    UpdateInterval regionUpdateInterval(const QVariantMap &entry) const;
    bool regionWifiOnly(const QVariantMap &entry) const;
    void setRegionUpdateOption(const QString &key, const QVariant &value);
    bool startDownload(const QString &region, const QVariantList &bounds, bool ecmwf, const QString &title = {},
                       bool automatic = false);
    bool startImport(const QUrl &file, bool ecmwf, int requestedTimes, const QString &region = {});
    void removeManagedFile(const QString &path) const;
    void applyUnits();
    void applyOpacity();
    void selectFrame(int selection);
    int lastPlaybackFrame() const;
    QString opacityKey(Band band) const;
    QString contourKey(const QString &name) const;
    QString bandKey() const;

    QSettings &m_settings;
    ApplicationProfiles *m_profiles = nullptr;
    QString m_downloadDirectory;
    std::shared_ptr<const OsmAnd::IWebClient> m_webClient;
    std::function<bool()> m_wifiConnected;
    std::function<qint64()> m_clock;
    std::shared_ptr<Download> m_download;
    QFutureWatcher<Forecast> m_import;
    QTimer m_playback;
    QTimer m_refreshTimer;
    QString m_regionId;
    QString m_requestedRegion;
    QString m_requestedTitle;
    QVariantList m_requestedBounds;
    QVariantMap m_installedRegions;
    QHash<QString, qint64> m_retryRefreshAfter;
    bool m_backgroundRefresh = false;
    int m_playbackStart = 0;
    int m_playbackEnd = 0;
    Forecast m_forecast;
    int m_selectedTime = 0;
    Band m_band = Off;
    bool m_busy = false;
    QString m_error;
};
