#include "AndroidProfilePreferences.h"
#include "routing/NavigationInfo.h"

#include <QHash>
#include <QJsonDocument>
#include <QSettings>
#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace {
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
    {"map/appearance/%1/viewAngleVisibility", "view_angle_visibility",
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

} // namespace

bool AndroidProfilePreferences::validSpeechRate(double rate)
{
    constexpr double speechRates[]{0.5, 0.75, 1.0, 1.25, 1.5, 2.0};
    return std::find(std::begin(speechRates), std::end(speechRates), rate) != std::end(speechRates);
}

void AndroidProfilePreferences::restore(QSettings &settings, const QString &id, const QJsonObject &prefs, bool onlyMissing)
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
    if (AndroidProfilePreferences::validSpeechRate(speechRate))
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
    const auto rawInterval = prefs.value("save_global_track_interval");
    const double intervalMs = rawInterval.toVariant().toDouble(&validInterval);
    if (validInterval && std::isfinite(intervalMs) && intervalMs >= 0 && intervalMs <= 300000
        && std::fmod(intervalMs, 1000.0) == 0) {
        const auto key = QStringLiteral("recording/options/%1").arg(id);
        auto options = settings.value(key).toMap();
        if (onlyMissing && options.contains(QStringLiteral("interval"))
            && !options.contains(QStringLiteral("_archiveIntervalBaseline"))
            && options.value(QStringLiteral("interval")).toInt() != int(intervalMs / 1000)) {
            // An older import and a later deliberate edit are indistinguishable.
            options.insert(QStringLiteral("_archiveIntervalBaseline"),
                           QVariantMap{{QStringLiteral("value"), qBound(0, options.value(QStringLiteral("interval")).toInt(), 300)}});
        } else if (!onlyMissing || !options.contains(QStringLiteral("interval"))) {
            options.insert(QStringLiteral("interval"), int(intervalMs / 1000));
        }
        if (!onlyMissing)
            options.remove(QStringLiteral("_archiveIntervalBaseline"));
        settings.setValue(key, options);
    } else if (!rawInterval.isUndefined()) {
        // Keep an unsupported value until the local interval actually changes.
        const auto key = QStringLiteral("recording/options/%1").arg(id);
        auto options = settings.value(key).toMap();
        if (!onlyMissing || !options.contains(QStringLiteral("_archiveIntervalBaseline"))) {
            QVariantMap baseline;
            baseline.insert(QStringLiteral("value"), qBound(0, options.value(QStringLiteral("interval"), 5).toInt(), 300));
            options.insert(QStringLiteral("_archiveIntervalBaseline"), baseline);
            settings.setValue(key, options);
        }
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

QJsonObject AndroidProfilePreferences::exportPreferences(const QSettings &settings, const QString &id)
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
    if (settings.contains(speechRateKey) && AndroidProfilePreferences::validSpeechRate(speechRate))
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
    const auto baseline = options.value(QStringLiteral("_archiveIntervalBaseline")).toMap();
    const bool unchangedUnsupported = !baseline.isEmpty()
        && !baseline.value(QStringLiteral("edited")).toBool()
        && baseline.value(QStringLiteral("value")).toInt()
            == qBound(0, options.value(QStringLiteral("interval"), 5).toInt(), 300);
    if (!unchangedUnsupported && validInterval && recordingSeconds >= 0 && recordingSeconds <= 300)
        prefs.insert("save_global_track_interval", QString::number(recordingSeconds * 1000));
    for (const auto &pref : recordingPreferences) {
        bool valid = false;
        const int value = options.value(QLatin1StringView(pref.optionKey)).toInt(&valid);
        if (valid && value >= 0 && value <= pref.maximum)
            prefs.insert(QLatin1StringView(pref.androidKey), QString::number(value));
    }
    return prefs;
}
