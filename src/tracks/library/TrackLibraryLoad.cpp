#include <OsmAndCore/QtExtensions.h>

#include "GpxTrackLoader.h"
#include "tracks/TrackFilter.h"
#include "tracks/appearance/TrackAppearancePolicy.h"
#include "tracks/appearance/TrackPathName.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>

using TrackPathName::childPath;
using TrackPathName::validPathName;

struct Tracks::SavedSelection {
    enum Origin { Startup, Download };

    static QSet<QString> paths(const QVariant &value)
    {
        const auto files = value.toStringList();
        return {files.cbegin(), files.cend()};
    }

    explicit SavedSelection(const QSettings &settings)
        : hidden(paths(settings.value(QStringLiteral("hidden")))),
          joined(paths(settings.value(QStringLiteral("joinedSegments")))),
          appearance(settings.value(QStringLiteral("appearance")).toMap()),
          splits(settings.value(QStringLiteral("splits")).toMap()),
          gpsFilters(settings.value(QStringLiteral("gpsFilters")).toMap())
    {}

    Track load(const QString &path, const QString &file, Origin origin) const
    {
        auto track = GpxTrackLoader::load(path, nullptr, nullptr, nullptr, joined.contains(file));
        track.file = file;
        track.shown = !hidden.contains(file);
        // Startup overlays imported GPX styling. New downloads use only saved styling.
        if (origin == Download)
            track.appearance.clear();
        track.appearance.insert(appearance.value(file).toMap());
        const auto options = splits.value(file).toMap();
        track.splitOverride = TrackAppearancePolicy::validatedSplit(
            options.value(QStringLiteral("type")).toString(), options.value(QStringLiteral("interval")).toDouble());
        const auto filter = gpsFilters.value(file).toMap();
        if (filter.isEmpty() || TrackFilter::parseOptions(filter))
            track.gpsFilter = filter;
        return track;
    }

    QSet<QString> hidden;
    QSet<QString> joined;
    QVariantMap appearance;
    QVariantMap splits;
    QVariantMap gpsFilters;
};

void Tracks::loadLibrary()
{
    const QDir folder(m_directory);
    const QSettings selection(folder.filePath(QStringLiteral("selection.ini")), QSettings::IniFormat);
    loadSortSettings(selection);
    const SavedSelection saved(selection);
    QStringList directories{QString()};
    if (!QFileInfo(folder.absolutePath()).isSymLink()) {
        for (qsizetype index = 0; index < directories.size(); ++index) {
            const auto relative = directories.at(index);
            const QDir current(folder.filePath(relative));
            for (const auto &name : current.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
                if (validPathName(name))
                    directories.append(childPath(relative, name));
            }
            for (const auto &name : current.entryList({QStringLiteral("*.gpx")}, QDir::Files | QDir::NoSymLinks,
                                                       QDir::Name)) {
                const auto file = childPath(relative, name);
                auto track = saved.load(folder.filePath(file), file, SavedSelection::Startup);
                if (hasContent(track))
                    m_tracks.append(std::move(track));
            }
        }
    }
    m_folders = directories.mid(1);
}

void Tracks::refreshDownloadedTrack(const QUrl &file)
{
    if (!file.isLocalFile())
        return;
    const QFileInfo target(file.toLocalFile());
    if (target.absolutePath() != QDir(m_directory).absolutePath()
        || !target.fileName().endsWith(QLatin1String(".gpx"), Qt::CaseInsensitive))
        return;
    const auto name = target.fileName();
    const int row = rowForFile(name);
    if (!target.isFile()) {
        if (row >= 0) {
            const auto backedUp = QFileInfo(QDir(m_directory).filePath(
                QStringLiteral("../maps/backup/") + name)).isFile();
            if (backedUp) {
                removeLibraryRow(row);
            } else {
                removeEntry(row);
            }
            emit visibilityChanged();
            emit waypointsChanged();
        }
        return;
    }
    if (row < 0) {
        const QSettings selection(QDir(m_directory).filePath(QStringLiteral("selection.ini")), QSettings::IniFormat);
        auto track = SavedSelection(selection).load(target.absoluteFilePath(), name, SavedSelection::Download);
        if (hasContent(track))
            addTrack(std::move(track));
        return;
    }

    // This notification represents a download published at the same path,
    // not an ordinary edit. Existing handles must not act on the replacement,
    // even if its contents cannot be loaded.
    m_tracks[row].identity = QUuid::createUuid();
    auto track = GpxTrackLoader::load(target.absoluteFilePath(), nullptr, nullptr, nullptr,
                                      m_tracks.at(row).joinSegments);
    if (!hasContent(track)) {
        // The old handle is invalid even though the previous content remains.
        // Notify after loading, with no row-dependent work after the signal.
        emit dataChanged(index(row), index(row));
        return;
    }
    m_tracks[row].replaceContent(std::move(track));
    emit dataChanged(index(row), index(row));
    emit visibilityChanged();
    emit waypointsChanged();
}
