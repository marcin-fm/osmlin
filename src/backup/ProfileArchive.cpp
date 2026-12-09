#include "ProfileArchive.h"
#include "OsfArchive.h"

#include <QBuffer>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>

#include <utility>

namespace {
QJsonObject parseMode(const QJsonValue &value)
{
    // Android writes an object and its JSONObject reader also accepts JSON text.
    return value.isString() ? QJsonDocument::fromJson(value.toString().toUtf8()).object()
                            : value.toObject();
}

bool validId(const QString &id)
{
    static const QRegularExpression pattern(QStringLiteral("\\A[A-Za-z0-9_-]+\\z"));
    return id.size() <= ProfileArchive::MaxProfileIdLength && pattern.match(id).hasMatch();
}
}

std::optional<QList<ProfileArchive::Profile>> ProfileArchive::read(const QString &path, const QString &pluginId)
{
    using namespace OsfArchive;
    const auto manifest = readManifest(path);
    const auto version = manifest.value("version").toInt();
    const auto items = manifest.value("items").toArray();
    if ((manifest.contains("version") && (version < 1 || version > manifestVersion))
        || items.isEmpty() || items.size() > maxEntries)
        return std::nullopt;

    QList<Profile> profiles;
    QHash<QString, qsizetype> pending;
    QSet<QString> profileIds;
    for (const auto &item : items) {
        const auto entry = item.toObject();
        if (entry.value("type").toString() != QLatin1String("PROFILE"))
            continue;
        const auto owner = entry.value("pluginId");
        if (!owner.isUndefined() && !owner.isString())
            return std::nullopt;
        if (owner.toString() != pluginId)
            continue;
        const auto prefs = entry.value("prefs");
        const auto fileValue = entry.value("file");
        if ((!prefs.isUndefined() && !prefs.isObject())
            || (!fileValue.isUndefined() && !fileValue.isString()))
            return std::nullopt;
        const auto mode = parseMode(entry.value("appMode"));
        Profile profile{mode.value("stringKey").toString(), mode.value("userProfileName").toString().trimmed(),
                        mode.value("parent").toString(), mode.value("routingProfile").toString(),
                         entry.value("prefs").toObject(), mode, entry};
        if (!validId(profile.id) || profile.name.size() > ProfileArchive::MaxProfileNameLength
            || (!pluginId.isEmpty() && profileIds.contains(profile.id)))
            return std::nullopt;
        if (!pluginId.isEmpty())
            profileIds.insert(profile.id);
        // Android applies inline preferences after the separate profile file.
        auto rawFile = entry.value("file").toString();
        if (!entry.contains("file") && entry.value("name").isString())
            rawFile = entry.value("name").toString() + QStringLiteral(".json");
        if (!rawFile.isEmpty()) {
            const auto file = entryPath(rawFile);
            if (file.isEmpty() || file == manifestName || pending.contains(file))
                return std::nullopt;
            pending.insert(file, profiles.size());
        }
        profiles.append(std::move(profile));
    }

    auto reader = openZip(path);
    if (!reader)
        return std::nullopt;
    archive_entry *header = nullptr;
    qsizetype count = 0;
    bool seenManifest = false;
    QSet<QString> extracted;
    qint64 remaining = 8 * maxManifestBytes;
    int status;
    while ((status = archive_read_next_header(reader.get(), &header)) == ARCHIVE_OK) {
        if (++count > maxEntries)
            return std::nullopt;
        const auto file = zipEntryPath(header);
        if (file == manifestName) {
            if (seenManifest)
                return std::nullopt;
            seenManifest = true;
        }
        const auto match = pending.constFind(file);
        if (match == pending.cend())
            continue;
        const auto size = archive_entry_size(header);
        if (!regularFile(header) || extracted.contains(file)
            || size <= 0 || size > maxManifestBytes || size > remaining)
            return std::nullopt;
        QByteArray data;
        QBuffer output(&data);
        output.open(QIODevice::WriteOnly);
        if (!extract(reader.get(), output, size) || data.size() != size)
            return std::nullopt;
        const auto document = QJsonDocument::fromJson(data);
        if (!document.isObject())
            return std::nullopt;
        auto &preferences = profiles[match.value()].preferences;
        const auto inlinePreferences = preferences;
        const auto values = document.object();
        preferences = values;
        for (auto it = inlinePreferences.constBegin(); it != inlinePreferences.constEnd(); ++it)
            preferences.insert(it.key(), it.value());
        extracted.insert(file);
        remaining -= size;
    }
    if (status != ARCHIVE_EOF || !seenManifest || extracted.size() != pending.size())
        return std::nullopt;
    return profiles;
}

QJsonObject ProfileArchive::manifestItem(const Profile &profile)
{
    if (!validId(profile.id) || profile.name.size() > MaxProfileNameLength)
        return {};
    const auto file = QStringLiteral("profile_%1.json").arg(profile.id);
    auto mode = profile.modeMetadata;
    mode.insert("stringKey", profile.id);
    mode.insert("userProfileName", profile.name);
    if (!profile.parent.isEmpty())
        mode.insert("parent", profile.parent);
    else
        mode.remove("parent");
    if (!profile.routingProfile.isEmpty())
        mode.insert("routingProfile", profile.routingProfile);
    else
        mode.remove("routingProfile");
    auto item = profile.itemMetadata;
    item.remove("pluginId");
    item.insert("type", QStringLiteral("PROFILE"));
    item.insert("file", file);
    item.insert("appMode", mode);
    // Preferences are written as a single file, including any inline values
    // merged during import; retaining the old inline object would duplicate them.
    item.remove("prefs");
    return item;
}

bool ProfileArchive::write(const QString &path, const Profile &profile)
{
    using namespace OsfArchive;
    const auto item = manifestItem(profile);
    if (item.isEmpty())
        return false;
    const auto file = item.value("file").toString();
    auto manifest = QJsonDocument(QJsonObject{{"version", manifestVersion}, {"items", QJsonArray{item}}}).toJson();
    auto preferences = QJsonDocument(profile.preferences).toJson();
    if (manifest.size() > maxManifestBytes || preferences.size() > maxManifestBytes)
        return false;

    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly))
        return false;
    auto writer = openZipWriter(output);
    QBuffer manifestInput(&manifest), preferencesInput(&preferences);
    manifestInput.open(QIODevice::ReadOnly);
    preferencesInput.open(QIODevice::ReadOnly);
    return writer && writeEntry(writer.get(), manifestName, manifestInput)
        && writeEntry(writer.get(), file, preferencesInput)
        && archive_write_close(writer.get()) == ARCHIVE_OK && output.commit();
}
