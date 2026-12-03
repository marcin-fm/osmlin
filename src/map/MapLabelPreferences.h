#pragma once

#include <QVariantList>

namespace OsmAnd {
class MapPresentationEnvironment;
}

struct MapLabelPreferences {
    QString language;
    bool transliterate = false;
    bool showLocal = false;

    static constexpr int DetailedMapZoom = 9;
    static QVariantList languages();
    static bool supports(const QString &language);
    static QString languageName(const QString &language);

    bool operator==(const MapLabelPreferences &other) const;
    void applyTo(OsmAnd::MapPresentationEnvironment &environment, int zoom,
                 const QString &applicationLanguage) const;
};
