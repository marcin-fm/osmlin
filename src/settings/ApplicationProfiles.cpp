#include "ApplicationProfiles.h"
#include "search/CoordinateFormats.h"
#include "routing/NavigationInfo.h"
#include "backup/ProfileArchive.h"
#include "search/ProjectedCoordinates.h"
#include "routing/RouteProvider.h"

#include <QColor>
#include <QHash>
#include <QJsonDocument>
#include <QLocale>
#include <QSet>
#include <QSettings>
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <utility>

int ApplicationProfiles::myPlacesTab() const
{
    return m_settings.value(QStringLiteral("places/tab")).toInt() == 1 ? 1 : 0;
}

void ApplicationProfiles::setMyPlacesTab(int tab)
{
    if ((tab != 0 && tab != 1) || tab == myPlacesTab())
        return;
    m_settings.setValue(QStringLiteral("places/tab"), tab);
    emit myPlacesTabChanged();
}

QString ApplicationProfiles::dashboardEntry() const
{
    const auto entry = m_settings.value(QStringLiteral("dashboard/entry")).toString();
    return entry == QStringLiteral("dashboard") || entry == QStringLiteral("menu") ? entry : QString();
}

void ApplicationProfiles::setDashboardEntry(const QString &entry)
{
    if ((entry != QStringLiteral("dashboard") && entry != QStringLiteral("menu")) || entry == dashboardEntry())
        return;
    m_settings.setValue(QStringLiteral("dashboard/entry"), entry);
    emit dashboardEntryChanged();
}

QVariantMap ApplicationProfiles::dashboardOptions() const
{
    return {{QStringLiteral("route"), m_settings.value(QStringLiteral("dashboard/route"), true)},
            {QStringLiteral("waypoints"), m_settings.value(QStringLiteral("dashboard/waypoints"), true)},
            {QStringLiteral("history"), m_settings.value(QStringLiteral("dashboard/history"), true)},
            {QStringLiteral("favorites"), m_settings.value(QStringLiteral("dashboard/favorites"), true)},
            {QStringLiteral("plugins"), m_settings.value(QStringLiteral("dashboard/plugins"), true)},
            {QStringLiteral("historyRows"), qBound(1, m_settings.value(QStringLiteral("dashboard/historyRows"), 5).toInt(), 10)},
            {QStringLiteral("favoriteRows"), qBound(1, m_settings.value(QStringLiteral("dashboard/favoriteRows"), 5).toInt(), 10)}};
}

bool ApplicationProfiles::setDashboardOptions(const QVariantMap &options)
{
    for (const auto &key : {QStringLiteral("route"), QStringLiteral("history"), QStringLiteral("favorites")}) {
        if (!options.contains(key) || options.value(key).metaType().id() != QMetaType::Bool)
            return false;
    }
    for (const auto &key : {QStringLiteral("plugins"), QStringLiteral("waypoints")}) {
        if (options.contains(key) && options.value(key).metaType().id() != QMetaType::Bool)
            return false;
    }
    for (const auto &key : {QStringLiteral("historyRows"), QStringLiteral("favoriteRows")}) {
        bool ok = false;
        const int rows = options.value(key).toInt(&ok);
        if (!options.contains(key) || !ok || rows < 1 || rows > 10)
            return false;
    }
    if (dashboardOptions() == options)
        return true;
    for (auto it = options.cbegin(); it != options.cend(); ++it) {
        if (dashboardOptions().contains(it.key()))
            m_settings.setValue(QStringLiteral("dashboard/") + it.key(), it.value());
    }
    emit dashboardOptionsChanged();
    return true;
}
namespace {
const auto defaultId = QStringLiteral("default");
struct Profile {
    const char *id;
    const char *label;
    const char *parent;
    const char *icon;
};

// ApplicationMode.java registers these built-in profiles and their parents.
constexpr Profile builtIn[] = {
    {"default", QT_TRANSLATE_NOOP("ApplicationProfiles", "Browse map"), "", "ic_world_globe_dark"},
    {"car", QT_TRANSLATE_NOOP("ApplicationProfiles", "Driving"), "", "ic_action_car_dark"},
    {"bicycle", QT_TRANSLATE_NOOP("ApplicationProfiles", "Cycling"), "", "ic_action_bicycle_dark"},
    {"pedestrian", QT_TRANSLATE_NOOP("ApplicationProfiles", "Walking"), "", "ic_action_pedestrian_dark"},
    {"truck", QT_TRANSLATE_NOOP("ApplicationProfiles", "Truck"), "car", "ic_action_truck_dark"},
    {"motorcycle", QT_TRANSLATE_NOOP("ApplicationProfiles", "Motorcycle"), "car", "ic_action_motorcycle_dark"},
    {"moped", QT_TRANSLATE_NOOP("ApplicationProfiles", "Moped"), "bicycle", "ic_action_motor_scooter"},
    {"public_transport", QT_TRANSLATE_NOOP("ApplicationProfiles", "Public transport"), "", "ic_action_bus_dark"},
    {"train", QT_TRANSLATE_NOOP("ApplicationProfiles", "Train"), "", "ic_action_train"},
    {"boat", QT_TRANSLATE_NOOP("ApplicationProfiles", "Boat"), "", "ic_action_sail_boat_dark"},
    {"aircraft", QT_TRANSLATE_NOOP("ApplicationProfiles", "Aircraft"), "", "ic_action_aircraft"},
    {"ski", QT_TRANSLATE_NOOP("ApplicationProfiles", "Skiing"), "", "ic_action_skiing"},
    {"horse", QT_TRANSLATE_NOOP("ApplicationProfiles", "Horseback riding"), "", "ic_action_horse"},
};

const Profile *builtInProfile(const QString &id)
{
    const auto found = std::find_if(std::begin(builtIn), std::end(builtIn),
        [&id](const Profile &profile) { return id == QLatin1String(profile.id); });
    return found == std::end(builtIn) ? nullptr : found;
}

bool isProfileIcon(const QString &icon)
{
    return std::any_of(std::begin(builtIn), std::end(builtIn),
        [&icon](const Profile &candidate) { return icon == QLatin1String(candidate.icon); });
}

void setProfileAppearance(QVariantMap &profile, const Profile &fallback, const QJsonObject &metadata = {})
{
    static const QHash<QString, QRgb> colors{
        {QStringLiteral("PURPLE"), 0x732EEB}, {QStringLiteral("GREEN"), 0x0EBE92},
        {QStringLiteral("BLUE"), 0x007EB3}, {QStringLiteral("RED"), 0xFF2200},
        {QStringLiteral("DARK_YELLOW"), 0xF0B400}, {QStringLiteral("MAGENTA"), 0xCC0063},
    };
    auto icon = metadata.value(QStringLiteral("iconName")).toString();
    if (icon == QStringLiteral("ic_bicycle"))
        icon = QStringLiteral("ic_action_bicycle_dark");
    if (!isProfileIcon(icon))
        icon = QString::fromLatin1(fallback.icon);

    auto color = QColor::fromRgb(colors.value(metadata.value(QStringLiteral("iconColor")).toString(), 0x237BFF));
    const auto custom = metadata.value(QStringLiteral("customIconColor"));
    if (custom.isDouble()) {
        const auto value = custom.toDouble();
        if (value >= -2147483648.0 && value <= 2147483647.0 && std::trunc(value) == value)
            color = QColor::fromRgba(static_cast<QRgb>(static_cast<qint32>(value)));
    }

    profile.insert(QStringLiteral("iconId"), icon);
    profile.insert(QStringLiteral("icon"), QStringLiteral("qrc:/profile-icons/%1.svg").arg(icon));
    profile.insert(QStringLiteral("color"), color);
}

// Route calculation preferences use the routing engine's profile ID and are shared
// by profiles that use the same engine. Only copy settings owned by the app profile.
constexpr const char *profileSettingsPaths[]{
    "units/%1", "widgets/%1", "quickActions/%1", "keyboard/%1", "map/appearance/%1", "map/orientationByProfile/%1",
    "map/coordinateGrid/%1", "recording/options/%1", "recording/live/%1",
    "profiles/%1/accessibility", "profiles/%1/osmNotes", "profiles/%1/mediaNotes",
    "profiles/%1/panoramax", "profiles/%1/mapillary",
    "profiles/androidPreferences/%1", "profiles/androidModeMetadata/%1", "profiles/androidItemMetadata/%1",
    "plugins/osmand.antplus/saveHeartRate/%1",
    "plugins/osmand.obd2/preferences/%1",
};

void copyProfileSettings(QSettings &settings, const QString &sourceId, const QString &targetId)
{
    const auto keys = settings.allKeys();
    const auto monitoringKey = QStringLiteral("recording/live/%1").arg(sourceId);
    for (const char *pattern : profileSettingsPaths) {
        const auto path = QString::fromLatin1(pattern);
        const auto source = path.arg(sourceId);
        const auto target = path.arg(targetId);
        for (const auto &key : keys) {
            if ((key == source || key.startsWith(source + u'/')) && key != monitoringKey)
                settings.setValue(target + key.sliced(source.size()), settings.value(key));
        }
    }
}

bool hasProfileSettings(const QSettings &settings, const QString &id)
{
    const auto keys = settings.allKeys();
    for (const char *pattern : profileSettingsPaths) {
        const auto path = QString::fromLatin1(pattern).arg(id);
        for (const auto &key : keys) {
            if (key == path || key.startsWith(path + u'/'))
                return true;
        }
    }
    return false;
}

struct EnumPreference {
    const char *path;
    const char *androidKey;
    std::initializer_list<const char *> values;
};

const EnumPreference enumPreferences[]{
    {"units/%1/distance", "default_metric_system",
     {"KILOMETERS_AND_METERS", "MILES_AND_FEET", "MILES_AND_METERS", "MILES_AND_YARDS",
      "NAUTICAL_MILES_AND_METERS", "NAUTICAL_MILES_AND_FEET"}},
    {"units/%1/speed", "default_speed_system",
     {"KILOMETERS_PER_HOUR", "MILES_PER_HOUR", "METERS_PER_SECOND", "MINUTES_PER_MILE",
      "MINUTES_PER_KILOMETER", "NAUTICALMILES_PER_HOUR"}},
    {"units/%1/altitude", "altitude_metrics", {"METERS", "FEET"}},
    {"units/%1/angle", "angular_measurement", {"DEGREES", "DEGREES360", "MILLIRADS"}},
    {"map/appearance/%1/palette", "daynight_mode", {"DAY", "NIGHT", "APP_THEME", "AUTO", "SENSOR"}},
    {"map/appearance/%1/locationRadiusVisibility", "location_radius_visibility",
     {"OFF", "RESTING", "NAVIGATION", "RESTING_NAVIGATION"}},
    {"map/orientationByProfile/%1/mode", "rotate_map", {"0", "1", "2", "3"}},
    {"profiles/%1/accessibility/mode", "accessibility_mode", {"DEFAULT", "ON", "OFF"}},
};

constexpr const char *accessibilityFlags[][2]{
    {"smartAnnouncements", "accessibility_smart_autoannounce"},
    {"directionHaptics", "direction_haptic_feedback"},
    {"directionAudio", "direction_audio_feedback"},
};

struct ScalePreference {
    const char *path;
    const char *androidKey;
    int minimum;
    int maximum;
};

constexpr double speechRates[]{0.5, 0.75, 1.0, 1.25, 1.5, 2.0};

bool validSpeechRate(double rate)
{
    return std::find(std::begin(speechRates), std::end(speechRates), rate) != std::end(speechRates);
}

constexpr ScalePreference scalePreferences[]{
    {"map/appearance/%1/magnifier", "map_density_n", 25, 400},
    {"map/appearance/%1/textScale", "text_scale", 33, 300},
};

struct RecordingPreference {
    const char *androidKey;
    const char *optionKey;
    int maximum;
};

constexpr RecordingPreference recordingPreferences[]{
    {"save_track_min_distance", "distance", 50},
    {"save_track_precision", "accuracy", 100},
};

const QHash<QString, QString> androidRenderers{
    {QStringLiteral("OsmAnd"), QStringLiteral("default")},
    {QStringLiteral("Touring view (contrast and details)"), QStringLiteral("Touring-view_(more-contrast-and-details)")},
    {QStringLiteral("Winter and ski"), QStringLiteral("skimap")},
    {QStringLiteral("Topo"), QStringLiteral("topo")},
    {QStringLiteral("Nautical"), QStringLiteral("nautical")},
    {QStringLiteral("Marine"), QStringLiteral("marine")},
    {QStringLiteral("OSM-carto"), QStringLiteral("osm-carto")},
    {QStringLiteral("Offroad"), QStringLiteral("offroad")},
    {QStringLiteral("Desert"), QStringLiteral("desert")},
    {QStringLiteral("Snowmobile"), QStringLiteral("snowmobile")},
    {QStringLiteral("LightRS"), QStringLiteral("LightRS")},
    {QStringLiteral("UniRS"), QStringLiteral("UniRS")}
};

void restoreProfilePreferences(QSettings &settings, const QString &id, const QJsonObject &prefs, bool onlyMissing = false)
{
    const auto put = [&](const QString &key, const QVariant &value) {
        if (!onlyMissing || !settings.contains(key))
            settings.setValue(key, value);
    };
    // Enum preferences in Android .osf files store their enum names as strings.
    for (const auto &pref : enumPreferences) {
        const auto &choices = pref.values;
        const auto value = prefs.value(QLatin1StringView(pref.androidKey)).toVariant().toString();
        const auto found = std::find_if(choices.begin(), choices.end(),
                                        [&value](const char *choice) { return value == QLatin1StringView(choice); });
        if (found != choices.end())
            put(QString::fromLatin1(pref.path).arg(id), int(found - choices.begin()));
    }
    for (const auto &pref : scalePreferences) {
        const double percent = prefs.value(QLatin1StringView(pref.androidKey)).toVariant().toDouble() * 100;
        if (std::isfinite(percent) && percent >= pref.minimum - 0.5 && percent < pref.maximum + 0.5)
            put(QString::fromLatin1(pref.path).arg(id), qRound(percent));
    }
    const auto accessibility = QStringLiteral("profiles/%1/accessibility/").arg(id);
    const auto directionStyle = prefs.value("direction_style").toString();
    if (directionStyle == u"CLOCKWISE" || directionStyle == u"SIDEWISE")
        put(accessibility + u"clockDirections", directionStyle == u"CLOCKWISE");
    for (const auto &[setting, androidKey] : accessibilityFlags) {
        const auto value = prefs.value(QLatin1StringView(androidKey)).toVariant().toString();
        if (value == u"true" || value == u"false")
            put(accessibility + QLatin1StringView(setting), value == u"true");
    }
    bool validPeriod = false;
    const int milliseconds = prefs.value("accessibility_autoannounce_period").toVariant().toInt(&validPeriod);
    if (validPeriod && milliseconds % 1000 == 0
        && NavigationInfo::isAnnouncementIntervalSupported(milliseconds / 1000))
        put(accessibility + u"announcementSeconds", milliseconds / 1000);
    const auto speechRate = prefs.value("speech_rate").toVariant().toDouble();
    if (validSpeechRate(speechRate))
        put(accessibility + u"speechRate", speechRate);
    const auto appearance = QStringLiteral("map/appearance/%1/").arg(id);
    const auto renderer = prefs.value("renderer").toString();
    if (!renderer.isEmpty())
        put(appearance + u"style", androidRenderers.value(renderer, renderer));
    const auto language = prefs.value("map_preferred_locale").toString();
    if (!language.isEmpty())
        put(appearance + u"labelLanguage", language);
    // Android records milliseconds; the recorder stores whole seconds.
    bool validInterval = false;
    const double intervalMs = prefs.value("save_track_interval").toVariant().toDouble(&validInterval);
    if (validInterval && std::isfinite(intervalMs) && intervalMs >= 0 && intervalMs <= 300000
        && std::fmod(intervalMs, 1000.0) == 0) {
        const auto key = QStringLiteral("recording/options/%1").arg(id);
        auto options = settings.value(key).toMap();
        if (!onlyMissing || !options.contains(QStringLiteral("interval")))
            options.insert(QStringLiteral("interval"), int(intervalMs / 1000));
        settings.setValue(key, options);
    }
    for (const auto &pref : recordingPreferences) {
        bool valid = false;
        const double value = prefs.value(QLatin1StringView(pref.androidKey)).toVariant().toDouble(&valid);
        if (valid && std::isfinite(value) && value >= 0 && value <= pref.maximum && std::trunc(value) == value) {
            const auto key = QStringLiteral("recording/options/%1").arg(id);
            auto options = settings.value(key).toMap();
            if (!onlyMissing || !options.contains(QLatin1StringView(pref.optionKey)))
                options.insert(QLatin1StringView(pref.optionKey), int(value));
            settings.setValue(key, options);
        }
    }
}

QJsonObject profilePreferences(const QSettings &settings, const QString &id)
{
    const auto key = QStringLiteral("profiles/androidPreferences/%1").arg(id);
    auto prefs = QJsonDocument::fromJson(settings.value(key).toByteArray()).object();
    for (const auto &pref : enumPreferences) {
        bool valid = false;
        const int index = settings.value(QString::fromLatin1(pref.path).arg(id)).toInt(&valid);
        if (valid && index >= 0 && size_t(index) < pref.values.size())
            prefs.insert(QLatin1StringView(pref.androidKey), QString::fromLatin1(pref.values.begin()[index]));
    }
    for (const auto &pref : scalePreferences) {
        const int percent = settings.value(QString::fromLatin1(pref.path).arg(id)).toInt();
        if (percent >= pref.minimum && percent <= pref.maximum)
            prefs.insert(QLatin1StringView(pref.androidKey), QString::number(percent / 100.0));
    }
    const auto accessibility = QStringLiteral("profiles/%1/accessibility/").arg(id);
    const auto clockKey = accessibility + u"clockDirections";
    if (settings.contains(clockKey))
        prefs.insert("direction_style", settings.value(clockKey).toBool()
                         ? QStringLiteral("CLOCKWISE") : QStringLiteral("SIDEWISE"));
    for (const auto &[setting, androidKey] : accessibilityFlags) {
        const auto key = accessibility + QLatin1StringView(setting);
        if (settings.contains(key))
            prefs.insert(QLatin1StringView(androidKey), settings.value(key).toBool()
                             ? QStringLiteral("true") : QStringLiteral("false"));
    }
    const auto announcementKey = accessibility + u"announcementSeconds";
    const int seconds = settings.value(announcementKey).toInt();
    if (settings.contains(announcementKey) && NavigationInfo::isAnnouncementIntervalSupported(seconds))
        prefs.insert("accessibility_autoannounce_period", QString::number(seconds * 1000));
    const auto speechRateKey = accessibility + u"speechRate";
    const auto speechRate = settings.value(speechRateKey).toDouble();
    if (settings.contains(speechRateKey) && validSpeechRate(speechRate))
        prefs.insert(QStringLiteral("speech_rate"), speechRate);
    const auto appearance = QStringLiteral("map/appearance/%1/").arg(id);
    const auto style = settings.value(appearance + u"style").toString();
    if (!style.isEmpty())
        prefs.insert("renderer", androidRenderers.key(style, style));
    const auto languageKey = appearance + u"labelLanguage";
    if (settings.contains(languageKey))
        prefs.insert("map_preferred_locale", settings.value(languageKey).toString());
    const auto options = settings.value(QStringLiteral("recording/options/%1").arg(id)).toMap();
    bool validInterval = false;
    const int recordingSeconds = options.value(QStringLiteral("interval")).toInt(&validInterval);
    if (validInterval && recordingSeconds >= 0 && recordingSeconds <= 300)
        prefs.insert("save_track_interval", QString::number(recordingSeconds * 1000));
    for (const auto &pref : recordingPreferences) {
        bool valid = false;
        const int value = options.value(QLatin1StringView(pref.optionKey)).toInt(&valid);
        if (valid && value >= 0 && value <= pref.maximum)
            prefs.insert(QLatin1StringView(pref.androidKey), QString::number(value));
    }
    return prefs;
}

struct Widget {
    const char *id;
    const char *label;
    const char *panel;
    bool enabledByDefault = true;
};

constexpr Widget widgetsCatalog[] = {
    {"nextTurn", QT_TRANSLATE_NOOP("ApplicationProfiles", "Next turn"), "maneuvers"},
    {"followingTurn", QT_TRANSLATE_NOOP("ApplicationProfiles", "Following turn"), "maneuvers"},
    {"streetName", QT_TRANSLATE_NOOP("ApplicationProfiles", "Street name"), "maneuvers", false},
    {"lanes", QT_TRANSLATE_NOOP("ApplicationProfiles", "Lanes"), "maneuvers"},
    {"distance", QT_TRANSLATE_NOOP("ApplicationProfiles", "Distance to destination"), "trip"},
    {"time", QT_TRANSLATE_NOOP("ApplicationProfiles", "Arrival time"), "trip"},
    {"intermediate_distance", QT_TRANSLATE_NOOP("ApplicationProfiles", "Distance to intermediate destination"), "trip", false},
    {"time_to_intermediate", QT_TRANSLATE_NOOP("ApplicationProfiles", "Time to intermediate destination"), "trip", false},
    {"speedLimit", QT_TRANSLATE_NOOP("ApplicationProfiles", "Speed limit"), "trip"},
    {"speed", QT_TRANSLATE_NOOP("ApplicationProfiles", "Current speed"), "trip"},
    {"average_speed", QT_TRANSLATE_NOOP("ApplicationProfiles", "Average speed"), "device", false},
    {"max_speed", QT_TRANSLATE_NOOP("ApplicationProfiles", "Maximum speed"), "device", false},
    {"altitude", QT_TRANSLATE_NOOP("ApplicationProfiles", "Altitude at current location"), "location", false},
    {"trueBearing", QT_TRANSLATE_NOOP("ApplicationProfiles", "True bearing"), "location", false},
    {"magnetic_bearing", QT_TRANSLATE_NOOP("ApplicationProfiles", "Magnetic bearing"), "location", false},
    {"relative_bearing", QT_TRANSLATE_NOOP("ApplicationProfiles", "Relative bearing"), "location", false},
    {"coordinates_map_center", QT_TRANSLATE_NOOP("ApplicationProfiles", "Map center coordinates"), "coordinates", false},
    {"coordinates_current_location", QT_TRANSLATE_NOOP("ApplicationProfiles", "Current location coordinates"), "coordinates", false},
    {"side_marker_1", QT_TRANSLATE_NOOP("ApplicationProfiles", "First map marker"), "markers", false},
    {"side_marker_2", QT_TRANSLATE_NOOP("ApplicationProfiles", "Second map marker"), "markers", false},
    {"day_night_mode_sun_position", QT_TRANSLATE_NOOP("ApplicationProfiles", "Sun position"), "solar", false},
    {"day_night_mode_sunrise", QT_TRANSLATE_NOOP("ApplicationProfiles", "Sunrise"), "solar", false},
    {"day_night_mode_sunset", QT_TRANSLATE_NOOP("ApplicationProfiles", "Sunset"), "solar", false},
    {"plain_time", QT_TRANSLATE_NOOP("ApplicationProfiles", "Current time"), "device", false},
    {"battery", QT_TRANSLATE_NOOP("ApplicationProfiles", "Battery level"), "device", false},
    {"gps_info", QT_TRANSLATE_NOOP("ApplicationProfiles", "GPS information"), "device", false},
    {"monitoring", QT_TRANSLATE_NOOP("ApplicationProfiles", "Trip recording distance"), "recording", false},
    {"trip_recording_time", QT_TRANSLATE_NOOP("ApplicationProfiles", "Trip recording duration"), "recording", false},
    {"trip_recording_max_speed", QT_TRANSLATE_NOOP("ApplicationProfiles", "Trip recording maximum speed"), "recording", false},
    {"trip_recording_avg_speed", QT_TRANSLATE_NOOP("ApplicationProfiles", "Trip recording average speed"), "recording", false},
    {"trip_recording_moving_time", QT_TRANSLATE_NOOP("ApplicationProfiles", "Trip recording moving time"), "recording", false},
    {"trip_recording_uphill", QT_TRANSLATE_NOOP("ApplicationProfiles", "Trip recording ascent"), "recording", false},
    {"trip_recording_downhill", QT_TRANSLATE_NOOP("ApplicationProfiles", "Trip recording descent"), "recording", false},
    {"trip_recording_slope", QT_TRANSLATE_NOOP("ApplicationProfiles", "Trip recording average slope"), "recording", false},
    {"sensor_speed", QT_TRANSLATE_NOOP("ApplicationProfiles", "Sensor speed"), "sensors", false},
    {"sensor_cadence", QT_TRANSLATE_NOOP("ApplicationProfiles", "Sensor cadence"), "sensors", false},
    {"sensor_distance", QT_TRANSLATE_NOOP("ApplicationProfiles", "Sensor distance"), "sensors", false},
    {"radius_ruler", QT_TRANSLATE_NOOP("ApplicationProfiles", "Radius ruler"), "location", false},
    {"obd_speed", QT_TRANSLATE_NOOP("ApplicationProfiles", "Vehicle speed"), "obd", false},
    {"obd_rpm", QT_TRANSLATE_NOOP("ApplicationProfiles", "Engine speed"), "obd", false},
    {"fps", QT_TRANSLATE_NOOP("ApplicationProfiles", "FPS"), "development", false},
    {"memory", QT_TRANSLATE_NOOP("ApplicationProfiles", "Process memory"), "development", false},
    {"dev_zoom_level", QT_TRANSLATE_NOOP("ApplicationProfiles", "Zoom level"), "development", false},
    {"dev_camera_tilt", QT_TRANSLATE_NOOP("ApplicationProfiles", "Camera tilt"), "development", false},
    {"dev_camera_distance", QT_TRANSLATE_NOOP("ApplicationProfiles", "Camera height"), "development", false},
    {"dev_target_distance", QT_TRANSLATE_NOOP("ApplicationProfiles", "Target distance"), "development", false},
};

const auto sunPositionId = QStringLiteral("day_night_mode_sun_position");

bool validSolarEvent(const QString &event)
{
    return event.isEmpty() || event == QLatin1String("day_night_mode_sunrise")
        || event == QLatin1String("day_night_mode_sunset");
}

const Widget *findWidget(const QString &id)
{
    const auto found = std::find_if(std::begin(widgetsCatalog), std::end(widgetsCatalog),
        [&id](const Widget &widget) { return id == QLatin1String(widget.id); });
    return found == std::end(widgetsCatalog) ? nullptr : found;
}

bool supportsPlacement(const Widget *widget)
{
    return widget && (QLatin1String(widget->id) == QLatin1String("trueBearing")
                      || QLatin1String(widget->id) == QLatin1String("magnetic_bearing")
                      || QLatin1String(widget->id) == QLatin1String("relative_bearing")
                      || QLatin1String(widget->id) == QLatin1String("trip_recording_max_speed")
                      || QLatin1String(widget->id) == QLatin1String("trip_recording_avg_speed")
                      || QLatin1String(widget->id) == QLatin1String("trip_recording_moving_time")
                      || QLatin1String(widget->id) == QLatin1String("trip_recording_uphill")
                      || QLatin1String(widget->id) == QLatin1String("trip_recording_downhill")
                      || QLatin1String(widget->id) == QLatin1String("trip_recording_slope")
                      || QLatin1String(widget->panel) == QLatin1String("device")
                      || QLatin1String(widget->panel) == QLatin1String("development"));
}

bool validPlacement(const QString &panel)
{
    return panel == QLatin1String("left") || panel == QLatin1String("right")
        || panel == QLatin1String("top") || panel == QLatin1String("bottom");
}
}

ApplicationProfiles::ApplicationProfiles(QSettings &settings)
    : m_settings(settings),
      m_available(settings.value(QStringLiteral("profiles/available"),
          QStringList{QStringLiteral("car"), QStringLiteral("bicycle"), QStringLiteral("pedestrian"),
                      QStringLiteral("public_transport")}).toStringList()),
      m_custom(settings.value(QStringLiteral("profiles/custom")).toList()),
      m_rememberLast(settings.value(QStringLiteral("profiles/rememberLast"), false).toBool())
{
    // Revisit retained Android values when a later version learns additional
    // preference keys. Existing local choices always take precedence.
    QStringList ids;
    for (const auto &profile : builtIn)
        ids.append(QString::fromLatin1(profile.id));
    for (const auto &entry : m_custom)
        ids.append(entry.toMap().value(QStringLiteral("id")).toString());
    for (const auto &id : ids) {
        const auto key = QStringLiteral("profiles/androidPreferences/%1").arg(id);
        if (!settings.contains(key))
            continue;
        restoreProfilePreferences(settings, id, QJsonDocument::fromJson(settings.value(key).toByteArray()).object(), true);
    }
    m_startup = availableOrDefault(settings.value(QStringLiteral("profiles/default")).toString());
    m_active = m_rememberLast
        ? availableOrDefault(settings.value(QStringLiteral("profiles/lastUsed")).toString()) : m_startup;
}

QVariantList ApplicationProfiles::profiles() const
{
    QVariantList result;
    for (const auto &profile : builtIn) {
        const auto id = QString::fromLatin1(profile.id);
        QVariantMap row{
            {QStringLiteral("id"), id},
            {QStringLiteral("label"), tr(profile.label)},
            {QStringLiteral("parent"), QString::fromLatin1(profile.parent)},
            {QStringLiteral("available"), availableOrDefault(id) == id},
            {QStringLiteral("custom"), false}
        };
        const auto metadata = QJsonDocument::fromJson(
            m_settings.value(QStringLiteral("profiles/androidModeMetadata/%1").arg(id)).toByteArray()).object();
        setProfileAppearance(row, profile, metadata);
        result.append(row);
    }
    for (const auto &custom : m_custom) {
        auto profile = custom.toMap();
        if (!profile.value("pluginEnabled", true).toBool())
            continue;
        const auto id = profile.value("id").toString();
        const auto *parent = builtInProfile(profile.value("parent").toString());
        const auto metadata = QJsonDocument::fromJson(
            m_settings.value(QStringLiteral("profiles/androidModeMetadata/%1").arg(id)).toByteArray()).object();
        setProfileAppearance(profile, parent ? *parent : builtIn[0], metadata);
        profile.insert(QStringLiteral("available"), m_available.contains(id));
        profile.insert(QStringLiteral("custom"), true);
        const auto routing = profile.value(QStringLiteral("routingProfile")).toString();
        const auto prefsKey = QStringLiteral("profiles/androidPreferences/%1").arg(id);
        const auto modeKey = QStringLiteral("profiles/androidModeMetadata/%1").arg(id);
        const bool localRoute = !m_settings.contains(prefsKey) && !m_settings.contains(modeKey);
        const auto preferences = QJsonDocument::fromJson(m_settings.value(prefsKey).toByteArray()).object();
        const auto originalRouting = metadata.value(QStringLiteral("routingProfile")).toString().toLower();
        const auto derived = preferences.value(QStringLiteral("derived_profile"));
        const bool matchingImportedRoute = derived.isString() && derived.toString() == QLatin1String("default")
            && !originalRouting.isEmpty() && originalRouting == routing;
        // Android's bundled car router declares precisely these derived profiles.
        // This is a display identity, not a change to the effective offline router.
        const bool matchingDerivedRoute = metadata.value(QStringLiteral("routingProfile")).toString() == QLatin1String("car")
            && routing == QLatin1String("car") && derived.isString()
            && (derived.toString() == QLatin1String("truck")
                || derived.toString() == QLatin1String("motorcycle"));
        const bool supported = profile.value(QStringLiteral("pluginId")).toString().isEmpty()
            && (localRoute || matchingImportedRoute);
        const bool derivedSupported = profile.value(QStringLiteral("pluginId")).toString().isEmpty()
            && matchingDerivedRoute;
        profile.insert(QStringLiteral("subtitleRoutingProfile"),
                       derivedSupported ? derived.toString() : supported ? routing : QString());
        profile.insert(QStringLiteral("subtitleDerivedProfile"), derivedSupported);
        result.append(profile);
    }
    return result;
}

QVariantList ApplicationProfiles::profileIcons() const
{
    QVariantList result;
    for (const auto &profile : builtIn) {
        const auto icon = QString::fromLatin1(profile.icon);
        result.append(QVariantMap{{QStringLiteral("id"), icon},
                                  {QStringLiteral("label"), tr(profile.label)},
                                  {QStringLiteral("source"), QStringLiteral("qrc:/profile-icons/%1.svg").arg(icon)}});
    }
    return result;
}

QVariantMap ApplicationProfiles::customProfile(const QString &id) const
{
    for (const auto &custom : m_custom) {
        auto profile = custom.toMap();
        if (profile.value("id").toString() == id)
            return profile;
    }
    return {};
}

bool ApplicationProfiles::hasProfile(const QString &id) const
{
    const auto custom = customProfile(id);
    return builtInProfile(id) || (!custom.isEmpty() && custom.value("pluginEnabled", true).toBool());
}

bool ApplicationProfiles::validProfileName(const QString &name, const QString &exceptId) const
{
    if (name.isEmpty() || name.size() > ProfileArchive::MaxProfileNameLength)
        return false;
    const auto modes = profiles();
    return std::none_of(modes.cbegin(), modes.cend(), [&](const QVariant &entry) {
        const auto profile = entry.toMap();
        return profile.value("id").toString() != exceptId
            && profile.value("label").toString().compare(name, Qt::CaseInsensitive) == 0;
    });
}

QString ApplicationProfiles::routingProfile() const
{
    const auto custom = customProfile(m_active);
    const auto router = RouteProvider::pluginRouterId(custom.value("pluginId").toString(),
                                                       custom.value("pluginRoutingProfile").toString());
    if (!router.isEmpty())
        return router;
    return custom.isEmpty() ? m_active : custom.value("routingProfile").toString();
}

QString ApplicationProfiles::routingProfileFor(const QString &id) const
{
    const auto custom = customProfile(id);
    if (custom.isEmpty())
        return builtInProfile(id) ? id : QString();
    if (!custom.value("pluginEnabled", true).toBool())
        return {};
    if (!custom.value("pluginId").toString().isEmpty()) {
        const auto router = RouteProvider::pluginRouterId(custom.value("pluginId").toString(),
                                                          custom.value("pluginRoutingProfile").toString());
        return router;
    }
    return custom.value("routingProfile").toString();
}

QString ApplicationProfiles::availableOrDefault(const QString &id) const
{
    if (m_available.contains(id) && hasProfile(id))
        return id;
    return defaultId;
}

void ApplicationProfiles::setActive(const QString &id)
{
    if (id == m_active || availableOrDefault(id) != id)
        return;
    m_active = id;
    m_settings.setValue(QStringLiteral("profiles/lastUsed"), id);
    emit activeChanged();
    emit screenWakeChanged();
    emit widgetsChanged();
    emit quickActionsChanged();
    emit showFavoritesChanged();
    emit keyboardActionsChanged();
    emit unitsChanged();
    emit coordinateFormatsChanged();
    emit accessibilitySpeechRateChanged();
}

void ApplicationProfiles::setStartup(const QString &id)
{
    if (id == m_startup || availableOrDefault(id) != id)
        return;
    m_startup = id;
    m_settings.setValue(QStringLiteral("profiles/default"), id);
    emit startupChanged();
}

void ApplicationProfiles::setRememberLast(bool enabled)
{
    if (enabled == m_rememberLast)
        return;
    m_rememberLast = enabled;
    m_settings.setValue(QStringLiteral("profiles/rememberLast"), enabled);
    if (enabled)
        m_settings.setValue(QStringLiteral("profiles/lastUsed"), m_active);
    emit startupChanged();
}

bool ApplicationProfiles::setAvailable(const QString &id, bool enabled)
{
    if (id == defaultId || !hasProfile(id))
        return false;
    if (m_available.contains(id) == enabled)
        return true;
    if (enabled) {
        m_available.append(id);
    } else {
        m_available.removeAll(id);
        if (m_active == id)
            setActive(defaultId);
        if (m_startup == id)
            setStartup(defaultId);
        if (m_settings.value(QStringLiteral("profiles/lastUsed")).toString() == id)
            m_settings.setValue(QStringLiteral("profiles/lastUsed"), defaultId);
    }
    m_settings.setValue(QStringLiteral("profiles/available"), m_available);
    emit availabilityChanged();
    return true;
}

QString ApplicationProfiles::importProfiles(const QUrl &file)
{
    if (!file.isLocalFile() || (!file.fileName().endsWith(QStringLiteral(".osf"), Qt::CaseInsensitive)
                               && !file.fileName().endsWith(QStringLiteral(".osf.zip"), Qt::CaseInsensitive)))
        return tr("Choose a local .osf or .osf.zip profile backup.");
    const auto imported = ProfileArchive::read(file.toLocalFile());
    if (!imported)
        return tr("Could not read the profile backup.");
    if (imported->isEmpty())
        return tr("This backup contains no app profiles.");
    addProfiles(*imported);
    return {};
}

QString ApplicationProfiles::importProfilesSkippingConflicts(const QUrl &file)
{
    if (!file.isLocalFile() || (!file.fileName().endsWith(QStringLiteral(".osf"), Qt::CaseInsensitive)
                               && !file.fileName().endsWith(QStringLiteral(".osf.zip"), Qt::CaseInsensitive)))
        return tr("Choose a local .osf or .osf.zip profile backup.");
    const auto imported = ProfileArchive::read(file.toLocalFile());
    if (!imported)
        return tr("Could not read the profile backup.");
    if (imported->isEmpty())
        return tr("This backup contains no app profiles.");
    addProfiles(*imported, {}, true);
    return {};
}

void ApplicationProfiles::setPluginProfiles(const QString &owner, const QList<ProfileArchive::Profile> &profiles)
{
    QList<ProfileArchive::Profile> newProfiles = profiles;
    for (auto &entry : m_custom) {
        auto profile = entry.toMap();
        if (profile.value("pluginId").toString() != owner)
            continue;
        const auto key = profile.value("pluginProfileId").toString();
        const auto existing = std::find_if(newProfiles.begin(), newProfiles.end(), [&key](const auto &item) {
            return item.id == key;
        });
        const auto enabled = existing != newProfiles.end();
        if (enabled) {
            profile.insert("pluginRoutingProfile", existing->routingProfile);
            newProfiles.erase(existing);
        }
        if (profile.value("pluginEnabled", true).toBool() == enabled) {
            entry = profile;
            continue;
        }
        const auto id = profile.value("id").toString();
        if (!enabled)
            profile.insert("pluginWasAvailable", m_available.contains(id));
        if (enabled && profile.value("pluginWasAvailable", true).toBool())
            m_available.append(id);
        if (!enabled) {
            m_available.removeAll(id);
            if (m_active == id)
                setActive(defaultId);
            if (m_startup == id)
                setStartup(defaultId);
            if (m_settings.value(QStringLiteral("profiles/lastUsed")).toString() == id)
                m_settings.setValue(QStringLiteral("profiles/lastUsed"), defaultId);
        }
        profile.insert("pluginEnabled", enabled);
        entry = profile;
    }
    addProfiles(newProfiles, owner);
}

void ApplicationProfiles::addProfiles(const QList<ProfileArchive::Profile> &profiles, const QString &owner, bool skipConflicts)
{
    QSet<QString> ids, names;
    for (const auto &profile : this->profiles() + m_custom) {
        const auto item = profile.toMap();
        ids.insert(item.value("id").toString());
        names.insert(item.value("label").toString().toCaseFolded());
    }
    for (const auto &profile : profiles) {
        const auto *builtIn = builtInProfile(profile.id);
        auto parent = builtIn ? profile.id : profile.parent;
        if (!builtInProfile(parent)) {
            const auto importedParent = customProfile(parent);
            if (!importedParent.isEmpty()) {
                parent = importedParent.value("parent").toString();
            } else {
                const auto separator = parent.indexOf(u'_');
                if (separator > 0)
                    parent.truncate(separator);
                if (!builtInProfile(parent))
                    parent = QStringLiteral("car");
            }
        }
        auto routing = profile.routingProfile.toLower();
        if (routing == QLatin1String("horsebackriding"))
            routing = QStringLiteral("horse");
        if (!builtInProfile(routing) || (builtIn && routing == QLatin1String(builtIn->parent)))
            routing = parent;
        const auto name = !profile.name.isEmpty() ? profile.name : builtIn ? tr(builtIn->label) : profile.id;
        auto newId = profile.id;
        auto newName = name;
        if (skipConflicts && (ids.contains(newId) || names.contains(newName.toCaseFolded())
                              || hasProfileSettings(m_settings, newId)))
            continue;
        for (int suffix = 1; ids.contains(newId) || names.contains(newName.toCaseFolded())
                                  || hasProfileSettings(m_settings, newId); ++suffix) {
            const auto ending = u'_' + QString::number(suffix);
            newId = profile.id.left(ProfileArchive::MaxProfileIdLength - ending.size()) + ending;
            newName = name.left(ProfileArchive::MaxProfileNameLength - ending.size()) + ending;
        }
        ids.insert(newId);
        names.insert(newName.toCaseFolded());
        restoreProfilePreferences(m_settings, newId, profile.preferences);
        m_settings.setValue(QStringLiteral("profiles/androidPreferences/%1").arg(newId),
                            QJsonDocument(profile.preferences).toJson(QJsonDocument::Compact));
        m_settings.setValue(QStringLiteral("profiles/androidModeMetadata/%1").arg(newId),
                            QJsonDocument(profile.modeMetadata).toJson(QJsonDocument::Compact));
        m_settings.setValue(QStringLiteral("profiles/androidItemMetadata/%1").arg(newId),
                            QJsonDocument(profile.itemMetadata).toJson(QJsonDocument::Compact));
        QVariantMap metadata{{"id", newId}, {"label", newName}, {"parent", parent}, {"routingProfile", routing}};
        if (!owner.isEmpty()) {
            metadata.insert("pluginId", owner);
            metadata.insert("pluginProfileId", profile.id);
            metadata.insert("pluginRoutingProfile", profile.routingProfile);
        }
        m_custom.append(metadata);
        m_available.append(newId);
    }
    m_settings.setValue(QStringLiteral("profiles/custom"), m_custom);
    m_settings.setValue(QStringLiteral("profiles/available"), m_available);
    emit availabilityChanged();
}

QString ApplicationProfiles::exportProfile(const QUrl &file) const
{
    if (!file.isLocalFile() || !file.fileName().endsWith(QStringLiteral(".osf"), Qt::CaseInsensitive))
        return tr("Choose a local .osf backup file.");
    if (!ProfileArchive::write(file.toLocalFile(), activeProfileForBackup()))
        return tr("Could not save the app profile.");
    return {};
}

ProfileArchive::Profile ApplicationProfiles::activeProfileForBackup() const
{
    const auto *builtIn = builtInProfile(m_active);
    const auto custom = customProfile(m_active);
    const auto name = builtIn ? QString() : custom.value("label").toString();
    const auto parent = builtIn ? QString::fromLatin1(builtIn->parent) : custom.value("parent").toString();
    const auto modeMetadata = QJsonDocument::fromJson(
        m_settings.value(QStringLiteral("profiles/androidModeMetadata/%1").arg(m_active)).toByteArray()).object();
    const auto itemMetadata = QJsonDocument::fromJson(
        m_settings.value(QStringLiteral("profiles/androidItemMetadata/%1").arg(m_active)).toByteArray()).object();
    const auto routing = custom.value("pluginRoutingProfile", routingProfile()).toString();
    return {m_active, name, parent, routing, profilePreferences(m_settings, m_active),
            modeMetadata, itemMetadata};
}

QString ApplicationProfiles::createProfile(const QString &sourceId, const QString &name)
{
    const auto label = name.trimmed();
    if (!hasProfile(sourceId) || !validProfileName(label))
        return {};

    const auto source = customProfile(sourceId);
    const auto parent = source.isEmpty() ? sourceId : source.value("parent").toString();
    const auto routing = source.isEmpty() ? sourceId : source.value("routingProfile").toString();
    QString id;
    for (int suffix = 1; id.isEmpty(); ++suffix) {
        const auto candidate = parent + u'_' + QString::number(suffix);
        if (!builtInProfile(candidate) && customProfile(candidate).isEmpty()
            && !hasProfileSettings(m_settings, candidate))
            id = candidate;
    }
    copyProfileSettings(m_settings, sourceId, id);
    m_custom.append(QVariantMap{{"id", id}, {"label", label}, {"parent", parent}, {"routingProfile", routing}});
    m_available.append(id);
    m_settings.setValue(QStringLiteral("profiles/custom"), m_custom);
    m_settings.setValue(QStringLiteral("profiles/available"), m_available);
    emit availabilityChanged();
    return id;
}

bool ApplicationProfiles::renameProfile(const QString &id, const QString &name)
{
    const auto label = name.trimmed();
    if (!validProfileName(label, id))
        return false;
    for (auto &entry : m_custom) {
        auto profile = entry.toMap();
        if (profile.value("id").toString() != id)
            continue;
        if (profile.value("label").toString() != label) {
            profile.insert("label", label);
            entry = profile;
            m_settings.setValue(QStringLiteral("profiles/custom"), m_custom);
            emit availabilityChanged();
        }
        return true;
    }
    return false;
}

bool ApplicationProfiles::updateProfileAppearance(const QString &id, const QString &icon, const QColor &color)
{
    if (!isProfileIcon(icon) || !color.isValid())
        return false;
    const auto rows = profiles();
    const auto current = std::find_if(rows.cbegin(), rows.cend(),
        [&id](const QVariant &entry) { return entry.toMap().value(QStringLiteral("id")).toString() == id; });
    if (current == rows.cend())
        return false;

    const auto key = QStringLiteral("profiles/androidModeMetadata/%1").arg(id);
    auto metadata = QJsonDocument::fromJson(m_settings.value(key).toByteArray()).object();
    const auto previous = metadata;
    const auto row = current->toMap();
    if (row.value(QStringLiteral("iconId")).toString() != icon)
        metadata.insert(QStringLiteral("iconName"), icon);
    if (row.value(QStringLiteral("color")).value<QColor>() != color)
        metadata.insert(QStringLiteral("customIconColor"), static_cast<qint32>(color.rgba()));
    if (metadata != previous) {
        m_settings.setValue(key, QJsonDocument(metadata).toJson(QJsonDocument::Compact));
        emit availabilityChanged();
    }
    return true;
}

bool ApplicationProfiles::removeProfile(const QString &id)
{
    const auto found = std::find_if(m_custom.begin(), m_custom.end(), [&id](const QVariant &entry) {
        return entry.toMap().value("id").toString() == id;
    });
    if (found == m_custom.end() || !found->toMap().value("pluginId").toString().isEmpty())
        return false;
    m_custom.erase(found);
    m_available.removeAll(id);
    if (m_active == id)
        setActive(defaultId);
    if (m_startup == id)
        setStartup(defaultId);
    if (m_settings.value(QStringLiteral("profiles/lastUsed")).toString() == id)
        m_settings.setValue(QStringLiteral("profiles/lastUsed"), defaultId);
    for (const char *pattern : profileSettingsPaths)
        m_settings.remove(QString::fromLatin1(pattern).arg(id));
    m_settings.setValue(QStringLiteral("profiles/custom"), m_custom);
    m_settings.setValue(QStringLiteral("profiles/available"), m_available);
    emit availabilityChanged();
    return true;
}

bool ApplicationProfiles::quickActionsEnabled() const
{
    return m_settings.value(QStringLiteral("quickActions/") + m_active + QStringLiteral("/enabled"), false).toBool();
}

bool ApplicationProfiles::showFavorites() const
{
    return m_settings.value(QStringLiteral("map/appearance/") + m_active + QStringLiteral("/showFavorites"), true).toBool();
}

void ApplicationProfiles::setShowFavorites(bool show)
{
    if (show == showFavorites())
        return;
    m_settings.setValue(QStringLiteral("map/appearance/") + m_active + QStringLiteral("/showFavorites"), show);
    emit showFavoritesChanged();
}

namespace {
const QStringList keyboardSupportedActions{QString(), QStringLiteral("scrollUp"), QStringLiteral("scrollDown"),
    QStringLiteral("scrollLeft"), QStringLiteral("scrollRight"), QStringLiteral("zoomIn"),
    QStringLiteral("zoomOut"), QStringLiteral("myLocation"), QStringLiteral("orientation"),
    QStringLiteral("navigation"), QStringLiteral("search"), QStringLiteral("navigationStartStop"),
    QStringLiteral("navigationPauseResume")};
}

QString ApplicationProfiles::inputDeviceProfile() const
{
    const auto value = m_settings.value(QStringLiteral("keyboard/") + m_active + QStringLiteral("/device"),
                                        QStringLiteral("keyboard")).toString();
    return QStringList{QStringLiteral("keyboard"), QStringLiteral("parrot"), QStringLiteral("wunderlinq")}.contains(value)
        ? value : QStringLiteral("keyboard");
}

bool ApplicationProfiles::setInputDeviceProfile(const QString &profile)
{
    if (!QStringList{QStringLiteral("keyboard"), QStringLiteral("parrot"), QStringLiteral("wunderlinq")}.contains(profile))
        return false;
    if (profile != inputDeviceProfile()) {
        m_settings.setValue(QStringLiteral("keyboard/") + m_active + QStringLiteral("/device"), profile);
        emit keyboardActionsChanged();
    }
    return true;
}

QVariantMap ApplicationProfiles::keyboardActions() const
{
    QVariantMap defaults{{QStringLiteral("Up"), QStringLiteral("scrollUp")},
                               {QStringLiteral("Down"), QStringLiteral("scrollDown")},
                               {QStringLiteral("Left"), QStringLiteral("scrollLeft")},
                               {QStringLiteral("Right"), QStringLiteral("scrollRight")},
                               {QStringLiteral("Plus"), QStringLiteral("zoomIn")},
                               {QStringLiteral("Equals"), QStringLiteral("zoomIn")},
                               {QStringLiteral("Minus"), QStringLiteral("zoomOut")},
                               {QStringLiteral("C"), QStringLiteral("myLocation")},
                               {QStringLiteral("D"), QStringLiteral("orientation")},
                               {QStringLiteral("N"), QStringLiteral("navigation")},
                               {QStringLiteral("S"), QStringLiteral("search")}};
    const auto device = inputDeviceProfile();
    if (device != QStringLiteral("keyboard")) {
        for (auto it = defaults.begin(); it != defaults.end(); ++it)
            it.value() = QString();
        if (device == QStringLiteral("parrot")) {
            defaults[QStringLiteral("Left")] = QStringLiteral("zoomOut");
            defaults[QStringLiteral("Right")] = QStringLiteral("zoomIn");
        } else {
            defaults[QStringLiteral("Up")] = QStringLiteral("zoomIn");
            defaults[QStringLiteral("Down")] = QStringLiteral("zoomOut");
        }
    }
    const auto suffix = device == QStringLiteral("keyboard") ? QStringLiteral("/actions")
        : QStringLiteral("/devices/") + device + QStringLiteral("/actions");
    const auto saved = m_settings.value(QStringLiteral("keyboard/") + m_active + suffix).toMap();
    auto result = defaults;
    for (auto it = saved.cbegin(); it != saved.cend(); ++it)
        if (defaults.contains(it.key()) && it.value().metaType().id() == QMetaType::QString
            && keyboardSupportedActions.contains(it.value().toString()))
            result[it.key()] = it.value();
    return result;
}

bool ApplicationProfiles::setKeyboardAction(const QString &key, const QString &action)
{
    auto actions = keyboardActions();
    if (!actions.contains(key) || !keyboardSupportedActions.contains(action))
        return false;
    if (actions.value(key).toString() == action)
        return true;
    actions[key] = action;
    const auto device = inputDeviceProfile();
    const auto suffix = device == QStringLiteral("keyboard") ? QStringLiteral("/actions")
        : QStringLiteral("/devices/") + device + QStringLiteral("/actions");
    m_settings.setValue(QStringLiteral("keyboard/") + m_active + suffix, actions);
    emit keyboardActionsChanged();
    return true;
}

void ApplicationProfiles::setQuickActionsEnabled(bool enabled)
{
    if (enabled == quickActionsEnabled())
        return;
    m_settings.setValue(QStringLiteral("quickActions/") + m_active + QStringLiteral("/enabled"), enabled);
    emit quickActionsChanged();
}

QStringList ApplicationProfiles::quickActions() const
{
    const QStringList supported{QStringLiteral("orientation"), QStringLiteral("tilt"),
                                QStringLiteral("search"), QStringLiteral("configureMap"),
                                QStringLiteral("zoomIn"), QStringLiteral("zoomOut"),
                                QStringLiteral("myLocation"), QStringLiteral("navigationStartStop"),
                                QStringLiteral("navigationPauseResume"), QStringLiteral("navDirectionsFrom"),
                                QStringLiteral("navReplaceDestination"), QStringLiteral("navAddDestination"),
                                QStringLiteral("navAddFirstIntermediate"), QStringLiteral("favorites.showhide"),
                                 QStringLiteral("gpx.showhide"), QStringLiteral("nav.voice"),
                                   QStringLiteral("add.favorite"), QStringLiteral("add.marker"), QStringLiteral("gpx.add"),
                                   QStringLiteral("tracks.showhide"),
                                  QStringLiteral("mapstyle.change"), QStringLiteral("mapsource.change"),
                                  QStringLiteral("mapoverlay.showhide"), QStringLiteral("mapunderlay.showhide"),
                                  QStringLiteral("daynight.switch"), QStringLiteral("map.scroll.up"),
                                  QStringLiteral("map.scroll.down"), QStringLiteral("map.scroll.left"), QStringLiteral("map.scroll.right"),
                                  QStringLiteral("mapoverlay.change"), QStringLiteral("mapunderlay.change"),
                                  QStringLiteral("nav.startstop"), QStringLiteral("nav.resumepause"),
                                  QStringLiteral("nav.directions"), QStringLiteral("nav.destination.replace"),
                                  QStringLiteral("nav.destination.add"), QStringLiteral("nav.intermediate.add"),
                                  QStringLiteral("change.profile.next"), QStringLiteral("change.profile.previous"),
                                  QStringLiteral("nav.autozoom"), QStringLiteral("nav.destination.remove"),
                                  QStringLiteral("location.simulation"), QStringLiteral("navigation.view.showhide")};
    QStringList result;
    const auto saved = m_settings.value(QStringLiteral("quickActions/") + m_active + QStringLiteral("/list")).toStringList();
    for (const auto &savedId : saved) {
        const auto id = savedId == QLatin1String("change.map.orientation") ? QStringLiteral("orientation")
            : savedId == QLatin1String("map.zoom.in") ? QStringLiteral("zoomIn")
            : savedId == QLatin1String("map.zoom.out") ? QStringLiteral("zoomOut") : savedId;
        if (supported.contains(id) && !result.contains(id))
            result.append(id);
    }
    return result;
}

bool ApplicationProfiles::addQuickAction(const QString &id)
{
    const QStringList supported{QStringLiteral("orientation"), QStringLiteral("tilt"),
                                QStringLiteral("search"), QStringLiteral("configureMap"),
                                QStringLiteral("zoomIn"), QStringLiteral("zoomOut"),
                                QStringLiteral("myLocation"), QStringLiteral("navigationStartStop"),
                                QStringLiteral("navigationPauseResume"), QStringLiteral("navDirectionsFrom"),
                                QStringLiteral("navReplaceDestination"), QStringLiteral("navAddDestination"),
                                QStringLiteral("navAddFirstIntermediate"), QStringLiteral("favorites.showhide"),
                                 QStringLiteral("gpx.showhide"), QStringLiteral("nav.voice"),
                                   QStringLiteral("add.favorite"), QStringLiteral("add.marker"), QStringLiteral("gpx.add"),
                                   QStringLiteral("tracks.showhide"),
                                  QStringLiteral("mapstyle.change"), QStringLiteral("mapsource.change"),
                                  QStringLiteral("mapoverlay.showhide"), QStringLiteral("mapunderlay.showhide"),
                                  QStringLiteral("daynight.switch"), QStringLiteral("map.scroll.up"),
                                  QStringLiteral("map.scroll.down"), QStringLiteral("map.scroll.left"), QStringLiteral("map.scroll.right"),
                                  QStringLiteral("mapoverlay.change"), QStringLiteral("mapunderlay.change"),
                                  QStringLiteral("nav.startstop"), QStringLiteral("nav.resumepause"),
                                  QStringLiteral("nav.directions"), QStringLiteral("nav.destination.replace"),
                                  QStringLiteral("nav.destination.add"), QStringLiteral("nav.intermediate.add"),
                                  QStringLiteral("change.profile.next"), QStringLiteral("change.profile.previous"),
                                  QStringLiteral("nav.autozoom"), QStringLiteral("nav.destination.remove"),
                                  QStringLiteral("location.simulation"), QStringLiteral("navigation.view.showhide")};
    auto actions = quickActions();
    if (!supported.contains(id) || actions.contains(id))
        return false;
    actions.append(id);
    m_settings.setValue(QStringLiteral("quickActions/") + m_active + QStringLiteral("/list"), actions);
    emit quickActionsChanged();
    return true;
}

bool ApplicationProfiles::removeQuickAction(const QString &id)
{
    auto actions = quickActions();
    if (!actions.removeOne(id))
        return false;
    m_settings.setValue(QStringLiteral("quickActions/") + m_active + QStringLiteral("/list"), actions);
    emit quickActionsChanged();
    return true;
}

QStringList ApplicationProfiles::mapQuickActionChoices(const QString &id) const
{
    if (id != QLatin1String("orientation") && id != QLatin1String("mapstyle.change")
        && id != QLatin1String("mapsource.change") && id != QLatin1String("mapoverlay.change")
        && id != QLatin1String("mapunderlay.change") && id != QLatin1String("tracks.showhide"))
        return {};
    return m_settings.value(QStringLiteral("quickActions/%1/options/%2").arg(m_active, id)).toStringList();
}

void ApplicationProfiles::setMapQuickActionChoices(const QString &id, const QStringList &choices)
{
    if (id != QLatin1String("orientation") && id != QLatin1String("mapstyle.change")
        && id != QLatin1String("mapsource.change") && id != QLatin1String("mapoverlay.change")
        && id != QLatin1String("mapunderlay.change") && id != QLatin1String("tracks.showhide"))
        return;
    auto unique = choices;
    unique.removeDuplicates();
    m_settings.setValue(QStringLiteral("quickActions/%1/options/%2").arg(m_active, id), unique);
    emit quickActionsChanged();
}

QVariantMap ApplicationProfiles::savedQuickActionOptions(const QString &id) const
{
    if (id != QLatin1String("add.favorite") && id != QLatin1String("add.marker")
        && id != QLatin1String("gpx.add") && id != QLatin1String("tracks.showhide"))
        return {};
    return m_settings.value(QStringLiteral("quickActions/%1/savedOptions/%2").arg(m_active, id)).toMap();
}

void ApplicationProfiles::setSavedQuickActionOptions(const QString &id, const QVariantMap &options)
{
    if (id != QLatin1String("add.favorite") && id != QLatin1String("add.marker")
        && id != QLatin1String("gpx.add") && id != QLatin1String("tracks.showhide"))
        return;
    m_settings.setValue(QStringLiteral("quickActions/%1/savedOptions/%2").arg(m_active, id), options);
    emit quickActionsChanged();
}

void ApplicationProfiles::relocateQuickActionTracks(const QMap<QString, QString> &paths)
{
    m_settings.beginGroup(QStringLiteral("quickActions"));
    const auto profiles = m_settings.childGroups();
    m_settings.endGroup();
    bool changed = false;
    for (const auto &profile : profiles) {
        const auto key = QStringLiteral("quickActions/%1/options/tracks.showhide").arg(profile);
        auto choices = m_settings.value(key).toStringList();
        bool updated = false;
        for (auto &choice : choices) {
            if (paths.contains(choice)) {
                choice = paths.value(choice);
                updated = true;
            }
        }
        if (updated) {
            choices.removeDuplicates();
            m_settings.setValue(key, choices);
            changed = true;
        }
        const auto gpxKey = QStringLiteral("quickActions/%1/savedOptions/gpx.add").arg(profile);
        auto options = m_settings.value(gpxKey).toMap();
        const auto file = options.value(QStringLiteral("track")).toString();
        if (paths.contains(file)) {
            options.insert(QStringLiteral("track"), paths.value(file));
            m_settings.setValue(gpxKey, options);
            changed = true;
        }
    }
    if (changed)
        emit quickActionsChanged();
}

static bool isNavigationPointAction(const QString &id)
{
    return id == QLatin1String("nav.directions") || id == QLatin1String("nav.destination.replace")
        || id == QLatin1String("nav.destination.add") || id == QLatin1String("nav.intermediate.add")
        || id == QLatin1String("navDirectionsFrom") || id == QLatin1String("navReplaceDestination")
        || id == QLatin1String("navAddDestination") || id == QLatin1String("navAddFirstIntermediate");
}

bool ApplicationProfiles::navigationQuickActionManual(const QString &id) const
{
    return isNavigationPointAction(id)
        && m_settings.value(QStringLiteral("quickActions/%1/navigationManual/%2").arg(m_active, id), true).toBool();
}

void ApplicationProfiles::setNavigationQuickActionManual(const QString &id, bool manual)
{
    if (!isNavigationPointAction(id) || navigationQuickActionManual(id) == manual)
        return;
    m_settings.setValue(QStringLiteral("quickActions/%1/navigationManual/%2").arg(m_active, id), manual);
    emit quickActionsChanged();
}

bool ApplicationProfiles::navigationQuickActionConfirmStop() const
{
    return m_settings.value(QStringLiteral("quickActions/%1/confirmNavigationStop").arg(m_active), false).toBool();
}

void ApplicationProfiles::setNavigationQuickActionConfirmStop(bool confirm)
{
    if (navigationQuickActionConfirmStop() == confirm)
        return;
    m_settings.setValue(QStringLiteral("quickActions/%1/confirmNavigationStop").arg(m_active), confirm);
    emit quickActionsChanged();
}

QVariantMap ApplicationProfiles::gpxSimulationQuickAction() const
{
    const auto key = QStringLiteral("quickActions/%1/gpxSimulation").arg(m_active);
    const auto saved = m_settings.value(key).toMap();
    return {{QStringLiteral("selected"), saved.value(QStringLiteral("selected"), false)},
            {QStringLiteral("file"), saved.value(QStringLiteral("file"), QString())},
            {QStringLiteral("current"), saved.value(QStringLiteral("current"), false)},
            {QStringLiteral("speedup"), saved.value(QStringLiteral("speedup"), 1.0)},
            {QStringLiteral("cutoff"), saved.value(QStringLiteral("cutoff"), 0)}};
}

void ApplicationProfiles::setGpxSimulationQuickAction(const QVariantMap &options)
{
    const double speedup = options.value(QStringLiteral("speedup"), 1.0).toDouble();
    const int cutoff = options.value(QStringLiteral("cutoff"), 0).toInt();
    if (!std::isfinite(speedup) || speedup < 1 || speedup > 8 || cutoff < 0)
        return;
    m_settings.setValue(QStringLiteral("quickActions/%1/gpxSimulation").arg(m_active),
                        QVariantMap{{QStringLiteral("selected"), options.value(QStringLiteral("selected"), false).toBool()},
                                    {QStringLiteral("file"), options.value(QStringLiteral("file")).toString()},
                                    {QStringLiteral("current"), options.value(QStringLiteral("current"), false).toBool()},
                                    {QStringLiteral("speedup"), speedup},
                                    {QStringLiteral("cutoff"), cutoff}});
    emit quickActionsChanged();
}

bool ApplicationProfiles::mapQuickActionShowsDialog(const QString &id) const
{
    if (id != QLatin1String("mapstyle.change") && id != QLatin1String("mapsource.change")
        && id != QLatin1String("mapoverlay.change") && id != QLatin1String("mapunderlay.change"))
        return false;
    return m_settings.value(QStringLiteral("quickActions/%1/dialog/%2").arg(m_active, id), false).toBool();
}

void ApplicationProfiles::setMapQuickActionShowsDialog(const QString &id, bool show)
{
    if (id != QLatin1String("mapstyle.change") && id != QLatin1String("mapsource.change")
        && id != QLatin1String("mapoverlay.change") && id != QLatin1String("mapunderlay.change"))
        return;
    m_settings.setValue(QStringLiteral("quickActions/%1/dialog/%2").arg(m_active, id), show);
    emit quickActionsChanged();
}

bool ApplicationProfiles::moveQuickAction(const QString &id, int offset)
{
    auto actions = quickActions();
    const int from = actions.indexOf(id);
    if (from < 0 || (offset != -1 && offset != 1))
        return false;
    return moveQuickActionTo(id, from + offset);
}

bool ApplicationProfiles::moveQuickActionTo(const QString &id, int index)
{
    auto actions = quickActions();
    const int from = actions.indexOf(id);
    if (from < 0 || index < 0 || index >= actions.size() || from == index)
        return false;
    actions.move(from, index);
    m_settings.setValue(QStringLiteral("quickActions/") + m_active + QStringLiteral("/list"), actions);
    emit quickActionsChanged();
    return true;
}

QString ApplicationProfiles::widgetKey(const QString &setting) const
{
    return QStringLiteral("widgets/%1/%2").arg(m_active, setting);
}

QStringList ApplicationProfiles::widgetOrder() const
{
    QStringList order;
    const auto saved = m_settings.value(widgetKey(QStringLiteral("order"))).toStringList();
    for (const auto &id : saved) {
        if (findWidget(id) && !order.contains(id))
            order.append(id);
    }
    for (const auto &widget : widgetsCatalog) {
        const auto id = QString::fromLatin1(widget.id);
        if (!order.contains(id))
            order.append(id);
    }
    return order;
}

QVariantList ApplicationProfiles::widgets() const
{
    QVariantList result;
    const auto hidden = m_settings.value(widgetKey(QStringLiteral("hidden"))).toStringList();
    const auto enabled = m_settings.value(widgetKey(QStringLiteral("enabled"))).toStringList();
    for (const auto &id : widgetOrder()) {
        const auto *widget = findWidget(id);
        QVariantMap entry{
            {QStringLiteral("id"), id},
            {QStringLiteral("label"), tr(widget->label)},
            {QStringLiteral("panel"), QString::fromLatin1(widget->panel)},
            {QStringLiteral("enabled"), widget->enabledByDefault ? !hidden.contains(id) : enabled.contains(id)}
        };
        if (supportsPlacement(widget)) {
            const auto placement = m_settings.value(widgetKey(QStringLiteral("placement/") + id)).toString();
            entry.insert(QStringLiteral("placement"), validPlacement(placement) ? placement : QStringLiteral("right"));
        }
        if (entry.value(QStringLiteral("panel")) == QLatin1String("coordinates"))
            entry.insert(QStringLiteral("format"), m_settings.value(widgetKey(QStringLiteral("format/") + id)).toString());
        if (id == QLatin1String("average_speed")) {
            entry.insert(QStringLiteral("interval"), m_settings.value(widgetKey(QStringLiteral("averageSpeed/interval")), 1800).toInt());
            entry.insert(QStringLiteral("skipStops"), m_settings.value(widgetKey(QStringLiteral("averageSpeed/skipStops")), true).toBool());
        }
        if (id == QLatin1String("memory")) {
            const auto mode = m_settings.value(widgetKey(QStringLiteral("memoryMode")), 0).toInt();
            entry.insert(QStringLiteral("memoryMode"), qBound(0, mode, 2));
        }
        if (id == QLatin1String("dev_zoom_level"))
            entry.insert(QStringLiteral("mapScale"), m_settings.value(widgetKey(QStringLiteral("zoomMapScale")), false).toBool());
        if (id == QLatin1String("trip_recording_slope"))
            entry.insert(QStringLiteral("downhill"), m_settings.value(widgetKey(QStringLiteral("recordingSlopeDownhill")), false).toBool());
        if (id == QLatin1String("trip_recording_moving_time"))
            entry.insert(QStringLiteral("movingTimeMode"), qBound(0, m_settings.value(widgetKey(QStringLiteral("recordingMovingTimeMode")), 0).toInt(), 2));
        if (id == QLatin1String("trip_recording_max_speed") || id == QLatin1String("trip_recording_avg_speed"))
            entry.insert(QStringLiteral("speedMode"), qBound(0, m_settings.value(widgetKey(QStringLiteral("recordingSpeedMode/") + id), 0).toInt(), 2));
        if (QLatin1String(widget->panel) == QLatin1String("solar")) {
            entry.insert(QStringLiteral("timeLeft"),
                m_settings.value(widgetKey(QStringLiteral("solar/timeLeft/") + id), true).toBool());
            if (id == sunPositionId) {
                const auto event = m_settings.value(widgetKey(QStringLiteral("solar/event"))).toString();
                entry.insert(QStringLiteral("solarEvent"), validSolarEvent(event) ? event : QString());
            }
        }
        if (QLatin1String(widget->panel) == QLatin1String("markers")) {
            entry.insert(QStringLiteral("markerMode"), m_settings.value(widgetKey(QStringLiteral("markers/") + id + QStringLiteral("/mode")), QStringLiteral("distance")).toString());
            entry.insert(QStringLiteral("markerClick"), m_settings.value(widgetKey(QStringLiteral("markers/") + id + QStringLiteral("/click")), QStringLiteral("switch")).toString());
        }
        result.append(entry);
    }
    return result;
}

QVariantList ApplicationProfiles::widgetsForLayout(const QString &layout) const
{
    auto result = widgets();
    if (layout != QLatin1String("portrait") && layout != QLatin1String("landscape"))
        return result;
    const auto saved = m_settings.value(widgetKey(QStringLiteral("panelOrder/") + layout)).toStringList();
    if (saved.isEmpty())
        return result;
    // Replace only movable entries, preserving the positions of other widget categories.
    // Existing layouts predate placement for this recording widget: keep its old
    // catalog/order slot until that layout has explicitly saved it as movable.
    const auto participates = [&saved](const QVariantMap &entry) {
        const auto id = entry.value(QStringLiteral("id")).toString();
        const auto recordingMovable = id == QLatin1String("trip_recording_max_speed")
            || id == QLatin1String("trip_recording_avg_speed")
            || id == QLatin1String("trip_recording_moving_time")
            || id == QLatin1String("trip_recording_uphill")
            || id == QLatin1String("trip_recording_downhill")
            || id == QLatin1String("trip_recording_slope");
        return entry.contains(QStringLiteral("placement")) && (!recordingMovable || saved.contains(id));
    };
    QVariantList movable;
    for (const auto &id : saved) {
        for (const auto &entry : std::as_const(result)) {
            const auto map = entry.toMap();
            if (map.value(QStringLiteral("id")).toString() == id
                && participates(map) && !movable.contains(entry))
                movable.append(entry);
        }
    }
    for (const auto &entry : std::as_const(result))
        if (participates(entry.toMap()) && !movable.contains(entry))
            movable.append(entry);
    int index = 0;
    for (auto &entry : result)
        if (participates(entry.toMap()))
            entry = movable.at(index++);
    return result;
}

bool ApplicationProfiles::moveWidgetInPanel(const QString &id, int offset, const QString &layout)
{
    if (!supportsPlacement(findWidget(id)) || (offset != -1 && offset != 1)
        || (layout != QLatin1String("portrait") && layout != QLatin1String("landscape")))
        return false;
    const auto entries = widgetsForLayout(layout);
    QStringList order;
    QString panel;
    for (const auto &entry : entries) {
        const auto map = entry.toMap();
        if (map.contains(QStringLiteral("placement"))) {
            order.append(map.value(QStringLiteral("id")).toString());
            if (order.last() == id)
                panel = map.value(QStringLiteral("placement")).toString();
        }
    }
    const int from = order.indexOf(id);
    for (int to = from + offset; to >= 0 && to < order.size(); to += offset) {
        const auto other = order.at(to);
        const auto key = widgetKey(QStringLiteral("placement/") + other);
        const auto stored = m_settings.value(key).toString();
        const auto placement = validPlacement(stored) ? stored : QStringLiteral("right");
        if (placement == panel) {
            order.swapItemsAt(from, to);
            const auto orderKey = widgetKey(QStringLiteral("panelOrder/") + layout);
            const auto saved = m_settings.value(orderKey).toStringList();
            for (const auto &unknown : saved)
                if (!findWidget(unknown))
                    order.append(unknown);
            m_settings.setValue(orderKey, order);
            emit widgetsChanged();
            return true;
        }
    }
    return false;
}

bool ApplicationProfiles::setWidgetVisible(const QString &id, bool visible)
{
    const auto *widget = findWidget(id);
    if (!widget)
        return false;
    const auto key = widgetKey(widget->enabledByDefault ? QStringLiteral("hidden") : QStringLiteral("enabled"));
    auto overrides = m_settings.value(key).toStringList();
    const bool overridden = visible != widget->enabledByDefault;
    if (overridden == overrides.contains(id))
        return true;
    if (overridden)
        overrides.append(id);
    else
        overrides.removeAll(id);
    m_settings.setValue(key, overrides);
    emit widgetsChanged();
    return true;
}

bool ApplicationProfiles::setWidgetCoordinateFormat(const QString &id, const QString &format)
{
    const auto *widget = findWidget(id);
    if (!widget || QLatin1String(widget->panel) != QLatin1String("coordinates"))
        return false;
    const auto key = widgetKey(QStringLiteral("format/") + id);
    if (m_settings.value(key).toString() == format)
        return true;
    if (!format.isEmpty() && !coordinateFormatIds().contains(format))
        return false;
    if (format.isEmpty())
        m_settings.remove(key);
    else
        m_settings.setValue(key, format);
    emit widgetsChanged();
    return true;
}

bool ApplicationProfiles::setSolarWidgetTimeLeft(const QString &id, bool showTimeLeft)
{
    const auto *widget = findWidget(id);
    if (!widget || QLatin1String(widget->panel) != QLatin1String("solar"))
        return false;
    const auto key = widgetKey(QStringLiteral("solar/timeLeft/") + id);
    if (m_settings.value(key, true).toBool() != showTimeLeft) {
        m_settings.setValue(key, showTimeLeft);
        emit widgetsChanged();
    }
    return true;
}

bool ApplicationProfiles::setSolarWidgetEvent(const QString &event)
{
    if (!validSolarEvent(event))
        return false;
    const auto key = widgetKey(QStringLiteral("solar/event"));
    if (m_settings.value(key).toString() != event) {
        m_settings.setValue(key, event);
        emit widgetsChanged();
    }
    return true;
}

bool ApplicationProfiles::setMarkerWidgetOption(const QString &id, const QString &option, const QString &value)
{
    const auto *widget = findWidget(id);
    if (!widget || QLatin1String(widget->panel) != QLatin1String("markers")
        || !((option == QLatin1String("mode") && (value == QLatin1String("distance") || value == QLatin1String("eta")))
             || (option == QLatin1String("click") && (value == QLatin1String("switch") || value == QLatin1String("location")))))
        return false;
    const auto key = widgetKey(QStringLiteral("markers/") + id + u'/' + option);
    if (m_settings.value(key).toString() != value) {
        m_settings.setValue(key, value);
        emit widgetsChanged();
    }
    return true;
}

bool ApplicationProfiles::setAverageSpeedOptions(int seconds, bool skipStops)
{
    if (!((seconds >= 15 && seconds <= 45 && seconds % 15 == 0)
          || (seconds >= 60 && seconds <= 3600 && seconds % 60 == 0)))
        return false;
    m_settings.setValue(widgetKey(QStringLiteral("averageSpeed/interval")), seconds);
    m_settings.setValue(widgetKey(QStringLiteral("averageSpeed/skipStops")), skipStops);
    emit widgetsChanged();
    return true;
}

bool ApplicationProfiles::moveWidget(const QString &id, int offset)
{
    const auto *widget = findWidget(id);
    if (!widget || (offset != -1 && offset != 1))
        return false;
    auto order = widgetOrder();
    const auto from = order.indexOf(id);
    auto to = from + offset;
    while (to >= 0 && to < order.size()) {
        if (QLatin1String(findWidget(order.at(to))->panel) == QLatin1String(widget->panel)) {
            order.swapItemsAt(from, to);
            // Retain entries belonging to widgets this version cannot yet render.
            // Otherwise moving any known widget destroys future/plugin ordering.
            const auto key = widgetKey(QStringLiteral("order"));
            const auto saved = m_settings.value(key).toStringList();
            QStringList merged;
            QSet<QString> seen;
            int next = 0;
            for (const auto &entry : saved) {
                if (!findWidget(entry))
                    merged.append(entry);
                else if (!seen.contains(entry) && next < order.size()) {
                    merged.append(order.at(next++));
                    seen.insert(entry);
                }
            }
            while (next < order.size())
                merged.append(order.at(next++));
            m_settings.setValue(key, merged);
            emit widgetsChanged();
            return true;
        }
        to += offset;
    }
    return false;
}

bool ApplicationProfiles::setWidgetPlacement(const QString &id, const QString &panel)
{
    if (!supportsPlacement(findWidget(id)) || !validPlacement(panel))
        return false;
    const auto key = widgetKey(QStringLiteral("placement/") + id);
    if (panel == QLatin1String("right"))
        m_settings.remove(key);
    else
        m_settings.setValue(key, panel);
    emit widgetsChanged();
    return true;
}

void ApplicationProfiles::cycleMemoryWidgetMode()
{
    const auto key = widgetKey(QStringLiteral("memoryMode"));
    const auto mode = qBound(0, m_settings.value(key, 0).toInt(), 2);
    m_settings.setValue(key, (mode + 1) % 3);
    emit widgetsChanged();
}

void ApplicationProfiles::cycleZoomWidgetMode()
{
    const auto key = widgetKey(QStringLiteral("zoomMapScale"));
    m_settings.setValue(key, !m_settings.value(key, false).toBool());
    emit widgetsChanged();
}

void ApplicationProfiles::cycleRecordingSlopeMode()
{
    const auto key = widgetKey(QStringLiteral("recordingSlopeDownhill"));
    m_settings.setValue(key, !m_settings.value(key, false).toBool());
    emit widgetsChanged();
}

void ApplicationProfiles::cycleRecordingMovingTimeMode()
{
    const auto key = widgetKey(QStringLiteral("recordingMovingTimeMode"));
    m_settings.setValue(key, (qBound(0, m_settings.value(key, 0).toInt(), 2) + 1) % 3);
    emit widgetsChanged();
}

void ApplicationProfiles::cycleRecordingSpeedMode(const QString &id)
{
    if (id != QLatin1String("trip_recording_max_speed") && id != QLatin1String("trip_recording_avg_speed"))
        return;
    const auto key = widgetKey(QStringLiteral("recordingSpeedMode/") + id);
    m_settings.setValue(key, (qBound(0, m_settings.value(key, 0).toInt(), 2) + 1) % 3);
    emit widgetsChanged();
}

void ApplicationProfiles::resetWidgets()
{
    m_settings.remove(widgetKey(QStringLiteral("order")));
    m_settings.remove(widgetKey(QStringLiteral("panelOrder")));
    m_settings.remove(widgetKey(QStringLiteral("hidden")));
    m_settings.remove(widgetKey(QStringLiteral("enabled")));
    m_settings.remove(widgetKey(QStringLiteral("placement")));
    m_settings.remove(widgetKey(QStringLiteral("format")));
    m_settings.remove(widgetKey(QStringLiteral("solar")));
    m_settings.remove(widgetKey(QStringLiteral("markers")));
    m_settings.remove(widgetKey(QStringLiteral("averageSpeed")));
    m_settings.remove(widgetKey(QStringLiteral("memoryMode")));
    m_settings.remove(widgetKey(QStringLiteral("zoomMapScale")));
    m_settings.remove(widgetKey(QStringLiteral("recordingSlopeDownhill")));
    m_settings.remove(widgetKey(QStringLiteral("recordingMovingTimeMode")));
    m_settings.remove(widgetKey(QStringLiteral("recordingSpeedMode")));
    m_settings.remove(widgetKey(QStringLiteral("radiusRulerMode")));
    emit widgetsChanged();
}

int ApplicationProfiles::radiusRulerMode() const
{
    const int mode = m_settings.value(widgetKey(QStringLiteral("radiusRulerMode")), 0).toInt();
    return mode >= 0 && mode <= 2 ? mode : 0;
}

void ApplicationProfiles::setRadiusRulerMode(int mode)
{
    if (mode < 0 || mode > 2 || mode == radiusRulerMode())
        return;
    m_settings.setValue(widgetKey(QStringLiteral("radiusRulerMode")), mode);
    emit widgetsChanged();
}

QString ApplicationProfiles::unitKey(const QString &setting) const
{
    return QStringLiteral("units/%1/%2").arg(m_active, setting);
}

QStringList ApplicationProfiles::coordinateFormatIds() const
{
    return CoordinateFormats::sanitize(m_settings.value(unitKey(QStringLiteral("coordinateFormats"))).toStringList());
}

QVariantList ApplicationProfiles::coordinateFormatChoices() const
{
    return CoordinateFormats::choices();
}

void ApplicationProfiles::setCoordinateFormatIds(const QStringList &ids)
{
    const auto sanitized = CoordinateFormats::sanitize(ids);
    if (sanitized == coordinateFormatIds())
        return;
    m_settings.setValue(unitKey(QStringLiteral("coordinateFormats")), sanitized);
    emit coordinateFormatsChanged();
}

QString ApplicationProfiles::formatCoordinates(const QString &id, const QPointF &location) const
{
    return CoordinateFormats::format(id, location);
}

QString ApplicationProfiles::coordinateFormatTitle(const QString &id) const
{
    return CoordinateFormats::title(id);
}

QVariantList ApplicationProfiles::searchProjectedFormats(const QString &query, const QStringList &excluded) const
{
    return ProjectedCoordinates::search(query, excluded);
}

void ApplicationProfiles::setUnit(const QString &setting, int unit, int maximum)
{
    const auto key = unitKey(setting);
    if (unit < 0 || unit > maximum || m_settings.value(key, -1).toInt() == unit)
        return;
    m_settings.setValue(key, unit);
    emit unitsChanged();
}

UnitFormatter::DistanceUnit ApplicationProfiles::distanceUnit() const
{
    const QLocale locale;
    auto fallback = UnitFormatter::KilometersMeters;
    if (locale.territory() == QLocale::UnitedStates)
        fallback = UnitFormatter::MilesFeet;
    else if (locale.territory() == QLocale::UnitedKingdom)
        fallback = UnitFormatter::MilesMeters;
    bool valid = false;
    const auto saved = m_settings.value(unitKey(QStringLiteral("distance"))).toInt(&valid);
    return valid && saved >= 0 && saved <= UnitFormatter::NauticalFeet
        ? UnitFormatter::DistanceUnit(saved) : fallback;
}

UnitFormatter::SpeedUnit ApplicationProfiles::speedUnit() const
{
    const auto distance = distanceUnit();
    auto fallback = UnitFormatter::MilesPerHour;
    if (routingProfile() == QStringLiteral("pedestrian")) {
        if (distance == UnitFormatter::KilometersMeters)
            fallback = UnitFormatter::MinutesPerKilometer;
    } else if (routingProfile() == QStringLiteral("boat") || distance == UnitFormatter::NauticalMeters
               || distance == UnitFormatter::NauticalFeet) {
        fallback = UnitFormatter::Knots;
    } else if (distance == UnitFormatter::KilometersMeters) {
        fallback = UnitFormatter::KilometersPerHour;
    }
    bool valid = false;
    const auto saved = m_settings.value(unitKey(QStringLiteral("speed"))).toInt(&valid);
    return valid && saved >= 0 && saved <= UnitFormatter::Knots ? UnitFormatter::SpeedUnit(saved) : fallback;
}

UnitFormatter::AltitudeUnit ApplicationProfiles::altitudeUnit() const
{
    const auto distance = distanceUnit();
    const bool feet = distance == UnitFormatter::MilesFeet || distance == UnitFormatter::MilesYards
        || distance == UnitFormatter::NauticalFeet;
    bool valid = false;
    const auto saved = m_settings.value(unitKey(QStringLiteral("altitude"))).toInt(&valid);
    return valid && saved >= 0 && saved <= UnitFormatter::Feet ? UnitFormatter::AltitudeUnit(saved)
        : feet ? UnitFormatter::Feet : UnitFormatter::Meters;
}

void ApplicationProfiles::setDistanceUnit(UnitFormatter::DistanceUnit unit)
{
    setUnit(QStringLiteral("distance"), unit, UnitFormatter::NauticalFeet);
}

void ApplicationProfiles::setSpeedUnit(UnitFormatter::SpeedUnit unit)
{
    setUnit(QStringLiteral("speed"), unit, UnitFormatter::Knots);
}

void ApplicationProfiles::setAltitudeUnit(UnitFormatter::AltitudeUnit unit)
{
    setUnit(QStringLiteral("altitude"), unit, UnitFormatter::Feet);
}

UnitFormatter::AngleUnit ApplicationProfiles::angleUnit() const
{
    bool valid = false;
    const auto saved = m_settings.value(unitKey(QStringLiteral("angle"))).toInt(&valid);
    return valid && saved >= UnitFormatter::SignedDegrees && saved <= UnitFormatter::Mils
        ? static_cast<UnitFormatter::AngleUnit>(saved) : UnitFormatter::SignedDegrees;
}

void ApplicationProfiles::setAngleUnit(UnitFormatter::AngleUnit unit)
{
    setUnit(QStringLiteral("angle"), unit, UnitFormatter::Mils);
}

double ApplicationProfiles::accessibilitySpeechRate() const
{
    const auto key = QStringLiteral("profiles/%1/accessibility/speechRate").arg(m_active);
    const double rate = m_settings.value(key, 1.0).toDouble();
    return validSpeechRate(rate) ? rate : 1.0;
}

bool ApplicationProfiles::systemScreenTimeout() const
{
    return m_settings.value(QStringLiteral("profiles/%1/screenWake/systemTimeout").arg(m_active), false).toBool();
}

void ApplicationProfiles::setSystemScreenTimeout(bool value)
{
    if (systemScreenTimeout() == value) return;
    m_settings.setValue(QStringLiteral("profiles/%1/screenWake/systemTimeout").arg(m_active), value);
    emit screenWakeChanged();
}

int ApplicationProfiles::screenWakeSeconds() const
{
    const int value = m_settings.value(QStringLiteral("profiles/%1/screenWake/seconds").arg(m_active), 0).toInt();
    return QList<int>{0, 5, 10, 15, 20, 30, 45, 60}.contains(value) ? value : 0;
}

void ApplicationProfiles::setScreenWakeSeconds(int value)
{
    if (!QList<int>{0, 5, 10, 15, 20, 30, 45, 60}.contains(value) || screenWakeSeconds() == value) return;
    m_settings.setValue(QStringLiteral("profiles/%1/screenWake/seconds").arg(m_active), value);
    emit screenWakeChanged();
}

bool ApplicationProfiles::screenWakeInstructions() const
{
    return m_settings.value(QStringLiteral("profiles/%1/screenWake/instructions").arg(m_active), false).toBool();
}

void ApplicationProfiles::setScreenWakeInstructions(bool value)
{
    if (screenWakeInstructions() == value) return;
    m_settings.setValue(QStringLiteral("profiles/%1/screenWake/instructions").arg(m_active), value);
    emit screenWakeChanged();
}

bool ApplicationProfiles::setAccessibilitySpeechRate(double rate)
{
    if (!validSpeechRate(rate))
        return false;
    const auto key = QStringLiteral("profiles/%1/accessibility/speechRate").arg(m_active);
    if (accessibilitySpeechRate() != rate)
        m_settings.setValue(key, rate);
    emit accessibilitySpeechRateChanged();
    return true;
}

double ApplicationProfiles::qtSpeechRate(double rate)
{
    return validSpeechRate(rate) ? std::log2(rate) : 0.0;
}
