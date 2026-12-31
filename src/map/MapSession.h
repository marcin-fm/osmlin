#pragma once

#include <QObject>
#include <QTimer>
#include <QUrl>
#include "elevation/MapTerrainView.h"

class MapView;
class ApplicationProfiles;
class OnlineRasterSources;
class QSettings;

// Linux equivalent of the last-known map location in OsmandSettings.
class MapSession : public QObject
{
public:
    MapSession(MapView &map, QSettings &settings, const ApplicationProfiles *profiles = nullptr,
               OnlineRasterSources *onlineRasterSources = nullptr);
    ~MapSession() override;

    void restore(const QList<QUrl> &installed = {});

private:
    friend class MapTerrainView;
    bool terrainReady() const;
    void saveAppearance(const MapTerrainView::Appearance &before);
    void saveTerrainFiles();
    void changeTerrainMode();
    void restoreTerrain();
    void bindAppearance(const ApplicationProfiles *profiles);
    void bindGridAndGestures(const ApplicationProfiles *profiles);
    void bindOrientation(const ApplicationProfiles *profiles);
    void bindRasterSources(const ApplicationProfiles *profiles, OnlineRasterSources *onlineRasterSources);
    void bindRendering(const ApplicationProfiles *profiles);
    void bindTerrain(const ApplicationProfiles *profiles);
    void bindPointsOfInterest(const ApplicationProfiles *profiles);
    void save();
    void restoreOrientation();
    void saveOrientation();

    MapView &m_map;
    QSettings &m_settings;
    QTimer m_saveTimer;
    QStringList m_unavailableMaps;
    QString m_orientationProfile;
    const ApplicationProfiles *m_profiles = nullptr;
    QString m_terrainOwner;
    quint64 m_terrainGeneration = 0;
    int m_terrainMode = -1;
    bool m_restoringTerrain = false;
    bool m_restoringRasterOpacity = false;
};
