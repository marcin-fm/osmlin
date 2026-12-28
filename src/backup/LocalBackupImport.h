#pragma once

#include <QString>
#include <QUrl>

#include <functional>

class ApplicationProfiles;
class Favorites;
class RoutePlanner;
class SearchHistory;
class Tracks;

class LocalBackupImport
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

    LocalBackupImport(Dependencies dependencies, Completion completion);
    bool importSelected(const QUrl &source, bool favorites, bool tracks, bool smartFolders,
                        bool profiles, bool searchHistory, bool styles, bool maps, bool avoidedRoads,
                        bool navigationHistory, const std::function<bool(const QString &)> &validFileName);

private:
    struct RestorePlan;
    struct HistoryRestore;
    bool restore(RestorePlan &plan);
    bool finish(const QString &error, const QString &message = {});

    Dependencies m_dependencies;
    Completion m_completion;
};
