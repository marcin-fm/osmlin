pragma ComponentBehavior: Bound

import QtQuick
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
    signal closeRequested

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
    Component.onDestruction: {
        mapView.endMapModePreview()
        mapView.endMapAppearancePreview()
    }

    Connections {
        target: page.profiles
        function onActiveChanged() {
            if (mapMode.opened)
                mapMode.reject()
            if (appearance.opened)
                appearance.reject()
        }
    }

    title: qsTr("Configure map")
    actions: Kirigami.Action {
        objectName: "closeConfigureMap"
        text: qsTr("Back to map")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }

    component PoiOverlayDialog: QQC.Dialog {
        id: overlayDialog
        required property string listName
        required property string choicePrefix
        required property var choices
        required property var selection
        signal choiceToggled(string key, bool checked)

        modal: true
        anchors.centerIn: QQC.Overlay.overlay
        width: page.compactLayout ? Math.round(page.width * 0.85)
            : Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 24)
        height: Math.min(implicitHeight, page.height - 2 * Kirigami.Units.largeSpacing)
        padding: page.compactLayout ? 0 : Kirigami.Units.smallSpacing

        background: Rectangle {
            radius: 4
            color: Kirigami.Theme.backgroundColor
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.18)
        }

        header: QQC.Label {
            text: overlayDialog.title
            leftPadding: page.compactLayout ? 24 : Kirigami.Units.largeSpacing
            rightPadding: leftPadding
            topPadding: page.compactLayout ? 20 : Kirigami.Units.largeSpacing
            bottomPadding: page.compactLayout ? 10 : Kirigami.Units.smallSpacing
            font.pixelSize: page.compactLayout ? Math.round(Kirigami.Units.gridUnit * 1.12)
                                                : Kirigami.Units.gridUnit
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
            Accessible.role: Accessible.Heading
        }

        footer: QQC.DialogButtonBox {
            alignment: Qt.AlignRight
            background: Rectangle {
                color: "transparent"
                Rectangle {
                    width: parent.width
                    height: 1
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.18)
                }
            }
            QQC.Button {
                objectName: overlayDialog.objectName + "Close"
                text: page.compactLayout ? qsTr("Dismiss") : qsTr("Close")
                flat: page.compactLayout
                onClicked: overlayDialog.close()
            }
        }

        contentItem: ListView {
            objectName: overlayDialog.listName
            implicitHeight: contentHeight
            clip: true
            model: overlayDialog.choices
            QQC.ScrollBar.vertical: QQC.ScrollBar {}
            delegate: ContrastCheckDelegate {
                id: choice
                required property var modelData
                width: ListView.view.width
                height: page.compactLayout ? Math.max(46, implicitHeight) : implicitHeight
                leftPadding: page.compactLayout ? 24 : rightPadding
                rightPadding: page.compactLayout ? 18 : Kirigami.Units.smallSpacing
                spacing: 12
                font.pixelSize: page.compactLayout ? 16 : Kirigami.Units.gridUnit * 0.8
                objectName: overlayDialog.choicePrefix + modelData.key
                text: modelData.title
                icon.source: page.compactLayout ? modelData.overlayIcon : ""
                icon.width: 24
                icon.height: 24
                icon.color: "transparent"
                checked: overlayDialog.selection.includes(modelData.key)
                onToggled: overlayDialog.choiceToggled(modelData.key, checked)
            }
        }
    }

    PoiOverlayDialog {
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
        id: poiCategoriesDialog
        objectName: "poiCategoriesDialog"
        title: qsTr("POI categories")
        listName: "poiCategoriesList"
        choicePrefix: "poiCategoryChoice-"
        choices: visible ? page.mapView.search.filterableCategories() : []
        selection: page.mapView.poiCategories
        onChoiceToggled: (key, checked) => page.mapView.setPoiCategory(key, checked)
    }

    QQC.Dialog {
        id: mapMode
        objectName: "mapModeDialog"
        title: qsTr("Map mode")
        modal: true
        focus: true
        anchors.centerIn: QQC.Overlay.overlay
        width: page.compactLayout ? QQC.Overlay.overlay?.width ?? page.width
                                  : Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        height: page.compactLayout ? QQC.Overlay.overlay?.height ?? page.height : implicitHeight
        margins: page.compactLayout ? 0 : Kirigami.Units.largeSpacing
        padding: page.compactLayout ? 0 : Kirigami.Units.largeSpacing
        property int selectedMode: MapView.Day
        readonly property color actionColor: Kirigami.Theme.backgroundColor.hslLightness < 0.5
            ? "#e09a38" : "#965900"
        readonly property var modes: [
            { name: qsTr("Day"), mode: MapView.Day, glyph: "day",
              summary: qsTr("Always displays the map in a light theme, ideal for daytime visibility.") },
            { name: qsTr("Night"), mode: MapView.Night, glyph: "night",
              summary: qsTr("Always displays the map in a dark theme, suited for nighttime or low-light conditions.") },
            { name: qsTr("Automatic (sunrise and sunset)"), compactName: qsTr("Sunrise and sunset"),
              mode: MapView.Automatic, glyph: "sunset",
              summary: qsTr("Automatically switches between day and night themes based on local sunrise and sunset times.") },
            { name: qsTr("Light sensor"), mode: MapView.LightSensor, glyph: "light_sensor",
              summary: qsTr("Uses the device's light sensor to toggle between light and dark themes according to ambient light levels.") },
            { name: qsTr("App theme"), mode: MapView.AppTheme, glyph: "mode_app_theme",
              summary: qsTr("Uses the app's color scheme for the map.") }
        ]
        readonly property var modeChoice: modes.find(choice => choice.mode === selectedMode)

        function chooseMode(mode) {
            selectedMode = mode
            page.mapView.previewMapMode(mode)
        }

        function applyMode() {
            page.mapView.palette = selectedMode
            accept()
        }

        onAboutToShow: {
            modeSettings.contentY = 0
            chooseMode(page.mapView.palette)
        }
        onClosed: page.mapView.endMapModePreview()
        header: RowLayout {
            spacing: 8
            QQC.ToolButton {
                objectName: page.compactLayout ? "cancelMapMode" : ""
                visible: page.compactLayout
                text: qsTr("Cancel")
                display: QQC.AbstractButton.IconOnly
                icon.source: Qt.resolvedUrl(Kirigami.Theme.backgroundColor.hslLightness < 0.5
                                            ? "drawer-close-dark.svg" : "drawer-close-light.svg")
                icon.color: Kirigami.Theme.textColor
                Layout.preferredWidth: 48
                Layout.preferredHeight: 52
                onClicked: mapMode.reject()
            }
            QQC.Label {
                Layout.fillWidth: true
                Layout.margins: page.compactLayout ? 0 : Kirigami.Units.largeSpacing
                Layout.rightMargin: Kirigami.Units.largeSpacing
                font.pixelSize: page.compactLayout ? 20 : Kirigami.Units.gridUnit
                font.bold: true
                wrapMode: Text.Wrap
                text: mapMode.title
                Accessible.role: Accessible.Heading
            }
        }
        footer: Loader {
            sourceComponent: page.compactLayout ? compactMapModeFooter : desktopMapModeFooter

            Component {
                id: desktopMapModeFooter
                QQC.DialogButtonBox {
                    standardButtons: QQC.DialogButtonBox.Cancel
                    Component.onCompleted: standardButton(QQC.DialogButtonBox.Cancel).objectName = "cancelMapMode"
                    onRejected: mapMode.reject()
                    QQC.Button {
                        objectName: "applyMapMode"
                        text: qsTr("Apply")
                        QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ApplyRole
                        onClicked: mapMode.applyMode()
                    }
                }
            }

            Component {
                id: compactMapModeFooter
                RowLayout {
                    QQC.Button {
                        id: applyButton
                        objectName: "applyMapMode"
                        text: qsTr("Apply")
                        enabled: mapMode.selectedMode !== page.mapView.palette
                        Layout.fillWidth: true
                        Layout.minimumHeight: 40
                        Layout.margins: 16
                        background: Rectangle {
                            radius: 4
                            color: applyButton.enabled ? mapMode.actionColor
                                : Qt.alpha(Kirigami.Theme.textColor, 0.10)
                            opacity: applyButton.down ? 0.8 : 1
                            border.color: Kirigami.Theme.textColor
                            border.width: applyButton.visualFocus ? 1 : 0
                        }
                        contentItem: QQC.Label {
                            text: applyButton.text
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            font.bold: true
                            color: !applyButton.enabled ? Kirigami.Theme.disabledTextColor
                                : mapMode.actionColor.hslLightness > 0.5 ? "#201a12" : "white"
                        }
                        onClicked: mapMode.applyMode()
                    }
                }
            }
        }
        contentItem: ColumnLayout {
            id: mapModeContent
            spacing: page.compactLayout ? 0 : Kirigami.Units.smallSpacing
            Item {
                id: modePreview
                objectName: "mapModePreview"
                Layout.fillWidth: true
                Layout.preferredHeight: page.compactLayout ? mapModeContent.height * 0.57
                                                          : Kirigami.Units.gridUnit * 6
                Binding {
                    target: page.mapView
                    property: "parent"
                    value: modePreview
                    when: mapMode.visible
                }
            }
            Flickable {
                id: modeSettings
                objectName: "mapModeSettings"
                visible: page.compactLayout
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: width
                contentHeight: settingsColumn.implicitHeight + 32
                boundsBehavior: Flickable.StopAtBounds
                clip: true
                QQC.ScrollBar.vertical: QQC.ScrollBar {}

                ColumnLayout {
                    id: settingsColumn
                    x: 16
                    y: 16
                    width: Math.max(0, modeSettings.width - 32)
                    spacing: 16

                    RowLayout {
                        Layout.fillWidth: true
                        QQC.Label {
                            text: mapMode.title
                            font.pixelSize: 16
                            font.bold: true
                        }
                        QQC.Label {
                            Layout.fillWidth: true
                            horizontalAlignment: mirrored ? Text.AlignLeft : Text.AlignRight
                            wrapMode: Text.Wrap
                            text: mapMode.modeChoice.compactName ?? mapMode.modeChoice.name
                            font.pixelSize: 16
                            opacity: 0.75
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        Repeater {
                            model: page.compactLayout ? mapMode.modes : []
                            QQC.RadioButton {
                                id: segment
                                required property var modelData
                                objectName: "mapMode" + modelData.mode
                                text: modelData.compactName ?? modelData.name
                                checked: mapMode.selectedMode === modelData.mode
                                focusPolicy: Qt.StrongFocus
                                Layout.fillWidth: true
                                Layout.preferredWidth: 1
                                Layout.minimumHeight: 40
                                padding: 0
                                indicator: null
                                background: Rectangle {
                                    color: segment.checked || segment.down || segment.visualFocus
                                        ? Qt.alpha(mapMode.actionColor, 0.14) : "transparent"
                                    border.color: segment.checked || segment.visualFocus
                                        ? mapMode.actionColor : Qt.alpha(Kirigami.Theme.textColor, 0.20)
                                }
                                contentItem: Item {
                                    Kirigami.Icon {
                                        anchors.centerIn: parent
                                        width: 24
                                        height: 24
                                        source: Qt.resolvedUrl("mode-" + segment.modelData.glyph
                                                               + (segment.checked ? "_filled.svg" : ".svg"))
                                        isMask: true
                                        color: segment.checked ? Kirigami.Theme.textColor : mapMode.actionColor
                                    }
                                }
                                onClicked: mapMode.chooseMode(modelData.mode)
                            }
                        }
                    }

                    QQC.Label {
                        objectName: "compactMapModeDescription"
                        Layout.fillWidth: true
                        text: mapMode.modeChoice.summary
                        wrapMode: Text.Wrap
                        font.pixelSize: 16
                        opacity: 0.75
                    }
                }
            }
            Repeater {
                model: page.compactLayout ? [] : mapMode.modes
                    .slice().sort((first, second) => first.mode - second.mode)
                QQC.RadioDelegate {
                    required property var modelData
                    Layout.fillWidth: true
                    objectName: "mapMode" + modelData.mode
                    text: modelData.name
                    checked: mapMode.selectedMode === modelData.mode
                    onClicked: mapMode.chooseMode(modelData.mode)
                }
            }
            QQC.Label {
                objectName: "desktopMapModeDescription"
                visible: !page.compactLayout
                Layout.fillWidth: true
                text: mapMode.modeChoice?.summary ?? ""
                wrapMode: Text.Wrap
            }
        }
    }

    QQC.Dialog {
        id: wikipediaLanguages
        objectName: "wikipediaLanguagesDialog"
        title: qsTr("Wikipedia languages")
        modal: true
        anchors.centerIn: QQC.Overlay.overlay
        margins: Kirigami.Units.largeSpacing
        width: Math.min(QQC.Overlay.overlay.width - 2 * margins, Kirigami.Units.gridUnit * 22)
        height: Math.min(QQC.Overlay.overlay.height - 2 * margins, Kirigami.Units.gridUnit * 26)
        standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
        Component.onCompleted: {
            standardButton(QQC.Dialog.Ok).objectName = "applyWikipediaLanguages"
            standardButton(QQC.Dialog.Cancel).objectName = "cancelWikipediaLanguages"
        }
        property var selected: []
        onAboutToShow: {
            selected = Array.from(page.mapView.wikipediaLanguages)
            wikipediaLanguageSearch.clear()
        }
        onAccepted: page.mapView.wikipediaLanguages = selected
        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                text: qsTr("Choose which article languages to show on the map. Leave all unchecked to show every language.")
                wrapMode: Text.Wrap
            }
            QQC.TextField {
                id: wikipediaLanguageSearch
                objectName: "wikipediaLanguageSearch"
                Layout.fillWidth: true
                placeholderText: qsTr("Search languages")
                Accessible.name: placeholderText
                onTextChanged: wikipediaLanguageList.positionViewAtBeginning()
            }
            QQC.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                ListView {
                    id: wikipediaLanguageList
                    objectName: "wikipediaLanguageList"
                    clip: true
                    model: {
                        const languages = page.mapView.wikipediaLanguageOptions()
                        const query = wikipediaLanguageSearch.text.trim().toLocaleLowerCase()
                        return query ? languages.filter(language =>
                            language.name.toLocaleLowerCase().includes(query)
                            || language.id.toLowerCase() === query) : languages
                    }
                    delegate: Item {
                        required property var modelData
                        width: wikipediaLanguageList.width
                        height: languageChoice.implicitHeight
                        QQC.CheckDelegate {
                            id: languageChoice
                            x: Kirigami.Units.largeSpacing * 2
                            width: Math.max(0, parent.width - 4 * Kirigami.Units.largeSpacing)
                            objectName: "wikipediaLanguage-" + modelData.id
                            text: modelData.name
                            checked: wikipediaLanguages.selected.includes(modelData.id)
                            Rectangle {
                                parent: languageChoice.indicator
                                anchors.fill: parent
                                radius: 4
                                color: "transparent"
                                border.width: 1
                                border.color: Qt.rgba(wikipediaLanguages.Kirigami.Theme.textColor.r,
                                                      wikipediaLanguages.Kirigami.Theme.textColor.g,
                                                      wikipediaLanguages.Kirigami.Theme.textColor.b, 0.65)
                                visible: languageChoice.enabled && !languageChoice.checked
                                         && wikipediaLanguages.Kirigami.Theme.backgroundColor.hslLightness < 0.5
                                Accessible.ignored: true
                            }
                            onToggled: {
                                wikipediaLanguages.selected = checked
                                    ? [...wikipediaLanguages.selected, modelData.id]
                                    : wikipediaLanguages.selected.filter(id => id !== modelData.id)
                            }
                        }
                    }
                }
            }
        }
    }

    QQC.Dialog {
        id: appearance
        objectName: "mapAppearanceDialog"
        title: qsTr("Map appearance")
        modal: true
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        property string styleError: ""
        function preview() {
            if (styleChoice.currentIndex >= 0 && magnifier.currentIndex >= 0 && textScale.currentIndex >= 0
                    && !page.mapView.previewMapAppearance(styleChoice.currentValue, magnifier.currentValue, textScale.currentValue))
                styleError = qsTr("Unable to preview this map appearance.")
        }
        onAboutToShow: {
            styleChoice.currentIndex = styleChoice.indexOfValue(page.mapView.mapStyle)
            magnifier.selectValue(page.mapView.mapMagnifier)
            textScale.selectValue(page.mapView.mapTextScale)
            styleError = ""
            preview()
        }
        onClosed: page.mapView.endMapAppearancePreview()
        footer: QQC.DialogButtonBox {
            standardButtons: QQC.DialogButtonBox.Cancel
            onRejected: appearance.reject()
            QQC.Button {
                objectName: "applyMapAppearance"
                text: qsTr("Apply")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ApplyRole
                onClicked: {
                    if (page.mapView.setMapAppearance(styleChoice.currentValue, magnifier.currentValue,
                                                        textScale.currentValue))
                        appearance.accept()
                    else
                        appearance.styleError = qsTr("Unable to apply this map appearance.")
                }
            }
        }

        contentItem: ColumnLayout {
            Item {
                id: appearancePreview
                objectName: "mapAppearancePreview"
                Layout.fillWidth: true
                Layout.preferredHeight: Kirigami.Units.gridUnit * 5
                Binding {
                    target: page.mapView
                    property: "parent"
                    value: appearancePreview
                    when: appearance.visible
                }
            }
            QQC.Label { text: qsTr("Map style") }
            QQC.ComboBox {
                id: styleChoice
                objectName: "mapStyleChoice"
                Layout.fillWidth: true
                Accessible.name: qsTr("Map style")
                model: page.mapView.mapStyles.filter(style =>
                    style.id !== "skimap" || page.skiEnabled || style.id === page.mapView.mapStyle)
                textRole: "name"
                valueRole: "id"
                onActivated: appearance.preview()
                delegate: QQC.ItemDelegate {
                    required property int index
                    required property var modelData
                    objectName: "mapStyle-" + modelData.id
                    width: styleChoice.width
                    text: modelData.name
                    highlighted: styleChoice.highlightedIndex === index
                }
            }
            RowLayout {
                Layout.fillWidth: true
                QQC.Button {
                    objectName: "importMapStyle"
                    text: qsTr("Import style…")
                    icon.name: "document-open"
                    onClicked: stylePicker.open()
                }
                QQC.Button {
                    objectName: "removeMapStyle"
                    text: qsTr("Remove")
                    icon.name: "edit-delete"
                    visible: styleChoice.currentIndex >= 0 && page.mapView.isExternalMapStyle(styleChoice.currentValue)
                    enabled: styleChoice.currentValue !== page.mapView.mapStyle
                    onClicked: {
                        removeStyle.styleId = styleChoice.currentValue
                        removeStyle.styleName = styleChoice.currentText
                        removeStyle.open()
                    }
                }
            }
            QQC.Label {
                objectName: "mapStyleError"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                visible: text.length > 0
                text: appearance.styleError
                color: Kirigami.Theme.negativeTextColor
            }
            QQC.Label { text: qsTr("Map magnifier") }
            ScaleChoice {
                id: magnifier
                objectName: "mapMagnifier"
                Accessible.name: qsTr("Map magnifier")
                choices: [25, 33, 50, 75, 100, 125, 150, 200, 300, 400]
                onActivated: appearance.preview()
            }
            QQC.Label { text: qsTr("Text size") }
            ScaleChoice {
                id: textScale
                objectName: "mapTextScale"
                Accessible.name: qsTr("Text size")
                choices: [33, 50, 75, 100, 125, 150, 200, 300]
                onActivated: appearance.preview()
            }
        }
    }

    FileDialog {
        id: stylePicker
        objectName: "mapStylePicker"
        title: qsTr("Choose an OsmAnd rendering style")
        nameFilters: [qsTr("OsmAnd rendering styles (*.render.xml)")]
        onAccepted: {
            const id = page.mapView.importMapStyle(selectedFile)
            appearance.styleError = page.mapView.mapStyleError
            if (id.length > 0) {
                styleChoice.currentIndex = styleChoice.indexOfValue(id)
                appearance.preview()
            }
        }
    }

    QQC.Dialog {
        id: terrainPaletteEditor
        objectName: "terrainPaletteEditor"
        title: qsTr("Edit terrain palette")
        modal: true
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        height: Math.min(page.height - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 27)
        property bool secondary: false
        onAboutToShow: {
            secondary = false
            paletteText.text = page.mapView.terrainPaletteText(false)
            paletteError.visible = false
        }
        footer: QQC.DialogButtonBox {
            QQC.Button {
                text: qsTr("Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
                onClicked: terrainPaletteEditor.close()
            }
            QQC.Button {
                objectName: "saveTerrainPalette"
                text: qsTr("Save")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ActionRole
                onClicked: {
                    if (page.mapView.saveTerrainPaletteText(paletteText.text, terrainPaletteEditor.secondary))
                        terrainPaletteEditor.close()
                    else {
                        paletteError.text = qsTr("Could not save the palette. Check the values and file permissions.")
                        paletteError.visible = true
                    }
                }
            }
        }
        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("One value and RGB or RGBA components per line. Comments begin with #.")
            }
            QQC.ComboBox {
                visible: page.mapView.terrainMode === MapView.Hillshade
                model: [qsTr("Hillshade"), qsTr("Hillshade color")]
                onActivated: {
                    if (paletteText.text !== page.mapView.terrainPaletteText(terrainPaletteEditor.secondary)) {
                        paletteError.text = qsTr("Save or cancel before changing the palette file.")
                        paletteError.visible = true
                        currentIndex = terrainPaletteEditor.secondary ? 1 : 0
                        return
                    }
                    terrainPaletteEditor.secondary = currentIndex === 1
                    paletteText.text = page.mapView.terrainPaletteText(terrainPaletteEditor.secondary)
                    paletteError.visible = false
                }
            }
            QQC.Label {
                id: paletteError
                objectName: "terrainPaletteError"
                visible: false
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Could not save the palette. Check the values and file permissions.")
            }
            QQC.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                QQC.TextArea {
                    id: paletteText
                    objectName: "terrainPaletteText"
                    selectByMouse: true
                    wrapMode: TextEdit.NoWrap
                }
            }
        }
    }

    QQC.Dialog {
        id: removeStyle
        objectName: "removeMapStyleDialog"
        title: qsTr("Remove map style?")
        modal: true
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.Cancel
        property string styleId: ""
        property string styleName: ""
        onOpened: standardButton(QQC.Dialog.Yes).objectName = "confirmRemoveMapStyle"
        contentItem: QQC.Label {
            text: qsTr("Remove the imported copy of %1?").arg(removeStyle.styleName)
            wrapMode: Text.Wrap
        }
        onAccepted: {
            const removed = page.mapView.removeMapStyle(styleId)
            appearance.styleError = page.mapView.mapStyleError
            if (removed) {
                styleChoice.currentIndex = styleChoice.indexOfValue(page.mapView.mapStyle)
                appearance.preview()
            }
        }
    }

    component ScaleChoice: QQC.ComboBox {
        id: scale
        required property var choices
        Layout.fillWidth: true
        function selectValue(value) {
            model = choices.includes(value)
                ? choices : choices.concat([value]).sort((a, b) => a - b)
            currentIndex = indexOfValue(value)
        }
        displayText: currentIndex < 0 ? "" : qsTr("%1%").arg(currentValue)
        delegate: QQC.ItemDelegate {
            required property int index
            required property int modelData
            objectName: scale.objectName + "-" + modelData
            width: scale.width
            text: qsTr("%1%").arg(modelData)
            highlighted: scale.highlightedIndex === index
        }
    }

    FileDialog {
        id: rasterPicker
        objectName: "rasterDatabasePicker"
        title: qsTr("Choose an OsmAnd raster database")
        nameFilters: [qsTr("OsmAnd raster databases (*.sqlitedb)")]
        onAccepted: rasterSourceDialog.useSource(selectedFile)
    }

    FolderDialog {
        id: rasterFolderPicker
        objectName: "rasterFolderPicker"
        title: qsTr("Choose a folder containing downloaded tiles")
        onAccepted: rasterSourceDialog.useSource(selectedFolder)
    }

    QQC.Dialog {
        id: rasterSourceDialog
        objectName: "rasterSourceDialog"
        property int role: MapView.BaseRaster
        property string sourceError
        property var downloadedSources: []

        function choose(role) {
            rasterSourceDialog.role = role
            sourceError = ""
            downloadedSources = (page.downloads ? page.downloads.installedRasterSources() : [])
                .concat(page.mapView.pluginRasterSources())
            open()
        }

        function useSource(url) {
            if (!page.mapView.setLocalRasterSource(role, url)) {
                sourceError = qsTr("No readable OsmAnd tiles were found in this source.")
                return
            }
            activate(url ? MapView.LocalRaster : MapView.OsmAndHd)
            accept()
        }

        function activate(source) {
            if (role === MapView.BaseRaster) {
                page.mapView.mapSource = source
            } else if (role === MapView.OverlayRaster) {
                page.mapView.rasterOverlay = true
            } else {
                page.mapView.rasterUnderlay = true
            }
        }

        title: role === MapView.BaseRaster ? qsTr("Raster map source")
            : role === MapView.OverlayRaster ? qsTr("Overlay source") : qsTr("Underlay source")
        modal: true
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        standardButtons: QQC.Dialog.Cancel
        contentItem: QQC.ScrollView {
            implicitHeight: Math.min(sourceColumn.implicitHeight, page.height * 0.65)
            contentWidth: availableWidth
            ColumnLayout {
            id: sourceColumn
            width: parent.width
            Repeater {
                model: rasterSourceDialog.downloadedSources
                QQC.Button {
                    required property var modelData
                    objectName: "downloadedRasterSource"
                    Layout.fillWidth: true
                    text: modelData.title
                    onClicked: rasterSourceDialog.useSource(modelData.url)
                }
            }
            QQC.Button {
                objectName: "chooseRasterDatabase"
                Layout.fillWidth: true
                text: qsTr("Open OsmAnd raster database…")
                onClicked: rasterPicker.open()
            }
            QQC.Button {
                objectName: "chooseRasterFolder"
                Layout.fillWidth: true
                text: qsTr("Open tile folder…")
                onClicked: rasterFolderPicker.open()
            }
            QQC.Button {
                Layout.fillWidth: true
                text: qsTr("Use OsmAnd HD (online)")
                onClicked: rasterSourceDialog.useSource("")
            }
            QQC.Button {
                objectName: "browseOnlineRaster"
                Layout.fillWidth: true
                visible: page.onlineRasterSources !== null
                text: qsTr("Online map sources…")
                onClicked: {
                    rasterSourceDialog.close()
                    onlineSourcesDialog.choose(rasterSourceDialog.role)
                }
            }
            QQC.Label {
                objectName: "rasterSourceError"
                Layout.fillWidth: true
                visible: text.length > 0
                text: rasterSourceDialog.sourceError
                wrapMode: Text.Wrap
            }
            }
        }
    }

    QQC.Dialog {
        id: onlineSourcesDialog
        objectName: "onlineSourcesDialog"
        property int role: MapView.BaseRaster
        property bool requested: false

        function choose(role) {
            onlineSourcesDialog.role = role
            open()
            if (!requested) {
                requested = true
                page.onlineRasterSources.refresh()
            }
        }

        function select(name) {
            if (!page.onlineRasterSources.install(name)
                    || !page.mapView.setOnlineRasterSource(role, page.onlineRasterSources, name))
                return
            if (role === MapView.BaseRaster)
                page.mapView.mapSource = MapView.OnlineRaster
            else if (role === MapView.OverlayRaster)
                page.mapView.rasterOverlay = true
            else
                page.mapView.rasterUnderlay = true
            accept()
        }

        title: qsTr("Online map sources")
        modal: true
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 26)
        height: Math.min(page.height - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 30)
        padding: Kirigami.Units.largeSpacing
        standardButtons: QQC.Dialog.Cancel
        contentItem: ColumnLayout {
            RowLayout {
                QQC.Button {
                    objectName: "refreshOnlineRaster"
                    text: qsTr("Refresh sources")
                    enabled: page.onlineRasterSources && !page.onlineRasterSources.loading
                    onClicked: page.onlineRasterSources.refresh()
                }
                QQC.BusyIndicator {
                    visible: running
                    running: onlineSourcesDialog.visible && !!page.onlineRasterSources && page.onlineRasterSources.loading
                }
            }
            QQC.Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: page.onlineRasterSources ? page.onlineRasterSources.error : ""
                wrapMode: Text.Wrap
            }
            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: onlineSourcesDialog.visible ? page.onlineRasterSources : null
                QQC.ScrollBar.vertical: QQC.ScrollBar {}
                delegate: QQC.ItemDelegate {
                    required property string sourceName
                    required property string sourceId
                    required property bool installed
                    objectName: "onlineRasterSource-" + sourceId
                    width: ListView.view.width
                    text: installed ? sourceName : qsTr("Install %1").arg(sourceName)
                    onClicked: onlineSourcesDialog.select(sourceId)
                }
            }
        }
    }

    FileDialog {
        id: terrainPicker
        title: qsTr("Choose elevation GeoTIFFs")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("GeoTIFF files (*.tif *.tiff)")]
        onAccepted: {
            terrainSettings.invalidFiles = !page.mapView.setTerrainFiles(selectedFiles)
        }
    }

    QQC.Dialog {
        id: terrainSettings
        objectName: "terrainSettings"
        property bool invalidFiles: false
        title: qsTr("Terrain overlay")
        onAboutToShow: page.mapView.refreshTerrainPalettes()
        modal: true
        standardButtons: QQC.Dialog.Close
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: page.mapView.terrainFiles.length
                    ? qsTr("Elevation files: %1").arg(page.mapView.terrainFiles.length)
                    : qsTr("Choose one or more Web Mercator (EPSG:3857) elevation GeoTIFFs.")
            }
            QQC.Label {
                Layout.fillWidth: true
                visible: terrainSettings.invalidFiles
                wrapMode: Text.Wrap
                text: qsTr("Could not open the selected files as Web Mercator elevation GeoTIFFs.")
            }
            QQC.Label {
                Layout.fillWidth: true
                visible: page.mapView.terrainMode !== MapView.NoTerrain && page.mapView.terrainFiles.length === 0
                wrapMode: Text.Wrap
                text: qsTr("Terrain data is unavailable. Choose elevation files to display the overlay.")
            }
            RowLayout {
                QQC.Button {
                    text: qsTr("Choose files")
                    onClicked: terrainPicker.open()
                }
                QQC.Button {
                    text: qsTr("Remove files")
                    enabled: page.mapView.terrainFiles.length > 0
                    onClicked: {
                        page.mapView.setTerrainFiles([])
                        terrainSettings.invalidFiles = false
                    }
                }
            }
            QQC.Button {
                objectName: "useDownloadedElevationFiles"
                text: qsTr("Use downloaded elevation files")
                enabled: terrainSettings.visible && page.downloads && page.downloads.installedElevationFiles().length > 0
                onClicked: terrainSettings.invalidFiles = !page.mapView.setTerrainFiles(page.downloads.installedElevationFiles())
            }
            QQC.ComboBox {
                id: terrainMode
                objectName: "terrainMode"
                Layout.fillWidth: true
                Accessible.name: qsTr("Terrain mode")
                textRole: "name"
                valueRole: "mode"
                model: [
                    { name: qsTr("Off"), mode: MapView.NoTerrain },
                    { name: qsTr("Hillshade"), mode: MapView.Hillshade },
                    { name: qsTr("Slope"), mode: MapView.Slope },
                    { name: qsTr("Altitude"), mode: MapView.Altitude }
                ]
                currentIndex: indexOfValue(page.mapView.terrainMode)
                onActivated: page.mapView.terrainMode = currentValue
                delegate: QQC.ItemDelegate {
                    required property int index
                    required property var modelData
                    objectName: "terrainMode" + modelData.mode
                    width: terrainMode.width
                    text: modelData.name
                    highlighted: terrainMode.highlightedIndex === index
                }
            }
            QQC.Button {
                objectName: "terrainAppearance"
                Layout.fillWidth: true
                enabled: page.mapView.terrainMode !== MapView.NoTerrain
                text: qsTr("Adjust palette, opacity and zoom")
                onClicked: terrainAppearance.open()
            }
        }
    }

    QQC.Dialog {
        id: terrainAppearance
        objectName: "terrainAppearanceDialog"
        title: qsTr("Terrain appearance")
        modal: true
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        standardButtons: QQC.Dialog.Apply | QQC.Dialog.Cancel
        property string originalPalette
        property int originalOpacity
        property int originalMinimum
        property int originalMaximum
        property bool applied: false
        onAboutToShow: {
            applied = false
            originalPalette = page.mapView.requestedTerrainPalette
            originalOpacity = page.mapView.terrainOpacity
            originalMinimum = page.mapView.terrainMinimumZoom
            originalMaximum = page.mapView.terrainMaximumZoom
        }
        onApplied: { applied = true; close() }
        onClosed: {
            if (!applied) {
                page.mapView.terrainPalette = originalPalette
                page.mapView.terrainOpacity = originalOpacity
                page.mapView.setTerrainZoomRange(originalMinimum, originalMaximum)
            }
        }
        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                visible: page.mapView.requestedTerrainPalette !== "" && page.mapView.terrainPalette === ""
                wrapMode: Text.Wrap
                text: qsTr("The selected palette is unavailable. The default palette is shown.")
            }
            QQC.ComboBox {
                id: terrainPalette
                objectName: "terrainPalette"
                Layout.fillWidth: true
                visible: count > 1
                Accessible.name: qsTr("Terrain palette")
                textRole: "name"
                valueRole: "key"
                model: page.mapView.terrainPalettes
                currentIndex: indexOfValue(page.mapView.terrainPalette)
                onActivated: page.mapView.terrainPalette = currentValue
                delegate: QQC.ItemDelegate {
                    required property int index
                    required property var modelData
                    objectName: "terrainPaletteOption" + modelData.key
                    width: terrainPalette.width
                    text: modelData.name
                    highlighted: terrainPalette.highlightedIndex === index
                }
            }
            QQC.Button {
                objectName: "editTerrainPalette"
                text: qsTr("Edit palette")
                visible: page.mapView.terrainPalette !== ""
                onClicked: terrainPaletteEditor.open()
            }
            RowLayout {
                enabled: page.mapView.terrainMode !== MapView.NoTerrain
                QQC.Label { text: qsTr("Opacity") }
                QQC.Slider {
                    objectName: "terrainOpacity"
                    Layout.fillWidth: true
                    Accessible.name: qsTr("Terrain opacity")
                    from: 0
                    to: 100
                    stepSize: 1
                    value: page.mapView.terrainOpacity
                    onMoved: page.mapView.terrainOpacity = value
                }
                QQC.Label { text: qsTr("%1%").arg(page.mapView.terrainOpacity) }
            }
            RowLayout {
                enabled: page.mapView.terrainMode !== MapView.NoTerrain
                QQC.Label { text: qsTr("Zoom") }
                QQC.SpinBox {
                    objectName: "terrainMinimumZoom"
                    Accessible.name: qsTr("Minimum terrain zoom")
                    from: 4
                    to: page.mapView.terrainMaximumZoom
                    value: page.mapView.terrainMinimumZoom
                    onValueModified: page.mapView.terrainMinimumZoom = value
                }
                QQC.Label { text: qsTr("to") }
                QQC.SpinBox {
                    objectName: "terrainMaximumZoom"
                    Accessible.name: qsTr("Maximum terrain zoom")
                    from: page.mapView.terrainMinimumZoom
                    to: 19
                    value: page.mapView.terrainMaximumZoom
                    onValueModified: page.mapView.terrainMaximumZoom = value
                }
            }
        }
    }

    QQC.Dialog {
        id: coordinateGrid
        objectName: "coordinateGridDialog"
        title: qsTr("Coordinates grid")
        modal: true
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        property color dayColor
        property color nightColor
        property string formatId
        property var pendingFormat: null
        onAboutToShow: {
            showGrid.checked = page.mapView.coordinateGridEnabled
            pendingFormat = null
            formatId = page.mapView.coordinateGridFormat
            minimumZoom.value = page.mapView.coordinateGridMinimum
            maximumZoom.value = page.mapView.coordinateGridMaximum
            labelPosition.currentIndex = page.mapView.coordinateGridCentered ? 1 : 0
            dayColor = page.mapView.coordinateGridDayColor
            nightColor = page.mapView.coordinateGridNightColor
        }
        footer: QQC.DialogButtonBox {
            standardButtons: QQC.DialogButtonBox.Cancel
            onRejected: coordinateGrid.reject()
            QQC.Button {
                objectName: "applyCoordinateGrid"
                text: qsTr("Apply")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ApplyRole
                enabled: minimumZoom.value <= maximumZoom.value
                onClicked: {
                    if (page.mapView.setCoordinateGrid(showGrid.checked, coordinateGrid.formatId,
                                                       minimumZoom.value, maximumZoom.value,
                                                       labelPosition.currentIndex === 1,
                                                       coordinateGrid.dayColor, coordinateGrid.nightColor))
                        coordinateGrid.accept()
                }
            }
        }
        ColumnLayout {
            width: parent.width
            QQC.Switch {
                id: showGrid
                objectName: "showCoordinateGrid"
                text: qsTr("Show on map")
            }
            QQC.Label { text: qsTr("Coordinate format") }
            QQC.ComboBox {
                id: gridFormat
                objectName: "coordinateGridFormat"
                Layout.fillWidth: true
                model: coordinateGrid.pendingFormat
                    ? page.mapView.coordinateGridFormats.concat([coordinateGrid.pendingFormat])
                    : page.mapView.coordinateGridFormats
                currentIndex: model.findIndex(choice => choice.id === coordinateGrid.formatId)
                textRole: "title"
                valueRole: "id"
                onActivated: coordinateGrid.formatId = currentValue
                Accessible.name: qsTr("Coordinate format")
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    objectName: "coordinateGridFormat" + modelData.id
                    width: gridFormat.width
                    text: modelData.title
                }
            }
            QQC.Button {
                objectName: "browseProjectedGridFormats"
                Layout.fillWidth: true
                text: qsTr("Projected coordinate systems…")
                onClicked: projectedGridFormats.open()
            }
            QQC.Label { text: qsTr("Zoom levels") }
            RowLayout {
                QQC.SpinBox {
                    id: minimumZoom
                    objectName: "coordinateGridMinimum"
                    from: 0
                    to: 22
                    editable: true
                    Accessible.name: qsTr("Minimum zoom level")
                }
                QQC.Label { text: "–" }
                QQC.SpinBox {
                    id: maximumZoom
                    objectName: "coordinateGridMaximum"
                    from: 0
                    to: 22
                    editable: true
                    Accessible.name: qsTr("Maximum zoom level")
                }
            }
            QQC.Label { text: qsTr("Label position") }
            QQC.ComboBox {
                id: labelPosition
                objectName: "coordinateGridLabelPosition"
                Layout.fillWidth: true
                model: [qsTr("Map edges"), qsTr("Center of the map")]
                Accessible.name: qsTr("Label position")
            }
            RowLayout {
                QQC.Button {
                    text: qsTr("Day color")
                    onClicked: {
                        gridColor.day = true
                        gridColor.selectedColor = coordinateGrid.dayColor
                        gridColor.open()
                    }
                }
                Rectangle {
                    Layout.preferredWidth: Kirigami.Units.gridUnit
                    Layout.preferredHeight: Kirigami.Units.gridUnit
                    color: coordinateGrid.dayColor
                }
                QQC.Button {
                    text: qsTr("Night color")
                    onClicked: {
                        gridColor.day = false
                        gridColor.selectedColor = coordinateGrid.nightColor
                        gridColor.open()
                    }
                }
                Rectangle {
                    Layout.preferredWidth: Kirigami.Units.gridUnit
                    Layout.preferredHeight: Kirigami.Units.gridUnit
                    color: coordinateGrid.nightColor
                }
            }
        }
        ColorDialog {
            id: gridColor
            property bool day
            title: day ? qsTr("Day color") : qsTr("Night color")
            onAccepted: {
                if (day)
                    coordinateGrid.dayColor = selectedColor
                else
                    coordinateGrid.nightColor = selectedColor
            }
        }
    }

    ProjectedFormatsDialog {
        id: projectedGridFormats
        findFormats: query => page.mapView.searchProjectedGridFormats(query)
        onChosen: (formatId, title) => {
            if (!page.mapView.coordinateGridFormats.some(choice => choice.id === formatId))
                coordinateGrid.pendingFormat = { id: formatId, title: title }
            coordinateGrid.formatId = formatId
        }
    }

    QQC.Dialog {
        id: distanceByTap
        objectName: "distanceByTapDialog"
        title: qsTr("Distance by tap")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        standardButtons: QQC.Dialog.Close

        ColumnLayout {
            width: parent.width
            QQC.Switch {
                objectName: "showDistanceByTap"
                text: qsTr("Show distance by tap")
                checked: page.mapView.distanceByTap
                onToggled: page.mapView.distanceByTap = checked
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
        model: [
            { section: qsTr("Map source"), name: qsTr("Offline vector maps"), mapSource: MapView.OfflineVector },
            { section: qsTr("Map source"), name: qsTr("OsmAnd HD (online)"), mapSource: MapView.OsmAndHd },
            { section: qsTr("Map source"), onlineRaster: true },
            { section: qsTr("Map source"), localRaster: true },
            { section: qsTr("Raster layers"), rasterLayers: true },
            { section: qsTr("Map appearance"), appearance: true },
            { section: qsTr("Terrain"), contours: true },
            { section: qsTr("Terrain"), terrainOverlay: true },
            { section: qsTr("Terrain"), name: qsTr("Depth contours"), attributeGroup: "depth" },
            { section: qsTr("Map mode"), mapMode: true },
            { section: qsTr("Map appearance"), language: true },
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
            { section: qsTr("Show on map"), coordinateGrid: true },
            { section: qsTr("Show on map"), distanceByTap: true },
            { section: qsTr("Show on map"), routeLayers: true },
            { section: qsTr("Show on map"), panoramax: true },
            { section: qsTr("Show on map"), mapillary: true },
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
        section.delegate: Kirigami.Heading {
            required property string section
            level: 2
            text: section
            padding: Kirigami.Units.smallSpacing
            leftPadding: padding + configurationList.scrollBarGutter
            rightPadding: leftPadding
        }
        delegate: Loader {
            id: entry
            required property var modelData
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.max(0, configurationList.width - 2 * configurationList.scrollBarGutter)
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
                QQC.ItemDelegate {
                    objectName: "coordinateGrid"
                    text: qsTr("Coordinates grid")
                    onClicked: coordinateGrid.open()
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
                    QQC.ComboBox {
                        id: contourZoom
                        objectName: "contourZoom"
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
                        delegate: QQC.ItemDelegate {
                            required property int index
                            required property var modelData
                            objectName: "contourZoom" + modelData.zoom
                            width: contourZoom.width
                            text: modelData.label
                            highlighted: contourZoom.highlightedIndex === index
                        }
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
                    objectName: "onlineRasterSource"
                    text: page.mapView.onlineBaseTitle || qsTr("Online map sources…")
                    checked: page.mapView.mapSource === MapView.OnlineRaster
                    onClicked: {
                        if (page.mapView.onlineBaseTitle.length > 0 && page.mapView.mapSource !== MapView.OnlineRaster)
                            page.mapView.mapSource = MapView.OnlineRaster
                        else
                            onlineSourcesDialog.choose(MapView.BaseRaster)
                    }
                }
            }

            Component {
                id: localRasterEntry
                ContrastRadioDelegate {
                    objectName: "localRasterSource"
                    text: page.mapView.localBaseTitle || qsTr("Local raster map…")
                    checked: page.mapView.mapSource === MapView.LocalRaster
                    onClicked: {
                        if (page.mapView.localBaseTitle.length > 0 && page.mapView.mapSource !== MapView.LocalRaster)
                            page.mapView.mapSource = MapView.LocalRaster
                        else
                            rasterSourceDialog.choose(MapView.BaseRaster)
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
                        onClicked: rasterSourceDialog.choose(MapView.OverlayRaster)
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
                        onClicked: rasterSourceDialog.choose(MapView.UnderlayRaster)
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
