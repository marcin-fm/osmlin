#pragma once

#include <OsmAndCore/Map/IRasterMapLayerProvider.h>

#include <QMutex>
#include <QPointF>
#include <QString>

#include <memory>

class LocalRasterSource final : public OsmAnd::IRasterMapLayerProvider,
                                public std::enable_shared_from_this<LocalRasterSource>
{
public:
    static std::shared_ptr<LocalRasterSource> open(const QString &path);
    ~LocalRasterSource() override;

    QString path() const { return m_path; }
    QString title() const { return m_title; }
    QPointF center() const { return m_center; }
    int initialZoom() const { return m_initialZoom; }
    OsmAnd::ZoomLevel getMinZoom() const override;
    OsmAnd::ZoomLevel getMaxZoom() const override;
    OsmAnd::MapStubStyle getDesiredStubsStyle() const override
    {
        return OsmAnd::MapStubStyle::Unspecified;
    }
    uint32_t getTileSize() const override { return m_tileSize; }
    float getTileDensityFactor() const override { return 1; }
    bool supportsNaturalObtainData() const override { return true; }
    bool supportsNaturalObtainDataAsync() const override { return false; }
    bool obtainData(const OsmAnd::IMapDataProvider::Request &request,
                    std::shared_ptr<OsmAnd::IMapDataProvider::Data> &outData,
                    std::shared_ptr<OsmAnd::Metric> *metric = nullptr) override;
    void obtainDataAsync(const OsmAnd::IMapDataProvider::Request &request,
                         ObtainDataAsyncCallback callback, bool collectMetric = false) override;

private:
    struct Database;

    explicit LocalRasterSource(const QString &path);
    bool readDatabase();
    bool readDirectory();
    bool setInitialTile(int x, int y, int zoom);
    sk_sp<const SkImage> readTile(int x, int y, int zoom) const;

    QString m_path;
    QString m_title;
    QString m_extension;
    std::unique_ptr<Database> m_database;
    mutable QMutex m_databaseLock;
    QPointF m_center;
    int m_initialZoom = 0;
    int m_minZoom = 1;
    int m_maxZoom = 18;
    int m_tileSize = 256;
    bool m_bigPlanet = false;
    bool m_ellipsoid = false;
};
