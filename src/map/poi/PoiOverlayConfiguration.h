#pragma once

#include "search/filters/PoiQuery.h"

class MapSearch;

// GUI-thread selection and the value copied to the renderer during synchronize.
class PoiOverlayConfiguration
{
public:
    struct Snapshot {
        QStringList categories;
        QStringList languages;
        QList<PoiQuery> queries;
        quint64 filterRevision = 0;
        bool showLabels = false;
    };

    const QStringList &categories() const { return m_categories; }
    const QStringList &filters() const { return m_filters; }
    bool showLabels() const { return m_showLabels; }
    bool showWikipedia() const { return m_showWikipedia; }
    bool wikipediaEnabled() const { return m_wikipediaEnabled; }
    const QStringList &languages() const { return m_languages; }

    bool setCategories(QStringList categories);
    bool setFilters(QStringList filters);
    bool setShowLabels(bool show);
    bool setShowWikipedia(bool show);
    bool setWikipediaEnabled(bool enabled);
    bool setLanguages(QStringList languages);
    void invalidateFilters() { ++m_filterRevision; }
    bool synchronize(Snapshot &snapshot, const MapSearch &search) const;

private:
    QStringList m_categories;
    QStringList m_filters;
    QStringList m_languages;
    quint64 m_filterRevision = 0;
    bool m_showLabels = false;
    bool m_showWikipedia = false;
    bool m_wikipediaEnabled = true;
};
