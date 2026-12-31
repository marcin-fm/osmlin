pragma ComponentBehavior: Bound

import QtQuick
import QtCore
import QtQuick.Controls as QQC
import QtQuick.Templates as T
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "configureMapPage"

    required property MapView mapView
    property bool compactLayout: false
    property ApplicationProfiles profiles
    property OnlineRasterSources onlineRasterSources
    property MapDownloads downloads
    property bool nauticalEnabled: false
    property bool skiEnabled: false
    property bool compactRouteLayers: false
    readonly property real standardDialogWidth:
        Math.min(width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
    signal closeRequested
    property int expansionRevision: 0

    Settings {
        id: categorySettings
        category: "configureMap/categories"
    }

    function categoryExpanded(id) {
        // Reading the revision makes changes immediately visible to delegates.
        const revision = expansionRevision
        const value = categorySettings.value((profiles?.active ?? "default") + "/" + id, true)
        if (value === false || value === "false")
            return false
        if (value === true || value === "true")
            return true
        return true
    }

    function categoryLabel(id) {
        switch (id) {
        case "show": return qsTr("Show on map")
        case "source": return qsTr("Map source")
        case "raster": return qsTr("Raster layers")
        case "terrain": return qsTr("Terrain")
        case "rendering": return qsTr("Map rendering")
        default: return ""
        }
    }

    function toggleCategory(id) {
        categorySettings.setValue((profiles?.active ?? "default") + "/" + id, !categoryExpanded(id))
        expansionRevision++
    }

    Connections {
        target: page.profiles
        function onActiveChanged() {
            rasterChooser.cancelSelection()
            coordinateGrid.reject()
            appearance.reject()
            mapMode.reject()
            mapLanguage.reject()
            routeLayers.reject()
            renderAttributes.reject()
            poiFiltersDialog.reject()
            poiCategoriesDialog.reject()
            wikipediaLanguages.reject()
            // A nested profile switch can finish restoring and reopen the
            // editor before the outer activeChanged reaches this page.
            if (!page.mapView.terrainPreviewForProfile(terrainSettings.terrainAppearanceDialog.token, page.profiles))
                terrainSettings.reject()
            mapillarySettings.reject()
            panoramaxSettings.reject()
            distanceByTap.reject()
            page.expansionRevision++
        }
    }

    // Keep the native indicators and hit targets, adding an outline only
    // where Breeze's unchecked dark indicator blends into the background.
    component ContrastCheckDelegate: QQC.CheckDelegate {
        id: control
        Rectangle {
            parent: control.indicator
            anchors.fill: parent
            radius: 4
            color: "transparent"
            border.width: 1
            border.color: Qt.rgba(page.Kirigami.Theme.textColor.r, page.Kirigami.Theme.textColor.g,
                                  page.Kirigami.Theme.textColor.b, 0.65)
            visible: control.enabled && !control.checked && page.Kirigami.Theme.backgroundColor.hslLightness < 0.5
            Accessible.ignored: true
        }
    }
    component SharedRasterLabel: QQC.Label {
        required property T.AbstractButton button
        readonly property real gutter: button.indicator ? button.indicator.width + button.spacing : 0
        leftPadding: button.mirrored ? gutter : 0
        rightPadding: button.mirrored ? 0 : gutter
        textFormat: Text.PlainText
        text: qsTr("%1 — All profiles").arg(button.text)
        wrapMode: Text.Wrap
        verticalAlignment: Text.AlignVCenter
        Accessible.ignored: true
    }
    component RasterSwitch: ContrastSwitchDelegate {
        id: control
        contentItem: SharedRasterLabel { button: control }
        Accessible.description: qsTr("All profiles")
    }
    component RasterChoice: QQC.ItemDelegate {
        id: control
        contentItem: SharedRasterLabel { button: control }
        Accessible.description: qsTr("All profiles")
    }
    component ContrastRadioDelegate: QQC.RadioDelegate {
        id: control
        contentItem: SharedRasterLabel { button: control }
        Accessible.description: qsTr("All profiles")
        Rectangle {
            parent: control.indicator
            anchors.fill: parent
            radius: width / 2
            color: "transparent"
            border.width: 1
            border.color: Qt.rgba(page.Kirigami.Theme.textColor.r, page.Kirigami.Theme.textColor.g,
                                  page.Kirigami.Theme.textColor.b, 0.65)
            visible: control.enabled && !control.checked && page.Kirigami.Theme.backgroundColor.hslLightness < 0.5
            Accessible.ignored: true
        }
    }
    title: qsTr("Configure map")
    actions: Kirigami.Action {
        objectName: "closeConfigureMap"
        text: qsTr("Back to map")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }

    PoiOverlayDialog {
        compactLayout: page.compactLayout
        pageWidth: page.width
        pageHeight: page.height
        contrastText: page.Kirigami.Theme.textColor
        contrastBackground: page.Kirigami.Theme.backgroundColor
        id: poiFiltersDialog
        objectName: "poiFiltersDialog"
        title: page.compactLayout ? qsTr("Show POI overlay") : qsTr("POI filters")
        listName: "poiFiltersList"
        choicePrefix: "poiFilter-"
        choices: page.mapView.search.categories
        selection: page.mapView.poiFilters
        onChoiceToggled: (key, checked) => page.mapView.setPoiFilter(key, checked)
    }

    PoiOverlayDialog {
        compactLayout: page.compactLayout
        pageWidth: page.width
        pageHeight: page.height
        contrastText: page.Kirigami.Theme.textColor
        contrastBackground: page.Kirigami.Theme.backgroundColor
        id: poiCategoriesDialog
        objectName: "poiCategoriesDialog"
        title: qsTr("POI categories")
        listName: "poiCategoriesList"
        choicePrefix: "poiCategoryChoice-"
        choices: visible ? page.mapView.search.filterableCategories() : []
        selection: page.mapView.poiCategories
        onChoiceToggled: (key, checked) => page.mapView.setPoiCategory(key, checked)
    }

    MapModeDialog {
        id: mapMode
        mapView: page.mapView
        profiles: page.profiles
        compactLayout: page.compactLayout
        pageWidth: page.width
        pageHeight: page.height
    }

    WikipediaLanguagesDialog {
        id: wikipediaLanguages
        mapView: page.mapView
    }

    MapAppearanceDialog {
        id: appearance
        mapView: page.mapView
        profiles: page.profiles
        skiEnabled: page.skiEnabled
        dialogWidth: page.standardDialogWidth
    }

    RasterSourceChooser {
        id: rasterChooser
        mapView: page.mapView
        downloads: page.downloads
        onlineRasterSources: page.onlineRasterSources
        pageWidth: page.width
        pageHeight: page.height
        dialogWidth: page.standardDialogWidth
        popupParent: page
    }

    TerrainSettingsDialog {
        id: terrainSettings
        mapView: page.mapView
        downloads: page.downloads
        pageWidth: page.width
        pageHeight: page.height
    }

    CoordinateGridDialog {
        id: coordinateGrid
        mapView: page.mapView
        dialogWidth: page.standardDialogWidth
    }

    DistanceByTapDialog {
        id: distanceByTap
        mapView: page.mapView
        dialogWidth: page.standardDialogWidth
    }

    MapLanguageDialog {
        id: mapLanguage
        mapView: page.mapView
    }

    MapillarySettingsDialog {
        id: mapillarySettings
        layer: page.mapView.mapillary
        compactLayout: page.compactLayout
    }
    MapillarySettingsDialog {
        id: panoramaxSettings
        layer: page.mapView.panoramax
        panoramax: true
        compactLayout: page.compactLayout
    }

    RouteLayersDialog {
        id: routeLayers
        mapView: page.mapView
        compactLayout: page.compactRouteLayers
    }

    MapRenderAttributesDialog {
        id: renderAttributes
        mapView: page.mapView
    }

    ListView {
        id: configurationList
        objectName: "mapConfigurationList"
        // Kirigami's overlay scrollbar can be on either side of the list.
        readonly property real scrollBarGutter: Kirigami.Units.largeSpacing * 2
        header: ConfigureMapProfileTabs {
            width: configurationList.width
            profiles: page.profiles
            gutter: configurationList.scrollBarGutter
            onProfileRequested: id => page.profiles.active = id
        }
        model: [
            { section: "show", coordinateGrid: true },
            { section: "show", name: qsTr("Food and drink"), category: "sustenance" },
            { section: "show", name: qsTr("Shopping"), category: "shop" },
            { section: "show", name: qsTr("Tourism"), category: "tourism" },
            { section: "show", poiCategories: true },
            { section: "show", poiFilters: true },
            { section: "show", poiLabels: true },
            { section: "show", transportMaster: true },
            { section: "show", wikipedia: true },
            { section: "show", name: qsTr("Transport stops"), attribute: "transportStops" },
            { section: "show", name: qsTr("Transport lines"), attributeGroup: "transport" },
            { section: "show", downloadedRegions: true },
            { section: "show", distanceByTap: true },
            { section: "show", routeLayers: true },
            { section: "show", panoramax: true },
            { section: "show", mapillary: true },
            { section: "source", name: qsTr("Offline vector maps"), mapSource: MapView.OfflineVector },
            { section: "source", name: qsTr("OsmAnd HD (online)"), mapSource: MapView.OsmAndHd },
            { section: "source", onlineRaster: true },
            { section: "source", localRaster: true },
            { section: "raster", rasterLayers: true },
            { section: "terrain", contours: true },
            { section: "terrain", terrainOverlay: true },
            { section: "terrain", name: qsTr("Depth contours"), attributeGroup: "depth" },
            { section: "rendering", appearance: true },
            { section: "rendering", mapMode: true },
            { section: "rendering", language: true },
            { section: "rendering", name: qsTr("Details"), attributeGroup: "details" },
            { section: "rendering", name: qsTr("Hide"), attributeGroup: "hide" },
            { section: "rendering", name: qsTr("Other map attributes"), attributeGroup: "other" }
        ].filter(entry => (!entry.rasterLayers || page.mapView.rasterLayersEnabled)
            && (!entry.wikipedia || page.mapView.wikipediaEnabled)
            && (!entry.downloadedRegions || page.mapView.downloadedRegionsAvailable)
            && (!entry.panoramax || page.mapView.panoramax !== null)
            && (!entry.mapillary || page.mapView.mapillary !== null)
            && (!(entry.contours || entry.terrainOverlay) || page.mapView.topographyEnabled)
            && (entry.attributeGroup !== "depth"
                || ((page.nauticalEnabled || page.mapView.hasDepthMaps)
                    && page.mapView.mapSource === MapView.OfflineVector
                    && (page.mapView.renderAttributeGroups.depth || []).some(
                        attribute => attribute.id === "depthContours" && attribute.boolean)))
                       )
        section.property: "section"
        section.delegate: QQC.ItemDelegate {
            required property string section
            objectName: "configureMapCategory-" + section
            text: (page.categoryExpanded(section) ? "▾  " : "▸  ") + page.categoryLabel(section)
            width: configurationList.width
            leftPadding: configurationList.scrollBarGutter
            rightPadding: configurationList.scrollBarGutter
            onClicked: page.toggleCategory(section)
            Accessible.description: page.categoryExpanded(section) ? qsTr("Expanded") : qsTr("Collapsed")
        }
        delegate: Loader {
            id: entry
            required property var modelData
            anchors.horizontalCenter: parent ? parent.horizontalCenter : undefined
            width: Math.max(0, configurationList.width - 2 * configurationList.scrollBarGutter)
            visible: page.categoryExpanded(modelData.section)
            height: visible && item ? item.implicitHeight : 0
            sourceComponent: {
                if (modelData.mapSource !== undefined)
                    return mapSourceEntry
                if (modelData.onlineRaster)
                    return page.onlineRasterSources ? onlineRasterEntry : null
                if (modelData.localRaster)
                    return localRasterEntry
                if (modelData.rasterLayers)
                    return rasterLayersEntry
                if (modelData.appearance)
                    return appearanceEntry
                if (modelData.language)
                    return languageEntry
                if (modelData.contours)
                    return contourEntry
                if (modelData.terrainOverlay)
                    return terrainEntry
                if (modelData.coordinateGrid)
                    return coordinateGridEntry
                if (modelData.downloadedRegions)
                    return downloadedRegionsEntry
                if (modelData.distanceByTap)
                    return distanceByTapEntry
                if (modelData.routeLayers)
                    return routeLayersEntry
                if (modelData.panoramax)
                    return panoramaxEntry
                if (modelData.mapillary)
                    return mapillaryEntry
                if (modelData.wikipedia)
                    return wikipediaEntry
                if (modelData.attributeGroup === "depth")
                    return depthContoursEntry
                if (modelData.poiCategories)
                    return poiCategoriesEntry
                if (modelData.poiFilters)
                    return poiFiltersEntry
                if (modelData.poiLabels)
                    return poiLabelsEntry
                if (modelData.transportMaster)
                    return transportMasterEntry
                if (modelData.attributeGroup)
                    return attributeGroupEntry
                if (modelData.mapMode)
                    return paletteEntry
                return modelData.category !== undefined ? categoryEntry : styleEntry
            }

            Component {
                id: downloadedRegionsEntry
                QQC.CheckDelegate {
                    objectName: "showDownloadedRegions"
                    text: qsTr("Downloaded map borders")
                    checked: page.mapView.showDownloadedRegions
                    onToggled: page.mapView.showDownloadedRegions = checked
                }
            }

            Component {
                id: coordinateGridEntry
                RowLayout {
                    spacing: 0
                    ContrastSwitchDelegate {
                        objectName: "coordinateGridVisibility"
                        Layout.fillWidth: true
                        text: qsTr("Coordinates grid")
                        Accessible.description: checked ? qsTr("On") : qsTr("Off")
                        checked: page.mapView.coordinateGridEnabled
                        onToggled: {
                            if (!page.mapView.setCoordinateGrid(checked, page.mapView.coordinateGridFormat,
                                    page.mapView.coordinateGridMinimum, page.mapView.coordinateGridMaximum,
                                    page.mapView.coordinateGridCentered, page.mapView.coordinateGridDayColor,
                                    page.mapView.coordinateGridNightColor))
                                checked = Qt.binding(() => page.mapView.coordinateGridEnabled)
                        }
                    }
                    QQC.ToolButton {
                        objectName: "coordinateGrid"
                        icon.name: "configure"
                        Layout.minimumWidth: Kirigami.Units.gridUnit * 3
                        Accessible.name: qsTr("Coordinates grid settings")
                        onClicked: coordinateGrid.open()
                    }
                }
            }

        Component {
            id: distanceByTapEntry
            QQC.ItemDelegate {
                objectName: "distanceByTap"
                text: qsTr("Distance by tap")
                onClicked: distanceByTap.open()
            }
        }
        Component {
            id: appearanceEntry
                QQC.ItemDelegate {
                    objectName: "mapAppearance"
                    text: qsTr("Style, magnifier and text size")
                    onClicked: appearance.open()
                }
            }

            Component {
                id: languageEntry
                QQC.ItemDelegate {
                    objectName: "mapLanguage"
                    text: qsTr("Map language: %1").arg(page.mapView.mapLabelLanguageName)
                    enabled: page.mapView.mapSource === MapView.OfflineVector
                    onClicked: mapLanguage.open()
                }
            }

            Component {
                id: panoramaxEntry
                RowLayout {
                    QQC.SwitchDelegate {
                        objectName: "showPanoramax"
                        Layout.fillWidth: true
                        text: qsTr("Panoramax street imagery")
                        checked: page.mapView.panoramax?.showOnMap ?? false
                        onToggled: {
                            if (page.mapView.panoramax)
                                page.mapView.panoramax.showOnMap = checked
                        }
                    }
                    QQC.ToolButton {
                        objectName: "panoramaxSettings"
                        text: qsTr("Settings")
                        onClicked: panoramaxSettings.open()
                    }
                }
            }

            Component {
                id: mapillaryEntry
                QQC.ItemDelegate {
                    objectName: "mapillarySettings"
                    text: qsTr("Street-level imagery")
                    onClicked: mapillarySettings.open()
                }
            }

            Component {
                id: routeLayersEntry
                QQC.ItemDelegate {
                    objectName: "routeLayers"
                    text: qsTr("Routes")
                    enabled: page.mapView.mapSource === MapView.OfflineVector
                    onClicked: routeLayers.open()
                }
            }

            Component {
                id: terrainEntry
                QQC.ItemDelegate {
                    objectName: "terrainOverlay"
                    text: qsTr("Terrain overlay")
                    onClicked: terrainSettings.open()
                }
            }

            Component {
                id: contourEntry
                RowLayout {
                    QQC.Label {
                        Layout.fillWidth: true
                        Layout.leftMargin: Kirigami.Units.smallSpacing
                        text: qsTr("Contour lines")
                        wrapMode: Text.Wrap
                    }
                    MapOptionComboBox {
                        id: contourZoom
                        objectName: "contourZoom"
                        optionObjectNamePrefix: "contourZoom"
                        optionObjectNameRole: "zoom"
                        Layout.rightMargin: Kirigami.Units.smallSpacing
                        Accessible.name: qsTr("Contour lines")
                        textRole: "label"
                        valueRole: "zoom"
                        model: [
                            { label: qsTr("Disabled"), zoom: 0 },
                            { label: qsTr("Zoom 11"), zoom: 11 },
                            { label: qsTr("Zoom 12"), zoom: 12 },
                            { label: qsTr("Zoom 13"), zoom: 13 },
                            { label: qsTr("Zoom 14"), zoom: 14 },
                            { label: qsTr("Zoom 15"), zoom: 15 },
                            { label: qsTr("Zoom 16"), zoom: 16 }
                        ]
                        currentIndex: page.mapView.contourZoom ? page.mapView.contourZoom - 10 : 0
                        onActivated: page.mapView.contourZoom = currentValue
                    }
                }
            }

            Component {
                id: mapSourceEntry
                ContrastRadioDelegate {
                    objectName: "mapSource" + entry.modelData.mapSource
                    text: entry.modelData.name
                    checked: page.mapView.mapSource === entry.modelData.mapSource
                    onClicked: page.mapView.mapSource = entry.modelData.mapSource
                }
            }

            Component {
                id: onlineRasterEntry
                ContrastRadioDelegate {
                    id: onlineSource
                    objectName: "onlineRasterSource"
                    text: page.mapView.onlineBaseTitle || qsTr("Online map sources…")
                    checked: page.mapView.mapSource === MapView.OnlineRaster
                    onClicked: {
                        onlineSource.checked = Qt.binding(() => page.mapView.mapSource === MapView.OnlineRaster)
                        if (page.mapView.onlineBaseTitle.length > 0 && page.mapView.mapSource !== MapView.OnlineRaster)
                            page.mapView.mapSource = MapView.OnlineRaster
                        else
                            rasterChooser.chooseOnline(MapView.BaseRaster)
                    }
                }
            }

            Component {
                id: localRasterEntry
                ContrastRadioDelegate {
                    id: localSource
                    objectName: "localRasterSource"
                    text: page.mapView.localBaseTitle || qsTr("Local raster map…")
                    checked: page.mapView.mapSource === MapView.LocalRaster
                    onClicked: {
                        localSource.checked = Qt.binding(() => page.mapView.mapSource === MapView.LocalRaster)
                        if (page.mapView.localBaseTitle.length > 0 && page.mapView.mapSource !== MapView.LocalRaster)
                            page.mapView.mapSource = MapView.LocalRaster
                        else
                            rasterChooser.chooseLocal(MapView.BaseRaster)
                    }
                }
            }

            Component {
                id: rasterLayersEntry
                ColumnLayout {
                    id: layers
                    readonly property string profileLabel: configurationList.headerItem?.activeProfile?.label ?? qsTr("Active profile")
                    spacing: 0
                    RasterSwitch {
                        objectName: "rasterOverlay"
                        Layout.fillWidth: true
                        text: qsTr("Overlay: %1").arg(page.mapView.localOverlayTitle
                                                      || page.mapView.onlineOverlayTitle || qsTr("OsmAnd HD"))
                        checked: page.mapView.rasterOverlay
                        onToggled: page.mapView.rasterOverlay = checked
                    }
                    ColumnLayout {
                        visible: page.mapView.rasterOverlay
                        Layout.leftMargin: Kirigami.Units.largeSpacing
                        Layout.rightMargin: Kirigami.Units.largeSpacing
                        QQC.Label {
                            id: rasterOverlayLabel
                            Layout.fillWidth: true
                            text: qsTr("Overlay opacity — %1").arg(layers.profileLabel)
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                        }
                        QQC.Slider {
                            objectName: "rasterOverlayOpacity"
                            Layout.fillWidth: true
                            Accessible.name: rasterOverlayLabel.text
                            from: 0
                            to: 255
                            stepSize: 1
                            value: page.mapView.overlayOpacity
                            onMoved: page.mapView.overlayOpacity = value
                        }
                    }
                    RasterChoice {
                        objectName: "chooseOverlaySource"
                        Layout.fillWidth: true
                        visible: page.mapView.rasterOverlay
                        text: qsTr("Change overlay source…")
                        onClicked: rasterChooser.chooseLocal(MapView.OverlayRaster)
                    }
                    RasterSwitch {
                        objectName: "rasterUnderlay"
                        Layout.fillWidth: true
                        text: qsTr("Underlay: %1").arg(page.mapView.localUnderlayTitle
                                                       || page.mapView.onlineUnderlayTitle || qsTr("OsmAnd HD"))
                        checked: page.mapView.rasterUnderlay
                        onToggled: page.mapView.rasterUnderlay = checked
                    }
                    RasterChoice {
                        objectName: "chooseUnderlaySource"
                        Layout.fillWidth: true
                        visible: page.mapView.rasterUnderlay
                        text: qsTr("Change underlay source…")
                        onClicked: rasterChooser.chooseLocal(MapView.UnderlayRaster)
                    }
                    ColumnLayout {
                        visible: page.mapView.rasterUnderlay
                        Layout.leftMargin: Kirigami.Units.largeSpacing
                        Layout.rightMargin: Kirigami.Units.largeSpacing
                        QQC.Label {
                            id: rasterUnderlayLabel
                            Layout.fillWidth: true
                            text: qsTr("Vector map opacity — %1").arg(layers.profileLabel)
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                        }
                        QQC.Slider {
                            objectName: "rasterVectorOpacity"
                            Layout.fillWidth: true
                            Accessible.name: rasterUnderlayLabel.text
                            from: 0
                            to: 255
                            stepSize: 1
                            value: page.mapView.vectorOpacity
                            onMoved: page.mapView.vectorOpacity = value
                        }
                    }
                    RasterSwitch {
                        objectName: "underlayPolygons"
                        Layout.fillWidth: true
                        visible: page.mapView.rasterUnderlay
                        text: qsTr("Show land and water polygons")
                        checked: page.mapView.underlayPolygons
                        onToggled: page.mapView.underlayPolygons = checked
                    }
                }
            }

            Component {
                id: wikipediaEntry
                ColumnLayout {
                    spacing: 0
                    ContrastSwitchDelegate {
                        objectName: "showWikipedia"
                        Layout.fillWidth: true
                        text: qsTr("Wikipedia")
                        checked: page.mapView.showWikipedia
                        onToggled: page.mapView.showWikipedia = checked
                    }
                    QQC.ItemDelegate {
                        id: wikipediaLanguagesEntry
                        objectName: "configureWikipediaLanguages"
                        Layout.fillWidth: true
                        enabled: page.mapView.showWikipedia
                        text: page.mapView.wikipediaLanguages.length === 0 ? qsTr("Wikipedia languages: All")
                            : qsTr("Wikipedia languages: %1").arg(page.mapView.wikipediaLanguages.join(", "))
                        contentItem: QQC.Label {
                            text: wikipediaLanguagesEntry.text
                            font: wikipediaLanguagesEntry.font
                            color: wikipediaLanguagesEntry.enabled ? page.Kirigami.Theme.textColor
                                                  : Qt.rgba(page.Kirigami.Theme.textColor.r, page.Kirigami.Theme.textColor.g,
                                                            page.Kirigami.Theme.textColor.b, 0.72)
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                        }
                        onClicked: wikipediaLanguages.open()
                    }
                }
            }

            Component {
                id: transportMasterEntry
                ContrastCheckDelegate {
                    objectName: "showTransport"
                    text: qsTr("Transport")
                    checked: page.mapView.showTransport
                    onToggled: page.mapView.showTransport = checked
                }
            }

            Component {
                id: poiLabelsEntry
                ContrastCheckDelegate {
                    objectName: "showPoiLabels"
                    text: qsTr("POI labels")
                    checked: page.mapView.showPoiLabels
                    onToggled: page.mapView.showPoiLabels = checked
                }
            }

            Component {
                id: poiFiltersEntry
                QQC.ItemDelegate {
                    objectName: "openPoiFilters"
                    text: qsTr("POI filters")
                    onClicked: poiFiltersDialog.open()
                }
            }

            Component {
                id: poiCategoriesEntry
                QQC.ItemDelegate {
                    objectName: "openPoiCategories"
                    text: qsTr("More POI categories")
                    onClicked: poiCategoriesDialog.open()
                }
            }

            Component {
                id: categoryEntry
                ContrastCheckDelegate {
                    objectName: "poiCategory-" + entry.modelData.category
                    text: entry.modelData.name
                    checked: page.mapView.poiCategories.includes(entry.modelData.category)
                    onToggled: page.mapView.setPoiCategory(entry.modelData.category, checked)
                }
            }

            Component {
                id: paletteEntry
                QQC.ItemDelegate {
                    objectName: "openMapMode"
                    text: qsTr("Map mode")
                    onClicked: mapMode.open()
                }
            }

            Component {
                id: depthContoursEntry
                RowLayout {
                    spacing: 0

                    ContrastSwitchDelegate {
                        objectName: "showDepthContours"
                        Layout.fillWidth: true
                        text: entry.modelData.name
                        checked: page.mapView.renderAttributes.depthContours === "true"
                        onToggled: page.mapView.setRenderAttribute("depthContours", checked ? "true" : "false")
                    }

                    QQC.ToolButton {
                        objectName: "mapAttributes-depth"
                        text: qsTr("Settings")
                        Accessible.name: qsTr("Depth contour settings")
                        onClicked: {
                            renderAttributes.group = "depth"
                            renderAttributes.open()
                        }
                    }
                }
            }

            Component {
                id: attributeGroupEntry
                QQC.ItemDelegate {
                    objectName: "mapAttributes-" + entry.modelData.attributeGroup
                    text: entry.modelData.name
                    enabled: page.mapView.mapSource === MapView.OfflineVector
                        && (page.mapView.renderAttributeGroups[entry.modelData.attributeGroup] || []).length > 0
                    onClicked: {
                        renderAttributes.group = entry.modelData.attributeGroup
                        renderAttributes.open()
                    }
                }
            }

            Component {
                id: styleEntry
                ContrastSwitchDelegate {
                    objectName: entry.modelData.attribute
                    text: entry.modelData.name
                    checked: page.mapView.renderOptions.includes(entry.modelData.attribute)
                    onToggled: page.mapView.setRenderOption(entry.modelData.attribute, checked)
                }
            }
        }
    }
}
