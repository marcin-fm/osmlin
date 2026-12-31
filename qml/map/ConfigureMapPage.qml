pragma ComponentBehavior: Bound

import QtQuick
import QtCore
import QtQuick.Controls as QQC
import QtQuick.Dialogs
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
    readonly property var activeProfile: profiles?.profiles.find(profile => profile.id === profiles.active)
    property int expansionRevision: 0

    Settings {
        id: categorySettings
        category: "configureMap/categories"
    }

    function categoryExpanded(id) {
        // Reading the revision makes changes immediately visible to delegates.
        const revision = expansionRevision
        return categorySettings.value((profiles?.active ?? "default") + "/" + id, true)
    }

    function categoryId(label) {
        const categories = [
            [qsTr("Show on map"), "show"], [qsTr("Map source"), "source"],
            [qsTr("Raster layers"), "raster"], [qsTr("Map appearance"), "appearance"],
            [qsTr("Terrain"), "terrain"], [qsTr("Map mode"), "mode"],
            [qsTr("Map rendering"), "rendering"]
        ]
        return categories.find(category => category[0] === label)?.[1] ?? ""
    }

    function toggleCategory(id) {
        categorySettings.setValue((profiles?.active ?? "default") + "/" + id, !categoryExpanded(id))
        expansionRevision++
    }

    Connections {
        target: page.profiles
        function onActiveChanged() {
            coordinateGrid.reject()
            appearance.reject()
            mapMode.reject()
            mapLanguage.reject()
            routeLayers.reject()
            renderAttributes.reject()
            poiFiltersDialog.reject()
            poiCategoriesDialog.reject()
            wikipediaLanguages.reject()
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
    component ContrastRadioDelegate: QQC.RadioDelegate {
        id: control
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

    QQC.Dialog {
        id: distanceByTap
        objectName: "distanceByTapDialog"
        title: qsTr("Distance by tap")
        anchors.centerIn: QQC.Overlay.overlay
        width: page.standardDialogWidth
        modal: true
        standardButtons: QQC.Dialog.Close

        ColumnLayout {
            width: parent.width
            QQC.Switch {
                objectName: "showDistanceByTap"
                text: qsTr("Show distance by tap")
                checked: page.mapView.distanceByTap
                VerticalTouchSwipeGuard { id: distanceSwipe }
                onToggled: {
                    if (distanceSwipe.swiped) {
                        checked = Qt.binding(() => page.mapView.distanceByTap)
                        return
                    }
                    page.mapView.distanceByTap = checked
                }
            }
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: qsTr("Tap the map to measure from your location, or tap with two fingers to measure between them.")
            }
            QQC.ComboBox {
                objectName: "distanceByTapTextSize"
                Accessible.name: qsTr("Text size")
                enabled: page.mapView.distanceByTap
                model: [qsTr("Normal"), qsTr("Large")]
                currentIndex: page.mapView.distanceByTapLarge ? 1 : 0
                onActivated: index => page.mapView.distanceByTapLarge = index === 1
            }
        }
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
        header: ColumnLayout {
            width: configurationList.width
            QQC.Label {
                objectName: "configureMapProfileScope"
                Layout.fillWidth: true
                Layout.leftMargin: configurationList.scrollBarGutter
                Layout.rightMargin: configurationList.scrollBarGutter
                text: qsTr("Active profile: %1").arg(page.activeProfile?.label ?? "")
                wrapMode: Text.Wrap
            }
            QQC.ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: profileTabs.implicitHeight
                contentWidth: profileTabs.implicitWidth
                contentHeight: profileTabs.implicitHeight
                QQC.ScrollBar.vertical.policy: QQC.ScrollBar.AlwaysOff
                Row {
                    id: profileTabs
                    Repeater {
                        model: page.profiles ? page.profiles.profiles.filter(profile => profile.available) : []
                        QQC.Button {
                            required property var modelData
                            objectName: "configureMapProfile-" + modelData.id
                            text: modelData.label
                            checkable: true
                            checked: page.profiles.active === modelData.id
                            onClicked: page.profiles.active = modelData.id
                        }
                    }
                }
            }
        }
        model: [
            { section: qsTr("Show on map"), coordinateGrid: true },
            { section: qsTr("Show on map"), name: qsTr("Food and drink"), category: "sustenance" },
            { section: qsTr("Show on map"), name: qsTr("Shopping"), category: "shop" },
            { section: qsTr("Show on map"), name: qsTr("Tourism"), category: "tourism" },
            { section: qsTr("Show on map"), poiCategories: true },
            { section: qsTr("Show on map"), poiFilters: true },
            { section: qsTr("Show on map"), poiLabels: true },
            { section: qsTr("Show on map"), transportMaster: true },
            { section: qsTr("Show on map"), wikipedia: true },
            { section: qsTr("Show on map"), name: qsTr("Transport stops"), attribute: "transportStops" },
            { section: qsTr("Show on map"), name: qsTr("Transport lines"), attributeGroup: "transport" },
            { section: qsTr("Show on map"), downloadedRegions: true },
            { section: qsTr("Show on map"), distanceByTap: true },
            { section: qsTr("Show on map"), routeLayers: true },
            { section: qsTr("Show on map"), panoramax: true },
            { section: qsTr("Show on map"), mapillary: true },
            { section: qsTr("Map source"), name: qsTr("Offline vector maps"), mapSource: MapView.OfflineVector },
            { section: qsTr("Map source"), name: qsTr("OsmAnd HD (online)"), mapSource: MapView.OsmAndHd },
            { section: qsTr("Map source"), onlineRaster: true },
            { section: qsTr("Map source"), localRaster: true },
            { section: qsTr("Raster layers"), rasterLayers: true },
            { section: qsTr("Terrain"), contours: true },
            { section: qsTr("Terrain"), terrainOverlay: true },
            { section: qsTr("Terrain"), name: qsTr("Depth contours"), attributeGroup: "depth" },
            { section: qsTr("Map rendering"), appearance: true },
            { section: qsTr("Map rendering"), mapMode: true },
            { section: qsTr("Map rendering"), language: true },
            { section: qsTr("Map rendering"), name: qsTr("Details"), attributeGroup: "details" },
            { section: qsTr("Map rendering"), name: qsTr("Hide"), attributeGroup: "hide" },
            { section: qsTr("Map rendering"), name: qsTr("Other map attributes"), attributeGroup: "other" }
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
            objectName: "configureMapCategory-" + page.categoryId(section)
            text: (page.categoryExpanded(page.categoryId(section)) ? "▾  " : "▸  ") + section
            width: configurationList.width
            leftPadding: configurationList.scrollBarGutter
            rightPadding: configurationList.scrollBarGutter
            onClicked: page.toggleCategory(page.categoryId(section))
            Accessible.description: page.categoryExpanded(page.categoryId(section)) ? qsTr("Expanded") : qsTr("Collapsed")
        }
        delegate: Loader {
            id: entry
            required property var modelData
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.max(0, configurationList.width - 2 * configurationList.scrollBarGutter)
            visible: page.categoryExpanded(page.categoryId(modelData.section))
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
                        text: qsTr("Coordinates grid — %1").arg(page.mapView.coordinateGridEnabled
                            ? qsTr("On") : qsTr("Off"))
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
                        text: qsTr("Settings")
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
                    spacing: 0
                    ContrastSwitchDelegate {
                        objectName: "rasterOverlay"
                        Layout.fillWidth: true
                        text: qsTr("Overlay: %1").arg(page.mapView.localOverlayTitle
                                                      || page.mapView.onlineOverlayTitle || qsTr("OsmAnd HD"))
                        checked: page.mapView.rasterOverlay
                        onToggled: page.mapView.rasterOverlay = checked
                    }
                    RowLayout {
                        visible: page.mapView.rasterOverlay
                        Layout.leftMargin: Kirigami.Units.largeSpacing
                        Layout.rightMargin: Kirigami.Units.largeSpacing
                        QQC.Label { text: qsTr("Overlay opacity") }
                        QQC.Slider {
                            objectName: "rasterOverlayOpacity"
                            Layout.fillWidth: true
                            Accessible.name: qsTr("Overlay opacity")
                            from: 0
                            to: 255
                            stepSize: 1
                            value: page.mapView.overlayOpacity
                            onMoved: page.mapView.overlayOpacity = value
                        }
                    }
                    QQC.ItemDelegate {
                        objectName: "chooseOverlaySource"
                        Layout.fillWidth: true
                        visible: page.mapView.rasterOverlay
                        text: qsTr("Change overlay source…")
                        onClicked: rasterChooser.chooseLocal(MapView.OverlayRaster)
                    }
                    ContrastSwitchDelegate {
                        objectName: "rasterUnderlay"
                        Layout.fillWidth: true
                        text: qsTr("Underlay: %1").arg(page.mapView.localUnderlayTitle
                                                       || page.mapView.onlineUnderlayTitle || qsTr("OsmAnd HD"))
                        checked: page.mapView.rasterUnderlay
                        onToggled: page.mapView.rasterUnderlay = checked
                    }
                    QQC.ItemDelegate {
                        objectName: "chooseUnderlaySource"
                        Layout.fillWidth: true
                        visible: page.mapView.rasterUnderlay
                        text: qsTr("Change underlay source…")
                        onClicked: rasterChooser.chooseLocal(MapView.UnderlayRaster)
                    }
                    RowLayout {
                        visible: page.mapView.rasterUnderlay
                        Layout.leftMargin: Kirigami.Units.largeSpacing
                        Layout.rightMargin: Kirigami.Units.largeSpacing
                        QQC.Label { text: qsTr("Vector map opacity") }
                        QQC.Slider {
                            objectName: "rasterVectorOpacity"
                            Layout.fillWidth: true
                            Accessible.name: qsTr("Vector map opacity")
                            from: 0
                            to: 255
                            stepSize: 1
                            value: page.mapView.vectorOpacity
                            onMoved: page.mapView.vectorOpacity = value
                        }
                    }
                    ContrastSwitchDelegate {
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
