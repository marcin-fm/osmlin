#include <OsmAndCore/QtExtensions.h>

#include "map/MapView.h"
#include "map/MapRenderAttributes.h"
#include "desktop/EffectiveColorScheme.h"
#include "astronomy/SunriseSunset.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDynamicPropertyChangeEvent>
#include <QLightSensor>

#include <cmath>
#include <utility>

MapView::Palette MapView::palette() const
{
    return m_palette;
}

void MapView::setPalette(Palette palette)
{
    if (m_palette == palette || palette < Day || palette > LightSensor)
        return;
    m_palette = palette;
    updatePaletteMode();
    emit paletteChanged();
}

void MapView::toggleDayNight()
{
    setPalette(m_night ? Day : Night);
}

void MapView::previewMapMode(int mode)
{
    if (mode < Day || mode > LightSensor || m_previewPalette == mode)
        return;
    m_previewPalette = mode;
    updatePaletteMode();
}

void MapView::endMapModePreview()
{
    if (m_previewPalette < 0)
        return;
    m_previewPalette = -1;
    updatePaletteMode();
}

void MapView::updatePaletteMode()
{
    const auto palette = effectivePalette();
    if (palette == Automatic)
        m_paletteTimer.start();
    else
        m_paletteTimer.stop();
    if (palette == LightSensor && lightSensorAvailable()) {
        m_ambientPaletteChanged.invalidate();
        m_lightSensor.start();
    } else {
        m_lightSensor.stop();
        m_ambientNight = false;
    }
    refreshPalette();
}

bool MapView::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == qApp && event->type() == QEvent::DynamicPropertyChange
        && static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == EffectiveColorScheme::propertyName)
        refreshPalette();
    return QQuickFramebufferObject::eventFilter(watched, event);
}

void MapView::refreshPalette()
{
    const auto palette = effectivePalette();
    bool night = palette == Night
        || (palette == LightSensor && m_ambientNight)
        || (palette == AppTheme && EffectiveColorScheme::current() == Qt::ColorScheme::Dark);
    if (palette == Automatic) {
        auto coordinate = m_location ? m_location->deviceCoordinate() : QGeoCoordinate();
        if (!coordinate.isValid() && m_mapAvailable)
            coordinate = QGeoCoordinate(m_center.y(), m_center.x());
        night = !SunriseSunset::isDaytime(coordinate, QDateTime::currentDateTimeUtc()).value_or(true);
    }
    if (m_night == night)
        return;
    m_night = night;
    emit nightColorsChanged();
    update();
}

void MapView::readAmbientLight()
{
    if (effectivePalette() != LightSensor || !m_lightSensor.reading())
        return;
    const auto lux = m_lightSensor.reading()->lux();
    if (!std::isfinite(lux) || lux < 0)
        return;
    const bool night = lux <= 100;
    if (night == m_ambientNight || (m_ambientPaletteChanged.isValid() && m_ambientPaletteChanged.elapsed() <= 10000))
        return;
    m_ambientNight = night;
    m_ambientPaletteChanged.start();
    refreshPalette();
}

QStringList MapView::renderOptions() const
{
    return m_renderOptions;
}

void MapView::setRenderOptions(const QStringList &options)
{
    auto attributes = MapRenderAttributes::normalizeOptions(options);
    if (m_renderOptions == attributes)
        return;
    m_renderOptions = std::move(attributes);
    emit renderOptionsChanged();
    emit renderAttributesChanged();
    update();
}

void MapView::setRenderOption(const QString &attribute, bool enabled)
{
    auto options = m_renderOptions;
    if (enabled)
        options.append(attribute);
    else
        options.removeAll(attribute);
    setRenderOptions(options);
}

QVariantMap MapView::renderAttributeGroups() const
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

QVariantMap MapView::renderAttributes() const
{
    return MapRenderAttributes::merged(m_renderOptions, m_renderAttributes);
}

void MapView::restoreRenderAttributes(const QVariantMap &attributes)
{
    if (m_renderAttributes == attributes)
        return;
    m_renderAttributes = attributes;
    emit renderAttributesChanged();
    update();
}

bool MapView::setRenderAttribute(const QString &id, const QString &value)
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

void MapView::setMapStyleDirectory(const QString &directory)
{
    m_styles.load(directory);
    if (!m_styles.contains(m_appearance.committed().style))
        setMapAppearance(QStringLiteral("default"), m_appearance.committed().magnifier, m_appearance.committed().textScale);
    emit mapStylesChanged();
    update();
}

bool MapView::setPluginMapStyles(const QString &owner, const QMap<QString, QByteArray> &files, QString &error)
{
    if (!m_styles.setPluginStyles(owner, files, error))
        return false;
    if (!m_styles.contains(m_appearance.committed().style))
        setMapAppearance(QStringLiteral("default"), m_appearance.committed().magnifier, m_appearance.committed().textScale);
    emit mapStylesChanged();
    update();
    return true;
}

bool MapView::validatePluginMapStyles(const QString &owner, const QMap<QString, QByteArray> &files, QString &error) const
{
    auto candidate = m_styles;
    return candidate.setPluginStyles(owner, files, error);
}

QString MapView::importMapStyle(const QUrl &file)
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

bool MapView::isExternalMapStyle(const QString &id) const
{
    return m_styles.isExternal(id);
}

bool MapView::removeMapStyle(const QString &id)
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

void MapView::setMapStyleError(QString error)
{
    if (m_mapStyleError == error)
        return;
    m_mapStyleError = std::move(error);
    emit mapStyleErrorChanged();
}

void MapView::restoreMapLabelPreferences(const MapLabelPreferences &labels, bool transliterationConfigured)
{
    if (m_labels == labels && m_transliterationConfigured == transliterationConfigured)
        return;
    m_labels = labels;
    m_transliterationConfigured = transliterationConfigured;
    emit mapLabelPreferencesChanged();
    update();
}

bool MapView::setMapLabelPreferences(const QString &language, bool transliterate, bool showLocal)
{
    if (!MapLabelPreferences::supports(language))
        return false;
    restoreMapLabelPreferences({language, !language.isEmpty() && transliterate,
                                !language.isEmpty() && showLocal}, true);
    emit mapLabelPreferencesApplied();
    return true;
}

bool MapView::setMapAppearance(const QString &style, int magnifier, int textScale)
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

bool MapView::previewMapAppearance(const QString &style, int magnifier, int textScale)
{
    if (!m_appearance.preview(m_styles, style, magnifier, textScale))
        return false;
    update();
    return true;
}

void MapView::endMapAppearancePreview()
{
    if (!m_appearance.endPreview())
        return;
    update();
}
