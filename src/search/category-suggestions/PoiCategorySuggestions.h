#pragma once

#include "search/filters/PoiCatalog.h"

#include <QStringList>
#include <QVector>

class PoiCategorySuggestions
{
public:
    struct Candidate {
        QString rawKey;
        QString id;
        QString title;
        QStringList names;
    };

    struct Suggestion {
        QString id;
        QString title;
    };

    static QVector<Candidate> catalogCandidates(const PoiCatalog &catalog, const QLocale &locale);
    static QVector<Suggestion> matching(const QVector<Candidate> &candidates, const QString &query);
};
