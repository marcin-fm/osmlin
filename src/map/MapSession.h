#pragma once

#include <QObject>
#include <QTimer>
#include <QUrl>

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
    void save();
    void restoreOrientation();
    void saveOrientation();

    MapView &m_map;
    QSettings &m_settings;
    QTimer m_saveTimer;
    QStringList m_unavailableMaps;
    QString m_orientationProfile;
    bool m_restoringTerrainZoom = false;
    bool m_restoringTerrainPalette = false;
    bool m_restoringTerrainOpacity = false;
    bool m_restoringRasterOpacity = false;
};
