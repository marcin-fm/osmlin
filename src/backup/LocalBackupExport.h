#pragma once

#include <QString>
#include <QStringList>
#include <QUrl>

#include <functional>

class ApplicationProfiles;
class Favorites;
class RoutePlanner;
class SearchHistory;
class Tracks;

// Owns one local archive transaction. Completion is delivered synchronously,
// before the transaction's staging and publication resources are destroyed.
class LocalBackupExport
{
public:
    struct Result {
        QString error;
        QString message;
    };
    struct Dependencies {
        Favorites &favorites;
        Tracks &tracks;
        ApplicationProfiles *const &profiles;
        SearchHistory *const &searchHistory;
        SearchHistory *const &navigationHistory;
        RoutePlanner *const &routePlanner;
        const QString &styleDirectory;
        const QString &mapDirectory;
        const QString &metadataFile;
    };
    using Completion = std::function<bool(const Result &)>;

    LocalBackupExport(Dependencies dependencies, Completion completion);
    bool exportSelected(const QUrl &destination, bool favorites, bool tracks, bool smartFolders,
                        bool profile, bool searchHistory, bool styles, bool maps, bool avoidedRoads,
                        bool navigationHistory);
    bool exportTracks(const QStringList &files, const QUrl &destination);

private:
    struct ArchiveStaging;
    bool writeArchive(const QStringList &files, bool favorites, bool smartFolders, bool profile,
                      bool searchHistory, bool styles, bool maps, bool avoidedRoads,
                      bool navigationHistory, const QUrl &destination);
    bool finish(const QString &error, const QString &message = {});

    Dependencies m_dependencies;
    Completion m_completion;
};
