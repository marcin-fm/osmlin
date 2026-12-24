#pragma once

#include "../MapSearch.h"

#include <QMap>

class Favorites;
class PoiFilterStore;
class PluginPoiFilters;

// Builds synchronous, map-independent rows from a coherent view of search
// inputs. SearchLifecycle remains responsible for async work and publication.
class LocalSearchResults
{
public:
    struct Snapshot {
        QString query;
        MapSearch::AddressMode addressMode = MapSearch::Everywhere;
        QString category;
        std::optional<QString> favoriteGroup;
        const PoiFilterStore &filters;
        const PluginPoiFilters &pluginFilters;
        const Favorites *favorites = nullptr;
        QString poiCategoryDetail;
        QString favoritesTitle;
        QString favoriteGroupDetail;
    };

    static QList<MapSearch::Result> build(const Snapshot &snapshot);
    static QList<MapSearch::Result> assemble(const Snapshot &snapshot,
                                             QList<MapSearch::Result> remoteResults);

private:
    static QList<MapSearch::Result> favoriteResults(const Snapshot &snapshot);
};
