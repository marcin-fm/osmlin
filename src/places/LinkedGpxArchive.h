#pragma once

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

// The journal makes the file move and the marker-store update recoverable as
// one operation. It is intentionally independent of the live marker model so
// recovery can run before Tracks and MapMarkers are constructed.
namespace LinkedGpxArchive {

inline bool write(const QString &path, const QByteArray &bytes)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

inline QByteArray digest(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return hash.addData(&file) ? hash.result().toHex() : QByteArray();
}

inline bool recover(const QString &store)
{
    const QString journal = store + QStringLiteral(".gpx-journal");
    QFile file(journal);
    if (QFileInfo(journal).isSymLink() || QFileInfo(store).isSymLink())
        return false;
    if (!file.exists())
        return true;
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QJsonParseError error;
    const auto doc = QJsonDocument::fromJson(file.readAll(), &error);
    const auto obj = doc.object();
    const QString source = obj.value(QStringLiteral("source")).toString();
    const QString destination = obj.value(QStringLiteral("destination")).toString();
    const QByteArray hash = obj.value(QStringLiteral("hash")).toString().toLatin1();
    const auto root = QDir(QFileInfo(store).absolutePath());
    const auto activeDir = QDir(root.filePath(QStringLiteral("tracks"))).absolutePath();
    const auto backupDir = QDir(root.filePath(QStringLiteral("maps/backup"))).absolutePath();
    if (QFileInfo(activeDir).isSymLink() || QFileInfo(backupDir).isSymLink())
        return false;
    const QFileInfo sourceInfo(source), destinationInfo(destination);
    const QString name = sourceInfo.fileName();
    if (obj.contains(QStringLiteral("delete")) && !obj.value(QStringLiteral("delete")).isBool())
        return false;
    const bool deleteOperation = obj.value(QStringLiteral("delete")).toBool();
    const bool backup = !deleteOperation && sourceInfo.absolutePath() == activeDir
        && destinationInfo.absolutePath() == backupDir && destinationInfo.fileName() == name;
    const bool restore = !deleteOperation && sourceInfo.absolutePath() == backupDir
        && destinationInfo.absolutePath() == activeDir && destinationInfo.fileName() == name;
    const bool deletion = deleteOperation && sourceInfo.absolutePath() == backupDir
        && destination == source + QStringLiteral(".marker-delete");
    if (error.error != QJsonParseError::NoError || !doc.isObject() || source.isEmpty()
        || hash.size() != 64 || !obj.value(QStringLiteral("before")).isObject()
        || !obj.value(QStringLiteral("after")).isObject() || !(backup || restore || deletion)
        || !name.endsWith(QStringLiteral(".gpx"), Qt::CaseInsensitive))
        return false;
    if (sourceInfo.isSymLink() || destinationInfo.isSymLink())
        return false;
    const bool sourceExists = QFileInfo::exists(source);
    const bool destinationExists = !destination.isEmpty() && QFileInfo::exists(destination);
    if ((sourceExists && digest(source) != hash) || (destinationExists && digest(destination) != hash)
        || (sourceExists && destinationExists)
        || (!sourceExists && !destinationExists && !destination.isEmpty() && !deleteOperation))
        return false;
    const bool committed = !sourceExists;
    const auto state = obj.value(committed ? QStringLiteral("after") : QStringLiteral("before")).toObject();
    if (!write(store, QJsonDocument(state).toJson()))
        return false;
    if (committed && deleteOperation && destinationExists && !QFile::remove(destination))
        return false;
    file.close();
    return QFile::remove(journal);
}

inline bool read(const QString &store, QJsonObject *root)
{
    if (QFileInfo(store).isSymLink())
        return false;
    QFile file(store);
    if (!file.exists()) {
        *root = {{QStringLiteral("markers"), QJsonArray{}},
                 {QStringLiteral("trackGroups"), QJsonObject{}}};
        return true;
    }
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QJsonParseError error;
    const auto doc = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || (!doc.isObject() && !doc.isArray()))
        return false;
    *root = doc.isArray() ? QJsonObject{{QStringLiteral("markers"), doc.array()}} : doc.object();
    return root->value(QStringLiteral("markers")).isArray()
        && (!root->contains(QStringLiteral("trackGroups")) || root->value(QStringLiteral("trackGroups")).isObject())
        && (!root->contains(QStringLiteral("archivedTracks")) || root->value(QStringLiteral("archivedTracks")).isObject());
}

// operation: 0 backup, 1 restore, 2 delete archived copy, 3 deletion commit.
inline bool operate(const QString &store, const QString &name, const QString &source,
                    const QString &destination, int operation, QString *error)
{
    auto fail = [&] { *error = QStringLiteral("Could not safely complete the track and linked marker operation; recovery may be required."); return false; };
    if (!recover(store))
        return fail();
    QJsonObject before;
    if (!read(store, &before))
        return fail();
    const auto existingGroups = before.value(QStringLiteral("trackGroups")).toObject();
    for (auto it = existingGroups.begin(); it != existingGroups.end(); ++it) {
        if (!it.value().isArray())
            return fail();
        for (const auto &category : it.value().toArray())
            if (!category.isString())
                return fail();
    }
    for (const auto &entry : before.value(QStringLiteral("markers")).toArray()) {
        if (!entry.isObject())
            return fail();
        const auto marker = entry.toObject();
        if ((marker.contains(QStringLiteral("trackFile")) && !marker.value(QStringLiteral("trackFile")).isString())
            || (marker.contains(QStringLiteral("waypoint")) && !marker.value(QStringLiteral("waypoint")).isDouble()))
            return fail();
    }
    const auto historyUndo = before.value(QStringLiteral("historyUndo"));
    if (!historyUndo.isUndefined() && !historyUndo.isObject())
        return fail();
    auto after = before;
    auto groups = before.value(QStringLiteral("trackGroups")).toObject();
    auto archives = before.value(QStringLiteral("archivedTracks")).toObject();
    auto entries = before.value(QStringLiteral("markers")).toArray();
    if (QFileInfo(source).isSymLink() || !QFileInfo(source).isFile())
        return fail();
    const QByteArray hash = digest(source);
    if (hash.isEmpty() || (!destination.isEmpty()
        && (QFileInfo::exists(destination) || QFileInfo(destination).isSymLink())))
        return fail();
    if (operation == 0) {
        if (archives.contains(name))
            return fail();
        QJsonArray saved, retained;
        QJsonArray savedUndo, retainedUndo;
        for (int i = 0; i < entries.size(); ++i) {
            if (!entries.at(i).isObject())
                return fail();
            const auto marker = entries.at(i).toObject();
            if (marker.value(QStringLiteral("trackFile")).toString() == name)
                saved.append(QJsonObject{{QStringLiteral("position"), i}, {QStringLiteral("marker"), marker}});
            else
                retained.append(marker);
        }
        if (groups.contains(name) || !saved.isEmpty()) {
            if (groups.contains(name) && !groups.value(name).isArray())
                return fail();
            const auto group = groups.contains(name) ? groups.value(name) : QJsonValue(QJsonValue::Null);
            if (group.isNull() && !saved.isEmpty())
                return fail();
            const auto undo = historyUndo.toObject();
            if (undo.contains(QStringLiteral("ids")) && !undo.value(QStringLiteral("ids")).isArray())
                return fail();
            for (const auto &undoEntry : undo.value(QStringLiteral("ids")).toArray()) {
                const auto id = undoEntry.isString() ? undoEntry.toString()
                    : undoEntry.toObject().value(QStringLiteral("id")).toString();
                bool linked = false;
                for (const auto &item : saved)
                    linked |= item.toObject().value(QStringLiteral("marker")).toObject()
                        .value(QStringLiteral("id")).toString() == id && !id.isEmpty();
                (linked ? savedUndo : retainedUndo).append(undoEntry);
            }
            auto activeUndo = undo;
            activeUndo.insert(QStringLiteral("ids"), retainedUndo);
            after.insert(QStringLiteral("historyUndo"), activeUndo);
            archives.insert(name, QJsonObject{{QStringLiteral("hash"), QString::fromLatin1(hash)},
                {QStringLiteral("group"), group}, {QStringLiteral("markers"), saved},
                {QStringLiteral("historyUndo"), savedUndo},
                {QStringLiteral("historyPosition"), undo.value(QStringLiteral("position"))}});
            groups.remove(name);
            entries = retained;
        }
    } else if (archives.contains(name)) {
        if (!archives.value(name).isObject())
            return fail();
        const auto archive = archives.value(name).toObject();
        if (archive.value(QStringLiteral("hash")).toString().toLatin1() != hash
            || !archive.value(QStringLiteral("markers")).isArray())
            return fail();
        if (operation == 1) {
            if (groups.contains(name))
                return fail();
            for (const auto &entry : entries)
                if (!entry.isObject() || entry.toObject().value(QStringLiteral("trackFile")).toString() == name)
                    return fail();
            const auto group = archive.value(QStringLiteral("group"));
            if (!group.isUndefined() && !group.isNull()) {
                if (!group.isArray())
                    return fail();
                groups.insert(name, group);
            }
            int previousPosition = -1;
            for (const auto &item : archive.value(QStringLiteral("markers")).toArray()) {
                const auto saved = item.toObject();
                if (!item.isObject() || !saved.value(QStringLiteral("position")).isDouble()
                    || !saved.value(QStringLiteral("marker")).isObject()
                    || saved.value(QStringLiteral("marker")).toObject().value(QStringLiteral("trackFile")).toString() != name)
                    return fail();
                const int position = saved.value(QStringLiteral("position")).toInt(-1);
                if (position < 0 || position <= previousPosition)
                    return fail();
                previousPosition = position;
                entries.insert(qMin(position, int(entries.size())),
                               saved.value(QStringLiteral("marker")));
            }
            if (archive.contains(QStringLiteral("historyUndo"))) {
                if (!archive.value(QStringLiteral("historyUndo")).isArray())
                    return fail();
                auto undo = historyUndo.toObject();
                if (undo.contains(QStringLiteral("ids")) && !undo.value(QStringLiteral("ids")).isArray())
                    return fail();
                auto ids = undo.value(QStringLiteral("ids")).toArray();
                if (ids.isEmpty() && !archive.value(QStringLiteral("historyUndo")).toArray().isEmpty())
                    undo.insert(QStringLiteral("position"), archive.value(QStringLiteral("historyPosition")));
                for (const auto &id : archive.value(QStringLiteral("historyUndo")).toArray())
                    ids.append(id);
                undo.insert(QStringLiteral("ids"), ids);
                after.insert(QStringLiteral("historyUndo"), undo);
            }
        }
        archives.remove(name);
    } else if (operation == 1) {
        // Never attach existing active-name metadata to an unrelated archive.
        if (groups.contains(name))
            return fail();
        for (const auto &entry : entries)
            if (entry.toObject().value(QStringLiteral("trackFile")).toString() == name)
                return fail();
    }
    after.insert(QStringLiteral("markers"), entries);
    after.insert(QStringLiteral("trackGroups"), groups);
    after.insert(QStringLiteral("archivedTracks"), archives);
    if (operation == 2) {
        // Deletion uses a reversible rename as its commit point. Recovery can
        // then distinguish a completed delete from a failed remove.
        const QString tombstone = source + QStringLiteral(".marker-delete");
        if (QFileInfo::exists(tombstone))
            return fail();
        return operate(store, name, source, tombstone, 3, error);
    }
    const auto journal = store + QStringLiteral(".gpx-journal");
    if (!QDir().mkpath(QFileInfo(store).absolutePath())
        || !write(journal, QJsonDocument(QJsonObject{{QStringLiteral("source"), source},
            {QStringLiteral("destination"), destination}, {QStringLiteral("hash"), QString::fromLatin1(hash)},
            {QStringLiteral("before"), before}, {QStringLiteral("after"), after},
            {QStringLiteral("delete"), operation == 3}}).toJson()))
        return fail();
    QFile track(source);
    if (!track.rename(destination)) {
        QFile::remove(journal);
        return fail();
    }
    if (!write(store, QJsonDocument(after).toJson()))
        return fail(); // The journal recovers the committed move on restart.
    if (operation == 3 && !QFile::remove(destination))
        return fail();
    if (!QFile::remove(journal))
        return fail();
    return true;
}

}
