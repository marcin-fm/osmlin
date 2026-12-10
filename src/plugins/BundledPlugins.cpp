#include "BundledPlugins.h"
#include "settings/ApplicationProfiles.h"

#include <QSettings>

#include <algorithm>
#include <iterator>

namespace {
struct Plugin {
    const char *id;
    const char *name;
    const char *description;
    const char *icon;
    const char *listIcon;
    bool enabledByDefault = true;
    const char *profile = nullptr;
};

constexpr Plugin plugins[] = {
    {"osmand.monitoring", QT_TRANSLATE_NOOP("BundledPlugins", "Trip recording"),
     QT_TRANSLATE_NOOP("BundledPlugins", "Record your location as a GPX track."),
     "media-record", "plugin-ic_action_gps_info.svg"},
    {"osmand.parking.position", QT_TRANSLATE_NOOP("BundledPlugins", "Parking position"),
     QT_TRANSLATE_NOOP("BundledPlugins", "Mark where you parked and set an optional pickup time."),
     "car", "plugin-ic_action_parking_dark.svg"},
    {"osmand.weather", QT_TRANSLATE_NOOP("BundledPlugins", "Weather"),
     QT_TRANSLATE_NOOP("BundledPlugins", "Download forecasts and show weather layers on the map."),
     "weather-few-clouds", "plugin-ic_action_umbrella.svg"},
    {"osm.editing", QT_TRANSLATE_NOOP("BundledPlugins", "OpenStreetMap editing"),
     QT_TRANSLATE_NOOP("BundledPlugins", "Draft and publish map edits, notes, and GPX traces."),
     "document-edit", "plugin-ic_action_openstreetmap_logo.svg"},
    {"osmand.rastermaps", QT_TRANSLATE_NOOP("BundledPlugins", "Online maps"),
     QT_TRANSLATE_NOOP("BundledPlugins", "Combine raster overlays and underlays with the offline map."),
     "map-globe", "plugin-ic_world_globe_dark.svg"},
    {"osmand.wikipedia", QT_TRANSLATE_NOOP("BundledPlugins", "Wikipedia"),
     QT_TRANSLATE_NOOP("BundledPlugins", "Show places with offline Wikipedia articles on the map."),
     "help-contents", "plugin-ic_plugin_wikipedia.svg"},
    {"osmand.srtm.paid", QT_TRANSLATE_NOOP("BundledPlugins", "Topography"),
     QT_TRANSLATE_NOOP("BundledPlugins", "Show contour lines and elevation shading on the map."),
     "view-landscape", "plugin-ic_plugin_srtm.svg"},
    {"nauticalPlugin.plugin", QT_TRANSLATE_NOOP("BundledPlugins", "Nautical maps"),
     QT_TRANSLATE_NOOP("BundledPlugins", "Show depth contours and use the boat navigation profile."),
     "map-globe", "plugin-ic_plugin_nautical_map.svg", false, "boat"},
    {"osmand.aistracker", QT_TRANSLATE_NOOP("BundledPlugins", "AIS tracker"),
     QT_TRANSLATE_NOOP("BundledPlugins", "Receive vessel reports from an AIS receiver and show them on the map."),
     "network-connect", "plugin-ic_ais_sailing.svg", false, "boat"},
    {"skimaps.plugin", QT_TRANSLATE_NOOP("BundledPlugins", "Ski maps"),
     QT_TRANSLATE_NOOP("BundledPlugins", "Show ski slopes and use the skiing navigation profile."),
     "view-landscape", "plugin-ic_action_skiing.svg", false, "ski"},
    {"osmand.audionotes", QT_TRANSLATE_NOOP("BundledPlugins", "Audio/video notes"),
     QT_TRANSLATE_NOOP("BundledPlugins", "Keep photos and recordings with their map locations."),
     "camera-photo", "plugin-ic_action_plugin_media.svg", false},
    {"osmand.panoramax", QT_TRANSLATE_NOOP("BundledPlugins", "Panoramax"),
     QT_TRANSLATE_NOOP("BundledPlugins", "Show community street imagery and photo sequences on the map."),
     "camera-photo", "plugin-ic_action_panoramax.svg", false},
    {"osmand.mapillary", QT_TRANSLATE_NOOP("BundledPlugins", "Mapillary"),
     QT_TRANSLATE_NOOP("BundledPlugins", "Show Mapillary street imagery and panoramas."),
     "camera-photo", "plugin-ic_action_mapillary.svg", false},
    {"osmand.accessibility", QT_TRANSLATE_NOOP("BundledPlugins", "Accessibility"),
     QT_TRANSLATE_NOOP("BundledPlugins", "Read position details and announce the direction to your destination."),
     "preferences-desktop-accessibility", "plugin-ic_plugin_accessibility.svg", false},
    {"osmand.antplus", QT_TRANSLATE_NOOP("BundledPlugins", "External sensors"),
     QT_TRANSLATE_NOOP("BundledPlugins", "Read Bluetooth heart rate, cycling, and running measurements and save them with recorded tracks."),
     "preferences-system-bluetooth", "plugin-ic_action_external_sensor.svg", false},
    {"osmand.odb", QT_TRANSLATE_NOOP("BundledPlugins", "Vehicle metrics"),
     QT_TRANSLATE_NOOP("BundledPlugins", "Show vehicle speed and engine speed from a Bluetooth OBD-II adapter."),
     "car", "plugin-ic_action_car_info.svg", false},
    {"osmand.development", QT_TRANSLATE_NOOP("BundledPlugins", "Development"),
     QT_TRANSLATE_NOOP("BundledPlugins", "Show map rendering diagnostics."),
     "utilities-system-monitor", "plugin-ic_action_laptop.svg", false},
    {"osmand.astronomy", QT_TRANSLATE_NOOP("BundledPlugins", "Astronomy"),
     QT_TRANSLATE_NOOP("BundledPlugins", "Explore the sky and upcoming eclipses at the map center."),
     "weather-clear-night", "plugin-ic_action_telescope.svg", false},
};

QString enabledKey(const QString &id)
{
    return QStringLiteral("plugins/") + id + QStringLiteral("/enabled");
}

QString activatedProfileKey(const QString &id)
{
    return QStringLiteral("plugins/") + id + QStringLiteral("/activatedProfile");
}

bool profileAvailable(const ApplicationProfiles &profiles, QLatin1StringView id)
{
    for (const auto &entry : profiles.profiles()) {
        const auto profile = entry.toMap();
        if (profile.value(QStringLiteral("id")).toString() == id)
            return profile.value(QStringLiteral("available")).toBool();
    }
    return false;
}
}

BundledPlugins::BundledPlugins(QSettings &settings, ApplicationProfiles *profiles)
    : m_settings(settings), m_profiles(profiles)
{
    // These features were always available in osmlin before they gained a switch.
    for (const auto &plugin : plugins) {
        const auto id = QString::fromLatin1(plugin.id);
        if (!m_settings.value(enabledKey(id), plugin.enabledByDefault).toBool())
            continue;
        m_activeIds.append(id);
        if (m_profiles && plugin.profile && !m_settings.contains(activatedProfileKey(id))) {
            const QLatin1StringView profile(plugin.profile);
            const bool activated = !profileAvailable(*m_profiles, profile);
            m_settings.setValue(activatedProfileKey(id), activated);
            if (activated)
                m_profiles->setAvailable(QString(profile), true);
        }
    }
    if (m_profiles) {
        connect(m_profiles, &ApplicationProfiles::availabilityChanged, this, [this] {
            for (const auto &plugin : plugins) {
                if (plugin.profile && !profileAvailable(*m_profiles, QLatin1StringView(plugin.profile))
                    && m_activeIds.contains(QString::fromLatin1(plugin.id))) {
                    m_settings.setValue(activatedProfileKey(QString::fromLatin1(plugin.id)), false);
                }
            }
        });
    }
}

QVariantList BundledPlugins::catalog() const
{
    QVariantList result;
    for (const auto &plugin : plugins) {
        result.append(QVariantMap{
            {QStringLiteral("id"), QString::fromLatin1(plugin.id)},
            {QStringLiteral("name"), tr(plugin.name)},
            {QStringLiteral("description"), tr(plugin.description)},
            {QStringLiteral("icon"), QString::fromLatin1(plugin.icon)},
            {QStringLiteral("listIcon"), QString::fromLatin1(plugin.listIcon)},
        });
    }
    return result;
}

bool BundledPlugins::setEnabled(const QString &id, bool enabled)
{
    const auto plugin = std::find_if(std::begin(plugins), std::end(plugins), [&id](const Plugin &plugin) {
            return id == QLatin1StringView(plugin.id);
        });
    if (plugin == std::end(plugins))
        return false;

    if (enabled == m_activeIds.contains(id))
        return true;

    if (plugin->profile && m_profiles) {
        const QLatin1StringView profile(plugin->profile);
        const auto ownedKey = activatedProfileKey(id);
        if (enabled) {
            m_settings.setValue(ownedKey, !profileAvailable(*m_profiles, profile));
            m_profiles->setAvailable(QString(profile), true);
        } else {
            const auto owned = m_settings.value(ownedKey, false).toBool();
            if (owned) {
                const auto other = std::find_if(std::begin(plugins), std::end(plugins),
                    [this, &id, profile](const Plugin &candidate) {
                        return candidate.profile && QLatin1StringView(candidate.profile) == profile
                            && QLatin1StringView(candidate.id) != id
                            && m_activeIds.contains(QString::fromLatin1(candidate.id));
                    });
                if (other != std::end(plugins))
                    m_settings.setValue(activatedProfileKey(QString::fromLatin1(other->id)), true);
                else
                    m_profiles->setAvailable(QString(profile), false);
            }
            m_settings.remove(ownedKey);
        }
    }

    m_settings.setValue(enabledKey(id), enabled);
    if (enabled)
        m_activeIds.append(id);
    else
        m_activeIds.removeOne(id);
    emit activeIdsChanged();
    return true;
}
