#pragma once

#include "map/elevation/MapTerrainView.h"
#include "map/MapLabelPreferences.h"
#include "map/MapStyles.h"
#include "map/appearance/MapAppearance.h"
#include "map/coordinate-grid/CoordinateGrid.h"
#include "map/poi/PoiOverlayConfiguration.h"
#include "routing/rendering/RouteLayers.h"
#include <QGeoCoordinate>
#include <QLightSensor>
#include <QTimer>

namespace OsmAnd { class IMapStyle; }

// Owns the visual preferences of the map item. The renderer reads them at synchronization.
class MapAppearanceView : public MapTerrainView
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(Palette palette READ palette WRITE setPalette NOTIFY paletteChanged FINAL)
    Q_PROPERTY(bool nightColors READ nightColors NOTIFY nightColorsChanged FINAL)
    Q_PROPERTY(bool lightSensorAvailable READ lightSensorAvailable NOTIFY lightSensorAvailabilityChanged FINAL)
    Q_PROPERTY(QVariantList mapStyles READ mapStyles NOTIFY mapStylesChanged FINAL)
    Q_PROPERTY(QString mapStyleError READ mapStyleError NOTIFY mapStyleErrorChanged FINAL)
    Q_PROPERTY(QString mapStyle READ mapStyle NOTIFY mapAppearanceChanged FINAL)
    Q_PROPERTY(int mapMagnifier READ mapMagnifier NOTIFY mapAppearanceChanged FINAL)
    Q_PROPERTY(int mapTextScale READ mapTextScale NOTIFY mapAppearanceChanged FINAL)
    Q_PROPERTY(QVariantList routeLayerChoices READ routeLayerChoices NOTIFY routeLayerChoicesChanged FINAL)
    Q_PROPERTY(QVariantList routeClassChoices READ routeClassChoices NOTIFY routeLayerChoicesChanged FINAL)
    Q_PROPERTY(QVariantMap routeLayerSettings READ routeLayerSettings NOTIFY routeLayerSettingsChanged FINAL)
    Q_PROPERTY(QVariantMap renderAttributeGroups READ renderAttributeGroups NOTIFY renderAttributeGroupsChanged FINAL)
    Q_PROPERTY(QVariantMap renderAttributes READ renderAttributes NOTIFY renderAttributesChanged FINAL)
    Q_PROPERTY(QString mapLabelLanguage READ mapLabelLanguage NOTIFY mapLabelPreferencesChanged FINAL)
    Q_PROPERTY(QString mapLabelLanguageName READ mapLabelLanguageName NOTIFY mapLabelPreferencesChanged FINAL)
    Q_PROPERTY(bool transliterateMapLabels READ transliterateMapLabels NOTIFY mapLabelPreferencesChanged FINAL)
    Q_PROPERTY(bool transliterationConfigured READ transliterationConfigured NOTIFY mapLabelPreferencesChanged FINAL)
    Q_PROPERTY(bool showLocalMapLabels READ showLocalMapLabels NOTIFY mapLabelPreferencesChanged FINAL)
    Q_PROPERTY(QVariantList mapLabelLanguages READ mapLabelLanguages CONSTANT FINAL)
    Q_PROPERTY(QVariantList coordinateGridFormats READ coordinateGridFormats NOTIFY coordinateGridChanged FINAL)
    Q_PROPERTY(bool coordinateGridEnabled READ coordinateGridEnabled NOTIFY coordinateGridChanged FINAL)
    Q_PROPERTY(QString coordinateGridFormat READ coordinateGridFormat NOTIFY coordinateGridChanged FINAL)
    Q_PROPERTY(int coordinateGridMinimum READ coordinateGridMinimum NOTIFY coordinateGridChanged FINAL)
    Q_PROPERTY(int coordinateGridMaximum READ coordinateGridMaximum NOTIFY coordinateGridChanged FINAL)
    Q_PROPERTY(bool coordinateGridCentered READ coordinateGridCentered NOTIFY coordinateGridChanged FINAL)
    Q_PROPERTY(QColor coordinateGridDayColor READ coordinateGridDayColor NOTIFY coordinateGridChanged FINAL)
    Q_PROPERTY(QColor coordinateGridNightColor READ coordinateGridNightColor NOTIFY coordinateGridChanged FINAL)
    Q_PROPERTY(QStringList renderOptions READ renderOptions WRITE setRenderOptions NOTIFY renderOptionsChanged FINAL)
    Q_PROPERTY(QStringList poiCategories READ poiCategories WRITE setPoiCategories NOTIFY poiCategoriesChanged FINAL)
    Q_PROPERTY(QStringList poiFilters READ poiFilters WRITE setPoiFilters NOTIFY poiFiltersChanged FINAL)
    Q_PROPERTY(bool showPoiLabels READ showPoiLabels WRITE setShowPoiLabels NOTIFY showPoiLabelsChanged FINAL)
    Q_PROPERTY(bool showTransport READ showTransport WRITE setShowTransport NOTIFY showTransportChanged FINAL)
    Q_PROPERTY(bool showWikipedia READ showWikipedia WRITE setShowWikipedia NOTIFY showWikipediaChanged FINAL)
    Q_PROPERTY(QStringList wikipediaLanguages READ wikipediaLanguages WRITE setWikipediaLanguages NOTIFY wikipediaLanguagesChanged FINAL)
    Q_PROPERTY(bool wikipediaEnabled READ wikipediaEnabled WRITE setWikipediaEnabled NOTIFY wikipediaEnabledChanged FINAL)
public:
    explicit MapAppearanceView(QQuickItem *parent);

    enum Palette { Day, Night, AppTheme, Automatic, LightSensor };
    Q_ENUM(Palette)
    Palette palette() const;
    void setPalette(Palette palette);
    Q_INVOKABLE void toggleDayNight();
    Q_INVOKABLE void previewMapMode(int mode);
    Q_INVOKABLE void endMapModePreview();
    bool nightColors() const { return m_night; }
    bool lightSensorAvailable() const { return !QLightSensor::defaultSensorForType(QLightSensor::sensorType).isEmpty(); }
    QVariantList mapStyles() const { return m_styles.choices(); }
    QString mapStyleError() const { return m_mapStyleError; }
    void setMapStyleDirectory(const QString &directory);
    bool setPluginMapStyles(const QString &owner, const QMap<QString, QByteArray> &files, QString &error);
    bool validatePluginMapStyles(const QString &owner, const QMap<QString, QByteArray> &files, QString &error) const;
    Q_INVOKABLE QString importMapStyle(const QUrl &file);
    Q_INVOKABLE bool isExternalMapStyle(const QString &id) const;
    Q_INVOKABLE bool removeMapStyle(const QString &id);
    QString mapStyle() const { return m_appearance.committed().style; }
    int mapMagnifier() const { return m_appearance.committed().magnifier; }
    int mapTextScale() const { return m_appearance.committed().textScale; }
    Q_INVOKABLE bool setMapAppearance(const QString &style, int magnifier, int textScale);
    Q_INVOKABLE bool previewMapAppearance(const QString &style, int magnifier, int textScale);
    Q_INVOKABLE void endMapAppearancePreview();
    QString mapLabelLanguage() const { return m_labels.language; }
    QString mapLabelLanguageName() const { return MapLabelPreferences::languageName(m_labels.language); }
    bool transliterateMapLabels() const { return m_labels.transliterate; }
    bool transliterationConfigured() const { return m_transliterationConfigured; }
    bool showLocalMapLabels() const { return m_labels.showLocal; }
    QVariantList mapLabelLanguages() const { return MapLabelPreferences::languages(); }
    Q_INVOKABLE bool setMapLabelPreferences(const QString &language, bool transliterate, bool showLocal);
    void restoreMapLabelPreferences(const MapLabelPreferences &labels, bool transliterationConfigured);
    QVariantList routeLayerChoices() const;
    QVariantList routeClassChoices() const;
    QVariantMap routeLayerSettings() const { return m_routeLayers.settings(); }
    void restoreRouteLayers(const QVariantMap &settings);
    Q_INVOKABLE bool setRouteLayerEnabled(const QString &id, bool enabled);
    Q_INVOKABLE bool setRouteLayerOption(const QString &id, const QString &value);
    Q_INVOKABLE bool setRouteClassEnabled(const QString &id, bool enabled);
    QVariantList coordinateGridFormats() const;
    Q_INVOKABLE QVariantList searchProjectedGridFormats(const QString &query) const;
    bool coordinateGridEnabled() const { return m_grid.enabled; }
    QString coordinateGridFormat() const { return m_grid.format; }
    int coordinateGridMinimum() const { return m_grid.minZoom; }
    int coordinateGridMaximum() const { return m_grid.maxZoom; }
    bool coordinateGridCentered() const { return m_grid.centered; }
    QColor coordinateGridDayColor() const { return m_grid.dayColor; }
    QColor coordinateGridNightColor() const { return m_grid.nightColor; }
    Q_INVOKABLE bool setCoordinateGrid(bool enabled, const QString &format, int minZoom, int maxZoom,
                                       bool centered, const QColor &dayColor, const QColor &nightColor);
    QStringList renderOptions() const;
    void setRenderOptions(const QStringList &options);
    Q_INVOKABLE void setRenderOption(const QString &attribute, bool enabled);
    QVariantMap renderAttributeGroups() const;
    QVariantMap renderAttributes() const;
    QVariantMap renderAttributeOverrides() const { return m_renderAttributes; }
    void restoreRenderAttributes(const QVariantMap &attributes);
    Q_INVOKABLE bool setRenderAttribute(const QString &id, const QString &value);
    QStringList poiCategories() const;
    void setPoiCategories(const QStringList &categories);
    Q_INVOKABLE void setPoiCategory(const QString &category, bool enabled);
    QStringList poiFilters() const { return m_poiOverlay.filters(); }
    void setPoiFilters(const QStringList &filters);
    Q_INVOKABLE void setPoiFilter(const QString &filter, bool enabled);
    bool showPoiLabels() const { return m_poiOverlay.showLabels(); }
    void setShowPoiLabels(bool show);
    bool showTransport() const { return m_showTransport; }
    void setShowTransport(bool show);
    bool showWikipedia() const;
    void setShowWikipedia(bool show);
    QStringList wikipediaLanguages() const;
    void setWikipediaLanguages(QStringList languages);
    Q_INVOKABLE QVariantList wikipediaLanguageOptions() const;
    bool wikipediaEnabled() const;
    void setWikipediaEnabled(bool enabled);

signals:
    void paletteChanged();
    void nightColorsChanged();
    void lightSensorAvailabilityChanged();
    void mapAppearanceChanged();
    void routeLayerChoicesChanged();
    void routeLayerSettingsChanged();
    void routeLayerSettingsApplied();
    void mapLabelPreferencesChanged();
    void mapLabelPreferencesApplied();
    void coordinateGridChanged();
    void mapStylesChanged();
    void mapStyleErrorChanged();
    void renderOptionsChanged();
    void renderAttributeGroupsChanged();
    void renderAttributesChanged();
    void renderAttributesApplied();
    void poiCategoriesChanged();
    void poiFiltersChanged();
    void showPoiLabelsChanged();
    void showTransportChanged();
    void showWikipediaChanged();
    void wikipediaLanguagesChanged();
    void wikipediaEnabledChanged();

protected:
    void initializePalette();
    virtual QGeoCoordinate paletteCoordinate() const { return {}; }
    void invalidatePoiFilters() { m_poiOverlay.invalidateFilters(); }
    bool hasSelectableOverlays() const;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void refreshPalette();
    Palette effectivePalette() const { return m_previewPalette < 0 ? m_palette : Palette(m_previewPalette); }

private:
    friend class MapViewRenderer;
    friend class PoiFilterTest;
    void updatePaletteMode();
    void readAmbientLight();
    void setMapStyleError(QString error);
    MapAppearancePreferences m_appearance;
    MapLabelPreferences m_labels;
    void setRouteLayers(const RouteLayers &layers);
    RouteLayers m_routeLayers;
    bool m_transliterationConfigured = false;
    MapViewPrivate::CoordinateGrid m_grid;
    MapStyles m_styles;
    std::shared_ptr<const OsmAnd::IMapStyle> resolvedStyle() const;
    mutable QString m_attributeGroupsStyle;
    mutable QVariantMap m_attributeGroups;
    QString m_mapStyleError;
    Palette m_palette = Day;
    int m_previewPalette = -1;
    QTimer m_paletteTimer;
    QLightSensor m_lightSensor;
    AmbientLightPolicy m_ambientLight;
    QStringList m_renderOptions;
    QVariantMap m_renderAttributes;
    PoiOverlayConfiguration m_poiOverlay;
    bool m_showTransport = true;
    bool m_night = false;
};
