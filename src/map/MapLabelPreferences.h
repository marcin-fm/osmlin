#pragma once

#include <QVariantList>

namespace OsmAnd {
class MapPresentationEnvironment;
}
class QSettings;

struct MapLabelPreferences {
    QString language;
    bool transliterate = false;
    bool showLocal = false;

    static constexpr int DetailedMapZoom = 9;
    static QVariantList languages();
    static bool supports(const QString &language);
    static QString languageName(const QString &language);
    static MapLabelPreferences load(QSettings &settings, const QString &profile, bool &transliterationConfigured);

    bool operator==(const MapLabelPreferences &other) const;
    void save(QSettings &settings, const QString &profile) const;
    void applyTo(OsmAnd::MapPresentationEnvironment &environment, int zoom,
                 const QString &applicationLanguage) const;
};
