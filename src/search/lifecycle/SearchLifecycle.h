#pragma once

#include "search/MapSearch.h"

#include <QFutureWatcher>
#include <QTimer>

// Owns the queued and running search, including synchronous publication.
class SearchLifecycle
{
public:
    explicit SearchLifecycle(MapSearch &search);
    ~SearchLifecycle();

    void queue(bool openingLastCity = false, bool preserveResults = false);
    void originChanged(const MapSearch::Origin &previous, const MapSearch::Origin &current);
    bool busy() const { return m_busy; }
    bool openingLastCity() const { return m_openingLastCity; }

private:
    friend class MapViewTest;
    friend class SearchReplacementTest;
    friend class StartupSearchScenariosTest;
    void start();
    void finish();
    void setBusy(bool busy);

    MapSearch &m_search;
    QTimer m_debounce;
    QFutureWatcher<QList<MapSearch::Result>> m_worker;
    std::shared_ptr<OsmAnd::SimpleQueryController> m_controller;
    MapSearch::Origin m_runningOrigin;
    bool m_openingLastCity = false;
    bool m_queued = false;
    quint64 m_queryGeneration = 0;
    bool m_busy = false;
};
