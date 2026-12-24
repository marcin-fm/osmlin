#include "ApplicationProfiles.h"
#include "AndroidProfilePreferences.h"
#include "routing/NavigationInfo.h"
#include "backup/ProfileArchive.h"
#include "routing/RouteProvider.h"

#include <QColor>
#include <QHash>
#include <QJsonDocument>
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

QString customRoutingProfile(const QVariantMap &custom)
{
    const auto pluginId = custom.value(QStringLiteral("pluginId")).toString();
    return pluginId.isEmpty()
        ? custom.value(QStringLiteral("routingProfile")).toString()
        : RouteProvider::pluginRouterId(pluginId, custom.value(QStringLiteral("pluginRoutingProfile")).toString());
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
        AndroidProfilePreferences::restore(settings, id, QJsonDocument::fromJson(settings.value(key).toByteArray()).object(), true);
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

QList<ApplicationProfiles::RoutingChoice> ApplicationProfiles::availableRoutingChoices() const
{
    QList<RoutingChoice> result;
    QHash<QString, QString> customRouting;
    for (const auto &value : m_custom) {
        const auto profile = value.toMap();
        const auto id = profile.value(QStringLiteral("id")).toString();
        if (!customRouting.contains(id))
            customRouting.insert(id, profile.value(QStringLiteral("pluginEnabled"), true).toBool()
                                       ? customRoutingProfile(profile) : QString());
    }

    QSet<QString> available;
    for (const auto &id : m_available)
        available.insert(id);
    const auto append = [&](const QString &id, const QVariant &name) {
        const auto router = customRouting.contains(id) ? customRouting.value(id) : id;
        if (id == defaultId || !available.contains(id))
            return;
        result.append({id, name, router});
    };
    for (const auto &profile : builtIn) {
        const auto id = QString::fromLatin1(profile.id);
        append(id, tr(profile.label));
    }
    for (const auto &value : m_custom) {
        const auto profile = value.toMap();
        if (!profile.value(QStringLiteral("pluginEnabled"), true).toBool())
            continue;
        append(profile.value(QStringLiteral("id")).toString(), profile.value(QStringLiteral("label")));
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
    return custom.value(QStringLiteral("pluginEnabled"), true).toBool() ? customRoutingProfile(custom) : QString();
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

void ApplicationProfiles::removeAvailability(const QString &id)
{
    m_available.removeAll(id);
    if (m_active == id)
        setActive(defaultId);
    if (m_startup == id)
        setStartup(defaultId);
    if (m_settings.value(QStringLiteral("profiles/lastUsed")).toString() == id)
        m_settings.setValue(QStringLiteral("profiles/lastUsed"), defaultId);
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
        removeAvailability(id);
    }
    m_settings.setValue(QStringLiteral("profiles/available"), m_available);
    emit availabilityChanged();
    return true;
}

QString ApplicationProfiles::importProfiles(const QUrl &file)
{
    return importProfileArchive(file, false);
}

QString ApplicationProfiles::importProfilesSkippingConflicts(const QUrl &file)
{
    return importProfileArchive(file, true);
}

QString ApplicationProfiles::importProfileArchive(const QUrl &file, bool skipConflicts)
{
    if (!file.isLocalFile() || (!file.fileName().endsWith(QStringLiteral(".osf"), Qt::CaseInsensitive)
                               && !file.fileName().endsWith(QStringLiteral(".osf.zip"), Qt::CaseInsensitive)))
        return tr("Choose a local .osf or .osf.zip profile backup.");
    const auto imported = ProfileArchive::read(file.toLocalFile());
    if (!imported)
        return tr("Could not read the profile backup.");
    if (imported->isEmpty())
        return tr("This backup contains no app profiles.");
    if (!addProfiles(*imported, {}, skipConflicts, true))
        return tr("Could not save the imported app profiles. Some profile settings may have been written.");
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
        if (!enabled)
            removeAvailability(id);
        profile.insert("pluginEnabled", enabled);
        entry = profile;
    }
    addProfiles(newProfiles, owner);
}

bool ApplicationProfiles::addProfiles(const QList<ProfileArchive::Profile> &profiles, const QString &owner, bool skipConflicts,
                                      bool checkSave)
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
        AndroidProfilePreferences::restore(m_settings, newId, profile.preferences);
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
    bool saved = true;
    if (checkSave) {
        m_settings.sync();
        // QSettings::status() is sticky. A second instance shares the pending
        // file-backed keys and reports this sync attempt independently.
        QSettings attempt(m_settings.fileName(), m_settings.format());
        attempt.setFallbacksEnabled(m_settings.fallbacksEnabled());
        attempt.setAtomicSyncRequired(m_settings.isAtomicSyncRequired());
        attempt.sync();
        saved = attempt.status() == QSettings::NoError;
    }
    emit availabilityChanged();
    return saved;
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
    return {m_active, name, parent, routing, AndroidProfilePreferences::exportPreferences(m_settings, m_active),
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
    removeAvailability(id);
    for (const char *pattern : profileSettingsPaths)
        m_settings.remove(QString::fromLatin1(pattern).arg(id));
    m_settings.setValue(QStringLiteral("profiles/custom"), m_custom);
    m_settings.setValue(QStringLiteral("profiles/available"), m_available);
    emit availabilityChanged();
    return true;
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

QString ApplicationProfiles::widgetKey(const QString &setting) const
{
    return QStringLiteral("widgets/%1/%2").arg(m_active, setting);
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
    for (const auto &key : {
             QStringLiteral("order"), QStringLiteral("panelOrder"), QStringLiteral("hidden"),
             QStringLiteral("enabled"), QStringLiteral("placement"), QStringLiteral("format"),
             QStringLiteral("solar"), QStringLiteral("markers"), QStringLiteral("averageSpeed"),
             QStringLiteral("memoryMode"), QStringLiteral("zoomMapScale"),
             QStringLiteral("recordingSlopeDownhill"), QStringLiteral("recordingMovingTimeMode"),
             QStringLiteral("recordingSpeedMode"), QStringLiteral("radiusRulerMode")})
        m_settings.remove(widgetKey(key));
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

double ApplicationProfiles::accessibilitySpeechRate() const
{
    const auto key = QStringLiteral("profiles/%1/accessibility/speechRate").arg(m_active);
    const double rate = m_settings.value(key, 1.0).toDouble();
    return AndroidProfilePreferences::validSpeechRate(rate) ? rate : 1.0;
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
    if (!AndroidProfilePreferences::validSpeechRate(rate))
        return false;
    const auto key = QStringLiteral("profiles/%1/accessibility/speechRate").arg(m_active);
    if (accessibilitySpeechRate() != rate)
        m_settings.setValue(key, rate);
    emit accessibilitySpeechRateChanged();
    return true;
}

double ApplicationProfiles::qtSpeechRate(double rate)
{
    return AndroidProfilePreferences::validSpeechRate(rate) ? std::log2(rate) : 0.0;
}
