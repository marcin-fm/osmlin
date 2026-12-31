pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin
import "FocusVisibility.js" as FocusVisibility

QQC.Dialog {
    id: mapMode
    objectName: "mapModeDialog"
    required property MapView mapView
    required property ApplicationProfiles profiles
    required property bool compactLayout
    required property real pageWidth
    required property real pageHeight

    Component.onDestruction: mapView.endMapModePreview()
    Connections {
        target: mapMode.profiles
        function onActiveChanged() {
            if (mapMode.opened)
                mapMode.reject()
        }
    }
    title: qsTranslate("ConfigureMapPage", "Map mode")
    modal: true
    focus: true
    anchors.centerIn: QQC.Overlay.overlay
    width: mapMode.compactLayout ? QQC.Overlay.overlay?.width ?? mapMode.pageWidth
                              : Math.min(mapMode.pageWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
    height: mapMode.compactLayout ? QQC.Overlay.overlay?.height ?? mapMode.pageHeight : implicitHeight
    margins: mapMode.compactLayout ? 0 : Kirigami.Units.largeSpacing
    padding: mapMode.compactLayout ? 0 : Kirigami.Units.largeSpacing
    property int selectedMode: MapView.Day
    readonly property color actionColor: Kirigami.Theme.backgroundColor.hslLightness < 0.5
        ? "#e09a38" : "#965900"
    readonly property var modes: [
        { name: qsTranslate("ConfigureMapPage", "Day"), mode: MapView.Day, glyph: "day",
          summary: qsTranslate("ConfigureMapPage", "Always displays the map in a light theme, ideal for daytime visibility.") },
        { name: qsTranslate("ConfigureMapPage", "Night"), mode: MapView.Night, glyph: "night",
          summary: qsTranslate("ConfigureMapPage", "Always displays the map in a dark theme, suited for nighttime or low-light conditions.") },
        { name: qsTranslate("ConfigureMapPage", "Automatic (sunrise and sunset)"), compactName: qsTranslate("ConfigureMapPage", "Sunrise and sunset"),
          mode: MapView.Automatic, glyph: "sunset",
          summary: qsTranslate("ConfigureMapPage", "Automatically switches between day and night themes based on local sunrise and sunset times.") },
        { name: qsTranslate("ConfigureMapPage", "Light sensor"), mode: MapView.LightSensor, glyph: "light_sensor",
          summary: qsTranslate("ConfigureMapPage", "Uses the device's light sensor to toggle between light and dark themes according to ambient light levels.") },
        { name: qsTranslate("ConfigureMapPage", "App theme"), mode: MapView.AppTheme, glyph: "mode_app_theme",
          summary: qsTranslate("ConfigureMapPage", "Uses the app's color scheme for the map.") }
    ]
    readonly property var modeChoice: modes.find(choice => choice.mode === selectedMode)

    function chooseMode(mode) {
        selectedMode = mode
        mapMode.mapView.previewMapMode(mode)
    }

    function applyMode() {
        mapMode.mapView.palette = selectedMode
        accept()
    }

    onAboutToShow: {
        modeSettings.contentY = 0
        chooseMode(mapMode.mapView.palette)
    }
    onClosed: mapMode.mapView.endMapModePreview()
    header: RowLayout {
        spacing: 8
        QQC.ToolButton {
            objectName: mapMode.compactLayout ? "cancelMapMode" : ""
            visible: mapMode.compactLayout
            text: qsTranslate("ConfigureMapPage", "Cancel")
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
            Layout.margins: mapMode.compactLayout ? 0 : Kirigami.Units.largeSpacing
            Layout.rightMargin: Kirigami.Units.largeSpacing
            font.pixelSize: mapMode.compactLayout ? 20 : Kirigami.Units.gridUnit
            font.bold: true
            wrapMode: Text.Wrap
            text: mapMode.title
            Accessible.role: Accessible.Heading
        }
    }
    footer: Loader {
        sourceComponent: mapMode.compactLayout ? compactMapModeFooter : desktopMapModeFooter

        Component {
            id: desktopMapModeFooter
            QQC.DialogButtonBox {
                standardButtons: QQC.DialogButtonBox.Cancel
                Component.onCompleted: standardButton(QQC.DialogButtonBox.Cancel).objectName = "cancelMapMode"
                onRejected: mapMode.reject()
                QQC.Button {
                    objectName: "applyMapMode"
                    text: qsTranslate("ConfigureMapPage", "Apply")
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
                    text: qsTranslate("ConfigureMapPage", "Apply")
                    enabled: mapMode.selectedMode !== mapMode.mapView.palette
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
        spacing: mapMode.compactLayout ? 0 : Kirigami.Units.smallSpacing
        Item {
            id: modePreview
            objectName: "mapModePreview"
            Layout.fillWidth: true
            Layout.preferredHeight: mapMode.compactLayout ? mapModeContent.height * 0.57
                                                      : Kirigami.Units.gridUnit * 6
            Binding {
                target: mapMode.mapView
                property: "parent"
                value: modePreview
                when: mapMode.visible
            }
        }
        Flickable {
            id: modeSettings
            objectName: "mapModeSettings"
            visible: mapMode.compactLayout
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
                        model: mapMode.compactLayout ? mapMode.modes : []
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
                            onActiveFocusChanged: FocusVisibility.reveal(modeSettings, segment)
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
            model: mapMode.compactLayout ? [] : mapMode.modes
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
            visible: !mapMode.compactLayout
            Layout.fillWidth: true
            text: mapMode.modeChoice?.summary ?? ""
            wrapMode: Text.Wrap
        }
    }
}
