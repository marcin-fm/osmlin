#include "SmartTrackFolders.h"
#include "AndroidTrackFilters.h"
#include "TrackFilters.h"
#include "tracks/TrackOrganization.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace {
const auto androidKey = QStringLiteral("android");
const auto criteriaKey = QStringLiteral("criteria");
const auto folderName = QStringLiteral("folderName");
const auto filters = QStringLiteral("filters");
const auto creationTime = QStringLiteral("creationTime");
const auto organizeByParams = QStringLiteral("organizeByParams");
const auto sortModesKey = QStringLiteral("sortModes");

QJsonArray mergeFilterExtensions(const QJsonArray &original, const QJsonArray &encoded)
{
    QJsonArray result;
    for (const auto &entry : encoded) {
        auto replacement = entry.toObject();
        const auto type = replacement.value(QStringLiteral("filterType"));
        for (const auto &oldEntry : original) {
            const auto old = oldEntry.toObject();
            if (old.value(QStringLiteral("filterType")) != type)
                continue;
            // Only fields understood by the encoder are replaced. Other
            // Android metadata belongs to the filter and must survive edits.
            static const QStringList controlled{
                QStringLiteral("filterType"), QStringLiteral("value"), QStringLiteral("selectedItems"),
                QStringLiteral("isSelectAllItemsSelected"), QStringLiteral("valueFrom"),
                QStringLiteral("valueTo"), QStringLiteral("minValue"), QStringLiteral("maxValue"),
                QStringLiteral("selectedParams"), QStringLiteral("selectedFolders"),
                QStringLiteral("selectedCities"), QStringLiteral("selectedColors"), QStringLiteral("selectedWidths"),
                QStringLiteral("isVisibleOnMap"), QStringLiteral("hasWaypoints"), QStringLiteral("hasVM"),
                QStringLiteral("allItems"), QStringLiteral("allItemsCollection")};
            for (auto it = old.begin(); it != old.end(); ++it) {
                if (!controlled.contains(it.key()) && !replacement.contains(it.key()))
                    replacement.insert(it.key(), it.value());
            }
            break;
        }
        result.append(replacement);
    }
    return result;
}
}

SmartTrackFolders::SmartTrackFolders(const QString &path, QObject *parent)
    : QObject(parent), m_path(path)
{
    QFile input(path);
    if (!input.exists()) {
        m_loaded = true;
        return;
    }
    if (!input.open(QIODevice::ReadOnly)) {
        fail(tr("Could not read the smart folders."));
        return;
    }
    const auto json = QJsonDocument::fromJson(input.readAll());
    if (!json.isObject()) {
        fail(tr("Could not read the smart folders."));
        return;
    }
    const auto items = json.object();
    Folders folders;
    for (auto item = items.begin(); item != items.end(); ++item) {
        const auto data = item.value().toObject();
        if (!item.value().isObject() || item.key().trimmed().isEmpty()) {
            fail(tr("The smart folder file contains an invalid filter."));
            return;
        }
        if (!data.contains(androidKey)) {
            const auto criteria = TrackFilters::normalize(data.toVariantMap());
            if (!criteria) {
                fail(tr("The smart folder file contains an invalid filter."));
                return;
            }
            folders.insert(item.key(), {criteria, {}, {}});
            continue;
        }
        const auto android = data.value(androidKey).toObject();
        const auto criteriaData = data.value(criteriaKey);
        auto criteria = criteriaData.isObject()
            ? TrackFilters::normalize(criteriaData.toObject().toVariantMap()) : std::nullopt;
        if (android.value(folderName).toString() != item.key()
            || (!android.value(filters).isArray() && !criteriaData.isNull() && !criteria)) {
            fail(tr("The smart folder file contains an invalid filter."));
            return;
        }
        if (android.value(filters).isArray())
            criteria = AndroidTrackFilters::decode(android.value(filters).toArray());
        folders.insert(item.key(), {criteria, android, data.value(sortModesKey).toObject()});
    }
    m_folders = folders;
    m_loaded = true;
}

QStringList SmartTrackFolders::names() const
{
    auto result = m_folders.keys();
    result.sort(Qt::CaseInsensitive);
    return result;
}

QVariantMap SmartTrackFolders::criteria(const QString &name) const
{
    return m_folders.value(name).criteria.value_or(QVariantMap{});
}

bool SmartTrackFolders::isSupported(const QString &name) const
{
    const auto folder = m_folders.constFind(name);
    return folder != m_folders.cend() && folder->criteria.has_value();
}

QVariantMap SmartTrackFolders::organization(const QString &name) const
{
    return m_folders.value(name).android.value(organizeByParams).toObject().toVariantMap();
}

QString SmartTrackFolders::sortMode(const QString &name, const QString &key) const
{
    const auto folder = m_folders.constFind(name);
    return folder == m_folders.cend() ? QString() : folder->sortModes.value(key).toString();
}

bool SmartTrackFolders::setSortMode(const QString &name, const QString &key, const QString &mode)
{
    if (!isSupported(name))
        return fail(tr("This smart folder cannot be sorted."));
    auto folders = m_folders;
    folders[name].sortModes.insert(key, mode);
    return commit(folders);
}

bool SmartTrackFolders::setOrganization(const QString &name, const QString &type, double step)
{
    if (!isSupported(name))
        return fail(tr("This smart folder cannot be organized."));
    auto folders = m_folders;
    auto &folder = folders[name];
    if (folder.android.isEmpty()) {
        folder.android = {{folderName, name}, {creationTime, QDateTime::currentMSecsSinceEpoch()},
                          {filters, AndroidTrackFilters::encode(*folder.criteria)}};
    }

    QJsonObject parameters;
    if (!type.isEmpty()) {
        parameters.insert(QStringLiteral("type"), type);
        if (TrackOrganization::range(type))
            parameters.insert(QStringLiteral("stepSize"), step);
        if (!TrackOrganization::isSupported(parameters))
            return fail(tr("Choose an organization method and a positive group size."));
    }
    if (folder.android.value(organizeByParams).toObject() == parameters)
        return true;
    if (parameters.isEmpty())
        folder.android.remove(organizeByParams);
    else
        folder.android.insert(organizeByParams, parameters);
    return commit(folders);
}

bool SmartTrackFolders::save(const QString &previous, const QString &name, const QVariantMap &criteria)
{
    const auto trimmed = name.trimmed();
    if (trimmed.isEmpty())
        return fail(tr("Enter a smart folder name."));
    if (!previous.isEmpty() && !m_folders.contains(previous))
        return fail(tr("This smart folder no longer exists."));
    if (!previous.isEmpty() && !isSupported(previous))
        return fail(tr("This folder uses Android filters that osmlin cannot edit."));
    if (trimmed != previous && m_folders.contains(trimmed))
        return fail(tr("A smart folder with this name already exists."));

    const auto filter = TrackFilters::normalize(criteria);
    if (!filter)
        return fail(tr("Check the track filter ranges and dates."));

    auto folders = m_folders;
    auto old = folders.take(previous);
    if (!old.android.isEmpty()) {
        old.android.insert(folderName, trimmed);
        if (old.criteria != filter)
            old.android.insert(filters, mergeFilterExtensions(old.android.value(filters).toArray(),
                                                              AndroidTrackFilters::encode(*filter)));
    } else {
        old.android = {{folderName, trimmed}, {creationTime, QDateTime::currentMSecsSinceEpoch()},
                       {filters, AndroidTrackFilters::encode(*filter)}};
    }
    old.criteria = filter;
    folders.insert(trimmed, old);
    return commit(folders);
}

bool SmartTrackFolders::remove(const QString &name)
{
    auto folders = m_folders;
    if (folders.remove(name) == 0)
        return fail(tr("This smart folder no longer exists."));
    return commit(folders);
}

std::optional<SmartTrackFolders::Folders> SmartTrackFolders::decodeBackup(const QJsonArray &entries)
{
    Folders folders;
    for (const auto &entry : entries) {
        const auto data = entry.toObject();
        const auto name = data.value(folderName).toString();
        const auto filterData = data.value(filters);
        if (name.trimmed().isEmpty() || folders.contains(name)
            || (!filterData.isArray() && !filterData.isNull() && !filterData.isUndefined()))
            return std::nullopt;
        folders.insert(name, {AndroidTrackFilters::decode(filterData.toArray()), data, {}});
    }
    return folders;
}

QJsonArray SmartTrackFolders::backupEntries() const
{
    QJsonArray result;
    for (auto item = m_folders.cbegin(); item != m_folders.cend(); ++item) {
        if (!item->android.isEmpty())
            result.append(item->android);
        else
            result.append(QJsonObject{{folderName, item.key()},
                                      {filters, AndroidTrackFilters::encode(*item->criteria)}});
    }
    return result;
}

bool SmartTrackFolders::importBackup(const Folders &entries)
{
    auto folders = m_folders;
    for (auto entry = entries.cbegin(); entry != entries.cend(); ++entry) {
        auto name = entry.key();
        for (int copy = 2; folders.contains(name); ++copy)
            name = QStringLiteral("%1 (%2)").arg(entry.key()).arg(copy);
        auto folder = entry.value();
        folder.android.insert(folderName, name);
        folders.insert(name, folder);
    }
    return commit(folders);
}

bool SmartTrackFolders::commit(const Folders &folders)
{
    if (!m_loaded)
        return fail(tr("The existing smart folder file could not be read."));
    if (!QDir().mkpath(QFileInfo(m_path).absolutePath()))
        return fail(tr("Could not save the smart folders."));

    QSaveFile output(m_path);
    QJsonObject data;
    for (auto item = folders.cbegin(); item != folders.cend(); ++item) {
        if (item->android.isEmpty() && item->sortModes.isEmpty()) {
            data.insert(item.key(), QJsonObject::fromVariantMap(*item->criteria));
        } else {
            auto android = item->android;
            if (android.isEmpty()) {
                android = {{folderName, item.key()},
                           {filters, AndroidTrackFilters::encode(*item->criteria)}};
            }
            QJsonObject value{{androidKey, android},
                {criteriaKey, item->criteria ? QJsonValue(QJsonObject::fromVariantMap(*item->criteria))
                                            : QJsonValue(QJsonValue::Null)}};
            if (!item->sortModes.isEmpty())
                value.insert(sortModesKey, item->sortModes);
            data.insert(item.key(), value);
        }
    }
    const auto bytes = QJsonDocument(data).toJson();
    if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit())
        return fail(tr("Could not save the smart folders."));

    m_folders = folders;
    setError({});
    emit changed();
    return true;
}

void SmartTrackFolders::setError(const QString &error)
{
    if (m_error != error) {
        m_error = error;
        emit errorChanged();
    }
}

bool SmartTrackFolders::fail(const QString &error)
{
    setError(error);
    return false;
}
