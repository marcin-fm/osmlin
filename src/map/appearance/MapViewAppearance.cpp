#include <OsmAndCore/QtExtensions.h>

#include "MapAppearanceView.h"
#include <OsmAndCore/Map/MapStylesCollection.h>
#include <OsmAndCore/Map/ResolvedMapStyle.h>
#include <QGuiApplication>
#include <QStyleHints>
#include "map/MapRenderAttributes.h"
#include "desktop/EffectiveColorScheme.h"
#include "astronomy/SunriseSunset.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDynamicPropertyChangeEvent>
#include <QLightSensor>

#include <utility>

MapAppearanceView::MapAppearanceView(QQuickItem *parent) : MapTerrainView(parent)
{
    connect(this, &MapAppearanceView::mapAppearanceChanged, this, &MapAppearanceView::routeLayerChoicesChanged);
    connect(this, &MapAppearanceView::mapStylesChanged, this, &MapAppearanceView::routeLayerChoicesChanged);
    connect(this, &MapAppearanceView::mapAppearanceChanged, this, &MapAppearanceView::renderAttributeGroupsChanged);
    connect(this, &MapAppearanceView::mapStylesChanged, this, [this] {
        m_attributeGroupsStyle.clear();
        emit renderAttributeGroupsChanged();
    });
}

void MapAppearanceView::initializePalette()
{
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &MapAppearanceView::refreshPalette);
    qApp->installEventFilter(this);
    m_paletteTimer.setInterval(60000);
    connect(&m_paletteTimer, &QTimer::timeout, this, &MapAppearanceView::refreshPalette);
    connect(&m_lightSensor, &QLightSensor::readingChanged, this, &MapAppearanceView::readAmbientLight);
    connect(&m_lightSensor, &QLightSensor::availableSensorsChanged, this, [this] {
        if (effectivePalette() == LightSensor && !m_lightSensor.isActive() && lightSensorAvailable())
            m_lightSensor.start();
        emit lightSensorAvailabilityChanged();
    });
}

MapAppearanceView::Palette MapAppearanceView::palette() const
{
    return m_palette;
}

void MapAppearanceView::setPalette(Palette palette)
{
    if (m_palette == palette || palette < Day || palette > LightSensor)
        return;
    m_palette = palette;
    updatePaletteMode();
    emit paletteChanged();
}

void MapAppearanceView::toggleDayNight()
{
    setPalette(m_night ? Day : Night);
}

void MapAppearanceView::previewMapMode(int mode)
{
    if (mode < Day || mode > LightSensor || m_previewPalette == mode)
        return;
    m_previewPalette = mode;
    updatePaletteMode();
}

void MapAppearanceView::endMapModePreview()
{
    if (m_previewPalette < 0)
        return;
    m_previewPalette = -1;
    updatePaletteMode();
}

void MapAppearanceView::updatePaletteMode()
{
    const auto palette = effectivePalette();
    if (palette == Automatic)
        m_paletteTimer.start();
    else
        m_paletteTimer.stop();
    if (palette == LightSensor && lightSensorAvailable()) {
        m_ambientLight.enter();
        m_lightSensor.start();
    } else {
        m_lightSensor.stop();
        m_ambientLight.exit();
    }
    refreshPalette();
}

bool MapAppearanceView::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == qApp && event->type() == QEvent::DynamicPropertyChange
        && static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == EffectiveColorScheme::propertyName)
        refreshPalette();
    return QQuickFramebufferObject::eventFilter(watched, event);
}

void MapAppearanceView::refreshPalette()
{
    const auto palette = effectivePalette();
    bool night = palette == Night
        || (palette == LightSensor && m_ambientLight.night())
        || (palette == AppTheme && EffectiveColorScheme::current() == Qt::ColorScheme::Dark);
    if (palette == Automatic) {
        const auto coordinate = paletteCoordinate();
        night = !SunriseSunset::isDaytime(coordinate, QDateTime::currentDateTimeUtc()).value_or(true);
    }
    if (m_night == night)
        return;
    m_night = night;
    emit nightColorsChanged();
    update();
}

void MapAppearanceView::readAmbientLight()
{
    if (effectivePalette() != LightSensor || !m_lightSensor.reading())
        return;
    if (m_ambientLight.read(m_lightSensor.reading()->lux(), AmbientLightPolicy::Clock::now()))
        refreshPalette();
}

QStringList MapAppearanceView::renderOptions() const
{
    return m_renderOptions;
}

void MapAppearanceView::setRenderOptions(const QStringList &options)
{
    auto attributes = MapRenderAttributes::normalizeOptions(options);
    if (m_renderOptions == attributes)
        return;
    m_renderOptions = std::move(attributes);
    emit renderOptionsChanged();
    emit renderAttributesChanged();
    update();
}

void MapAppearanceView::setRenderOption(const QString &attribute, bool enabled)
{
    auto options = m_renderOptions;
    if (enabled)
        options.append(attribute);
    else
        options.removeAll(attribute);
    setRenderOptions(options);
}

QVariantMap MapAppearanceView::renderAttributeGroups() const
{
    const auto name = mapStyle();
    if (m_attributeGroupsStyle == name)
        return m_attributeGroups;

    const auto style = resolvedStyle();
    if (!style)
        return {};
    m_attributeGroups = {
        {QStringLiteral("details"), MapRenderAttributes::choices(*style, QStringLiteral("details"))},
        {QStringLiteral("hide"), MapRenderAttributes::choices(*style, QStringLiteral("hide"))},
        {QStringLiteral("depth"), MapRenderAttributes::choices(*style, QStringLiteral("depth"))},
        {QStringLiteral("transport"), MapRenderAttributes::choices(*style, QStringLiteral("transport"))},
        {QStringLiteral("other"), MapRenderAttributes::choices(*style, QStringLiteral("other"))}
    };
    m_attributeGroupsStyle = name;
    return m_attributeGroups;
}

QVariantMap MapAppearanceView::renderAttributes() const
{
    return MapRenderAttributes::merged(m_renderOptions, m_renderAttributes);
}

void MapAppearanceView::restoreRenderAttributes(const QVariantMap &attributes)
{
    if (m_renderAttributes == attributes)
        return;
    m_renderAttributes = attributes;
    emit renderAttributesChanged();
    update();
}

bool MapAppearanceView::setRenderAttribute(const QString &id, const QString &value)
{
    const auto style = resolvedStyle();
    auto attributes = m_renderAttributes;
    if (!style || !MapRenderAttributes::setValue(attributes, *style, id, value,
            m_renderOptions.contains(QStringLiteral("streetLighting"))))
        return false;
    restoreRenderAttributes(attributes);
    emit renderAttributesApplied();
    return true;
}

void MapAppearanceView::setMapStyleDirectory(const QString &directory)
{
    m_styles.load(directory);
    if (!m_styles.contains(m_appearance.committed().style))
        setMapAppearance(QStringLiteral("default"), m_appearance.committed().magnifier, m_appearance.committed().textScale);
    emit mapStylesChanged();
    update();
}

bool MapAppearanceView::setPluginMapStyles(const QString &owner, const QMap<QString, QByteArray> &files, QString &error)
{
    if (!m_styles.setPluginStyles(owner, files, error))
        return false;
    if (!m_styles.contains(m_appearance.committed().style))
        setMapAppearance(QStringLiteral("default"), m_appearance.committed().magnifier, m_appearance.committed().textScale);
    emit mapStylesChanged();
    update();
    return true;
}

bool MapAppearanceView::validatePluginMapStyles(const QString &owner, const QMap<QString, QByteArray> &files, QString &error) const
{
    auto candidate = m_styles;
    return candidate.setPluginStyles(owner, files, error);
}

QString MapAppearanceView::importMapStyle(const QUrl &file)
{
    QString error;
    const auto id = m_styles.importFile(file, error);
    setMapStyleError(std::move(error));
    if (!id.isEmpty()) {
        emit mapStylesChanged();
        update();
    }
    return id;
}

bool MapAppearanceView::isExternalMapStyle(const QString &id) const
{
    return m_styles.isExternal(id);
}

bool MapAppearanceView::removeMapStyle(const QString &id)
{
    QString error;
    const bool removed = m_styles.remove(id, error);
    setMapStyleError(std::move(error));
    if (!removed)
        return false;
    if (m_appearance.committed().style == id)
        setMapAppearance(QStringLiteral("default"), m_appearance.committed().magnifier, m_appearance.committed().textScale);
    emit mapStylesChanged();
    update();
    return true;
}

void MapAppearanceView::setMapStyleError(QString error)
{
    if (m_mapStyleError == error)
        return;
    m_mapStyleError = std::move(error);
    emit mapStyleErrorChanged();
}

void MapAppearanceView::restoreMapLabelPreferences(const MapLabelPreferences &labels, bool transliterationConfigured)
{
    if (m_labels == labels && m_transliterationConfigured == transliterationConfigured)
        return;
    m_labels = labels;
    m_transliterationConfigured = transliterationConfigured;
    emit mapLabelPreferencesChanged();
    update();
}

bool MapAppearanceView::setMapLabelPreferences(const QString &language, bool transliterate, bool showLocal)
{
    if (!MapLabelPreferences::supports(language))
        return false;
    restoreMapLabelPreferences({language, !language.isEmpty() && transliterate,
                                !language.isEmpty() && showLocal}, true);
    emit mapLabelPreferencesApplied();
    return true;
}

bool MapAppearanceView::setMapAppearance(const QString &style, int magnifier, int textScale)
{
    const auto result = m_appearance.set(m_styles, style, magnifier, textScale);
    if (result == MapAppearancePreferences::Result::Invalid)
        return false;
    if (result == MapAppearancePreferences::Result::Changed) {
        emit mapAppearanceChanged();
        update();
    }
    return true;
}

bool MapAppearanceView::previewMapAppearance(const QString &style, int magnifier, int textScale)
{
    if (!m_appearance.preview(m_styles, style, magnifier, textScale))
        return false;
    update();
    return true;
}

void MapAppearanceView::endMapAppearancePreview()
{
    if (!m_appearance.endPreview())
        return;
    update();
}

std::shared_ptr<const OsmAnd::IMapStyle> MapAppearanceView::resolvedStyle() const
{
    const auto collection = m_styles.collection();
    static const auto bundled = MapStyles::bundled();
    return (collection ? collection : bundled)->getResolvedStyleByName(mapStyle());
}

QVariantList MapAppearanceView::coordinateGridFormats() const
{
    return MapViewPrivate::CoordinateGridFormats::choices(m_grid.format);
}

QVariantList MapAppearanceView::searchProjectedGridFormats(const QString &query) const
{
    return MapViewPrivate::CoordinateGridFormats::searchProjected(query);
}

bool MapAppearanceView::setCoordinateGrid(bool enabled, const QString &format, int minZoom, int maxZoom,
                                bool centered, const QColor &dayColor, const QColor &nightColor)
{
    MapViewPrivate::CoordinateGrid grid{enabled, format,
        minZoom, maxZoom, centered, dayColor, nightColor};
    if (!MapViewPrivate::CoordinateGridFormats::normalize(grid))
        return false;
    if (!(m_grid == grid)) {
        m_grid = grid;
        emit coordinateGridChanged();
        update();
    }
    return true;
}

QStringList MapAppearanceView::poiCategories() const
{
    return m_poiOverlay.categories();
}

void MapAppearanceView::setPoiCategories(const QStringList &categories)
{
    if (!m_poiOverlay.setCategories(categories))
        return;
    emit poiCategoriesChanged();
    update();
}

void MapAppearanceView::setPoiCategory(const QString &category, bool enabled)
{
    auto categories = m_poiOverlay.categories();
    if (enabled)
        categories.append(category);
    else
        categories.removeAll(category);
    setPoiCategories(categories);
}

void MapAppearanceView::setPoiFilters(const QStringList &filters)
{
    if (!m_poiOverlay.setFilters(filters))
        return;
    emit poiFiltersChanged();
    update();
}

void MapAppearanceView::setShowPoiLabels(bool show)
{
    if (!m_poiOverlay.setShowLabels(show))
        return;
    emit showPoiLabelsChanged();
    update();
}

void MapAppearanceView::setShowTransport(bool show)
{
    if (m_showTransport == show)
        return;
    m_showTransport = show;
    emit showTransportChanged();
    update();
}

void MapAppearanceView::setPoiFilter(const QString &filter, bool enabled)
{
    auto filters = m_poiOverlay.filters();
    if (enabled)
        filters.append(filter);
    else
        filters.removeAll(filter);
    setPoiFilters(filters);
}

bool MapAppearanceView::hasSelectableOverlays() const
{
    return !m_poiOverlay.categories().isEmpty() || !m_poiOverlay.filters().isEmpty()
        || (m_poiOverlay.showWikipedia() && m_poiOverlay.wikipediaEnabled())
        || (m_showTransport && m_renderOptions.contains(MapRenderAttributes::transportStopsOption));
}
