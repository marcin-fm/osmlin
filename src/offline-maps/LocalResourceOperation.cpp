#include <OsmAndCore/QtExtensions.h>

#include "LocalResourceOperation.h"
#include "places/LinkedGpxArchive.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace {
QString message(const char *text)
{
    return QCoreApplication::translate("MapDownloads", text);
}
}

QString LocalResourceOperation::journalPreflight(const Request &request)
{
    const auto journal = QDir(request.directory).filePath(QStringLiteral("../markers.json.gpx-journal"));
    if (request.type == MapCatalog::Type::Gpx
        && (QFileInfo::exists(journal) || QFileInfo(journal).isSymLink()))
        return message(QT_TRANSLATE_NOOP("MapDownloads", "Could not recover linked map markers; the track was not changed."));
    return {};
}

LocalResourceOperation::Result LocalResourceOperation::execute(const Request &request)
{
    const auto &name = request.name;
    const auto operation = request.operation;
    const bool backedUp = request.backedUp;
    const QDir directory(request.directory);
    if (!backedUp && operation == Delete && request.type == MapCatalog::Type::Gpx) {
        QFile markers(directory.filePath(QStringLiteral("../markers.json")));
        if (markers.exists()) {
            if (!markers.open(QIODevice::ReadOnly))
                return {message(QT_TRANSLATE_NOOP("MapDownloads", "Could not check linked map markers; the track was not changed."))};
            QJsonParseError parseError;
            const auto document = QJsonDocument::fromJson(markers.readAll(), &parseError);
            if (parseError.error != QJsonParseError::NoError || (!document.isObject() && !document.isArray()))
                return {message(QT_TRANSLATE_NOOP("MapDownloads", "Could not check linked map markers; the track was not changed."))};
            const auto root = document.object();
            if (document.isObject() && (!root.value(QStringLiteral("markers")).isArray()
                || (root.contains(QStringLiteral("trackGroups"))
                    && !root.value(QStringLiteral("trackGroups")).isObject())))
                return {message(QT_TRANSLATE_NOOP("MapDownloads", "Could not check linked map markers; the track was not changed."))};
            if (root.value(QStringLiteral("trackGroups")).toObject().contains(name))
                return {message(QT_TRANSLATE_NOOP("MapDownloads", "Disable linked waypoint markers before moving or deleting this track."))};
            const auto entries = document.isArray() ? document.array() : root.value(QStringLiteral("markers")).toArray();
            for (const auto &entry : entries)
                if (entry.toObject().value(QStringLiteral("trackFile")).toString() == name)
                    return {message(QT_TRANSLATE_NOOP("MapDownloads", "Disable linked waypoint markers before moving or deleting this track."))};
        }
    }
    const QFileInfo backupDir(directory.filePath(QStringLiteral("backup")));
    const auto &activePath = request.activePath;
    const auto backupPath = QDir(backupDir.absoluteFilePath()).filePath(name);
    QFile file(backedUp ? backupPath : activePath);
    const auto destination = backedUp ? activePath : backupPath;
    if (request.type == MapCatalog::Type::Gpx
        && QFileInfo(QFileInfo(activePath).absolutePath()).isSymLink())
        return {message(QT_TRANSLATE_NOOP("MapDownloads", "The tracks folder must not be a symbolic link."))};
    if (backupDir.isSymLink() && (backedUp || operation == Backup))
        return {message(QT_TRANSLATE_NOOP("MapDownloads", "The map backup folder must not be a symbolic link."))};
    if (operation == Backup && !directory.mkpath(QStringLiteral("backup")))
        return {message(QT_TRANSLATE_NOOP("MapDownloads", "Could not create the map backup folder."))};
    if (operation == Restore && !QDir().mkpath(QFileInfo(activePath).absolutePath()))
        return {message(QT_TRANSLATE_NOOP("MapDownloads", "Could not create the resource directory."))};
    if (request.type == MapCatalog::Type::Gpx && (operation != Delete || backedUp)) {
        if (QFileInfo::exists(directory.filePath(QStringLiteral("../markers.json.history-journal"))))
            return {message(QT_TRANSLATE_NOOP("MapDownloads", "Could not check linked map markers; the track was not changed."))};
        QString error;
        const auto store = directory.filePath(QStringLiteral("../markers.json"));
        if (!LinkedGpxArchive::operate(store, name, file.fileName(),
                                       operation == Delete ? QString() : destination,
                                       operation == Backup ? 0 : operation == Restore ? 1 : 2, &error)) {
            if (QFileInfo::exists(store + QStringLiteral(".gpx-journal"))
                && !QFileInfo::exists(file.fileName())) {
                return {error, LinkedGpxArchive::recover(store) ? Recovered : MetadataOnly};
            }
            return {error};
        }
        return {};
    }
    if (!(operation == Delete ? file.remove() : file.rename(destination)))
        return {file.errorString()};
    return {};
}
