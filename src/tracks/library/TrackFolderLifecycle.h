#pragma once

#include "tracks/Tracks.h"

class QDir;

// Owns physical folder paths, inventory and per-folder sort transactions.
// Track rows and their notifications remain owned by the library model.
class TrackFolderLifecycle
{
public:
    struct Dependencies {
        std::function<void(const QString &)> setError;
        std::function<QString()> error;
        std::function<void()> saveSettings;
        std::function<QString()> saveSortSettings;
        std::function<void(const QString &)> finishSortSettings;
        std::function<bool()> ownerAlive;
        std::function<void(int)> removeEntry;
        std::function<void(const QMap<QString, QString> &)> publishRelocation;
        std::function<void()> publishFolders;
        std::function<void()> publishSortMode;
        std::function<void()> publishVisibility;
    };

    TrackFolderLifecycle(const QString &directory, QList<Tracks::Track> &tracks,
                         std::optional<QHash<QString, int>> &rowsByFile,
                         Dependencies dependencies);

    QString path(const QString &folder) const;
    QString managedFilePath(const QString &file) const;
    QStringList folders() const;
    void discover(const std::function<void(const QString &, const QDir &)> &visit);
    void loadSortSettings(const QSettings &selection);
    void writeSortSettings(QSettings &selection) const;
    Tracks::SortMode sortMode(const QString &folder) const;
    bool setSortMode(const QString &folder, Tracks::SortMode mode);
    bool setSubfolderSortMode(const QString &folder, Tracks::SortMode mode);
    bool create(const QString &parent, const QString &name);
    bool ensure(const QString &folder, QStringList &created);
    bool removeEmpty(const QString &folder);
    bool rename(const QString &folder, const QString &name);
    bool move(const QString &folder, const QString &destination);
    bool remove(const QString &folder);

private:
    bool relocate(const QString &folder, const QString &parent, const QString &name);
    bool commitSortModes(const QMap<QString, Tracks::SortMode> &saved);

    QString m_directory;
    QList<Tracks::Track> &m_tracks;
    std::optional<QHash<QString, int>> &m_rowsByFile;
    Dependencies m_dependencies;
    QStringList m_folders;
    QMap<QString, Tracks::SortMode> m_sortModes;
};
