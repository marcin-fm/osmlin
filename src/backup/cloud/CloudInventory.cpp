#include "CloudInventory.h"
#include "../CloudGpx.h"

#include <QDateTime>
#include <QJsonArray>
#include <QMap>
#include <algorithm>
#include <limits>
#include <tuple>
#include <utility>

namespace CloudJsonFields {
qint64 integerField(const QJsonValue &value, bool &valid)
{
    if (!value.isDouble())
        return value.toString().toLongLong(&valid);

    // Both endpoints are valid integers, so a single fallback cannot distinguish
    // it from an invalid fractional or out-of-range value.
    const auto number = value.toInteger(std::numeric_limits<qint64>::min());
    valid = number == value.toInteger(std::numeric_limits<qint64>::max());
    return number;
}

QString stringField(const QJsonValue &value)
{
    if (!value.isDouble())
        return value.toString();

    bool valid = false;
    const auto number = integerField(value, valid);
    return valid ? QString::number(number) : QString();
}

}

namespace CloudInventoryDetail {
using CloudJsonFields::integerField;
QVariantMap inventoryEntry(const QJsonObject &file)
{
    const auto type = file.value(QStringLiteral("type")).toString();
    const auto name = file.value(QStringLiteral("name")).toString();
    bool validSize = false;
    bool validTime = false;
    const auto size = integerField(file.value(QStringLiteral("filesize")), validSize);
    const auto updated = integerField(file.value(QStringLiteral("updatetimems")), validTime);
    if (type.isEmpty() || name.isEmpty() || !validSize || !validTime || updated <= 0)
        return {};
    QVariantMap entry = {{"type", type}, {"name", name}, {"size", size}, {"updated", updated}, {"deleted", size < 0},
                         {"metadata", name.endsWith(QLatin1String(".info"))}};
    const auto sourceTime = file.value(QStringLiteral("clienttimems"));
    bool validSourceTime = false;
    qint64 modified = 0;
    if (sourceTime.isString())
        modified = sourceTime.toString().toLongLong(&validSourceTime);
    else if (sourceTime.isDouble()) {
        modified = sourceTime.toInteger(0);
        validSourceTime = modified > 0;
    }
    if (validSourceTime && modified > 0 && QDateTime::fromMSecsSinceEpoch(modified).isValid())
        entry.insert(QStringLiteral("sourceModified"), modified);
    const auto compressed = file.value(QStringLiteral("zipSize"));
    bool validCompressed = false;
    qint64 compressedSize = -1;
    if (compressed.isString())
        compressedSize = compressed.toString().toLongLong(&validCompressed);
    else if (compressed.isDouble()) {
        compressedSize = compressed.toInteger(-1);
        validCompressed = compressedSize >= 0;
    }
    if (validCompressed && compressedSize >= 0)
        entry.insert(QStringLiteral("compressedSize"), compressedSize);
    return entry;
}
}

CloudInventory::Result CloudInventory::parse(const QJsonObject &body)
{
    const auto inventory = body.value(QStringLiteral("allFiles"));
    if (!inventory.isArray())
        return {};
    QVariantList files;
    QMap<std::tuple<QString, QString, qint64>, QJsonObject> versionRows;
    qint64 lastBackupTime = 0;
    for (const auto &file : inventory.toArray()) {
        const auto object = file.toObject();
        auto entry = CloudInventoryDetail::inventoryEntry(object);
        if (entry.isEmpty())
            return {};
        const auto identity = std::make_tuple(entry.value(QStringLiteral("type")).toString(),
                                              entry.value(QStringLiteral("name")).toString(),
                                              entry.value(QStringLiteral("updated")).toLongLong());
        const auto existing = versionRows.constFind(identity);
        if (existing != versionRows.cend()) {
            if (existing.value() == object)
                continue;
            // Version requests cannot distinguish rows sharing this identity.
            return {Status::Ambiguous, {}, 0};
        }
        versionRows.insert(identity, object);
        if (!entry.value(QStringLiteral("deleted")).toBool())
            lastBackupTime = std::max(lastBackupTime, entry.value(QStringLiteral("updated")).toLongLong());
        files.append(std::move(entry));
    }
    // list-files returns every version in no guaranteed order. A deletion marker
    // wins ties so a file cannot appear current when it is in the cloud trash.
    QMap<QPair<QString, QString>, QPair<qint64, bool>> latest;
    for (const auto &file : std::as_const(files)) {
        const auto row = file.toMap();
        const auto key = qMakePair(row.value(QStringLiteral("type")).toString(),
                                   row.value(QStringLiteral("name")).toString());
        const auto version = qMakePair(row.value(QStringLiteral("updated")).toLongLong(),
                                       row.value(QStringLiteral("deleted")).toBool());
        if (!latest.contains(key) || latest.value(key) < version)
            latest.insert(key, version);
    }
    for (auto &file : files) {
        auto row = file.toMap();
        const auto key = qMakePair(row.value(QStringLiteral("type")).toString(),
                                   row.value(QStringLiteral("name")).toString());
        const auto version = qMakePair(row.value(QStringLiteral("updated")).toLongLong(),
                                       row.value(QStringLiteral("deleted")).toBool());
        row.insert(QStringLiteral("current"), latest.value(key) == version);
        file = row;
    }
    return {Status::Valid, std::move(files), lastBackupTime};
}

CloudInventory::Status CloudInventory::refresh(const QJsonObject &body)
{
    auto result = parse(body);
    if (result.status == Status::Ambiguous)
        clear();
    if (result.status == Status::Valid) {
        m_files = std::move(result.files);
        m_lastBackupTime = result.lastBackupTime;
    }
    return result.status;
}

void CloudInventory::clear()
{
    m_files.clear();
    m_lastBackupTime = 0;
}

QVariantMap CloudInventory::currentRow(const QString &type, const QString &name) const
{
    QVariantMap result;
    for (const auto &file : std::as_const(m_files)) {
        const auto row = file.toMap();
        if (row.value("type").toString() == type && row.value("name").toString() == name
            && row.value("current").toBool())
            result = row;
    }
    return result;
}

qint64 CloudInventory::currentVersion(const QString &type, const QString &name) const
{
    for (const auto &file : m_files) {
        const auto row = file.toMap();
        if (row.value("type").toString() == type && row.value("name").toString() == name
            && row.value("current").toBool())
            return row.value("updated").toLongLong();
    }
    return 0;
}

QVariantMap CloudInventory::knownVersion(const QVariantMap &version) const
{
    // Use the canonical server row, including its 64-bit timestamp.
    const auto type = version.value(QStringLiteral("type"));
    const auto name = version.value(QStringLiteral("name"));
    const auto updated = version.value(QStringLiteral("updated")).toLongLong();
    for (const auto &file : std::as_const(m_files)) {
        const auto row = file.toMap();
        if (row.value(QStringLiteral("type")) == type && row.value(QStringLiteral("name")) == name
            && row.value(QStringLiteral("updated")).toLongLong() == updated)
            return row;
    }
    return {};
}

qint64 CloudInventory::latestAppearanceVersion(const QVariantMap &track) const
{
    const auto name = track.value(QStringLiteral("name")).toString();
    if (track.value(QStringLiteral("type")).toString() != u"GPX" || !CloudGpx::validPath(name))
        return 0;
    const auto infoName = name + QStringLiteral(".info");
    const auto updated = track.value(QStringLiteral("updated")).toLongLong();
    qint64 latestInfo = 0;
    bool infoDeleted = false;
    for (const auto &file : m_files) {
        const auto row = file.toMap();
        if (row.value(QStringLiteral("type")).toString() != u"GPX")
            continue;
        const auto fileName = row.value(QStringLiteral("name")).toString();
        const auto version = row.value(QStringLiteral("updated")).toLongLong();
        const bool deleted = row.value(QStringLiteral("deleted")).toBool();
        // Android associates one current sidecar with an item. Version history has no such pairing.
        if (fileName == name && (version > updated || (version == updated && deleted)))
            return 0;
        if (fileName == infoName && (version > latestInfo || (version == latestInfo && deleted))) {
            latestInfo = version;
            infoDeleted = deleted;
        }
    }
    return infoDeleted ? 0 : latestInfo;
}

bool CloudInventory::hasEarlierLiveVersion(const QVariantMap &row) const
{
    for (const auto &file : m_files) {
        const auto old = file.toMap();
        if (old.value(QStringLiteral("type")) == row.value(QStringLiteral("type"))
            && old.value(QStringLiteral("name")) == row.value(QStringLiteral("name"))
            && !old.value(QStringLiteral("deleted")).toBool()
            && old.value(QStringLiteral("updated")).toLongLong() < row.value(QStringLiteral("updated")).toLongLong())
            return true;
    }
    return false;
}

bool CloudInventory::isLatestLiveVersion(const QVariantMap &row) const
{
    for (const auto &file : m_files) {
        const auto other = file.toMap();
        if (other.value(QStringLiteral("type")) == row.value(QStringLiteral("type"))
            && other.value(QStringLiteral("name")) == row.value(QStringLiteral("name"))
            && (other.value(QStringLiteral("updated")).toLongLong() > row.value(QStringLiteral("updated")).toLongLong()
                || (other.value(QStringLiteral("updated")) == row.value(QStringLiteral("updated"))
                    && other.value(QStringLiteral("deleted")).toBool())))
            return false;
    }
    return true;
}
