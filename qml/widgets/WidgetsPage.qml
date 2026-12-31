pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "widgetsPage"

    required property ApplicationProfiles profiles
    property AverageSpeed averageSpeed
    property bool compactLayout: false
    property string initialPanel: ""
    property string initialLayout: "portrait"
    property bool vehicleMetricsAvailable: false
    property bool externalSensorsAvailable: false
    property bool developmentAvailable: false
    property bool recordingAvailable: false
    signal closeRequested

    component WidgetCheckBox: QQC.CheckBox {
        id: control
        contentItem: QQC.Label {
            objectName: "widgetCheckboxLabel"
            text: control.text
            font: control.font
            wrapMode: Text.Wrap
            color: control.enabled ? page.Kirigami.Theme.textColor
                                   : Qt.rgba(page.Kirigami.Theme.textColor.r, page.Kirigami.Theme.textColor.g,
                                             page.Kirigami.Theme.textColor.b, 0.72)
            verticalAlignment: Text.AlignVCenter
            leftPadding: control.mirrored ? 0 : control.indicator.width + control.spacing
            rightPadding: control.mirrored ? control.indicator.width + control.spacing : 0
        }
        Rectangle {
            objectName: "widgetCheckboxOutline"
            parent: control.indicator
            anchors.fill: parent
            radius: 4
            color: "transparent"
            border.width: 1
            border.color: Qt.rgba(page.Kirigami.Theme.textColor.r, page.Kirigami.Theme.textColor.g,
                                  page.Kirigami.Theme.textColor.b, control.enabled ? 0.65 : 0.55)
            visible: control.checkState === Qt.Unchecked
                     && (!control.enabled || page.Kirigami.Theme.backgroundColor.hslLightness < 0.5)
        }
        Text {
            objectName: "disabledWidgetCheckmark"
            parent: control.indicator
            anchors.centerIn: parent
            text: "✓"
            font.pixelSize: parent.height * 0.75
            font.bold: true
            color: page.Kirigami.Theme.backgroundColor.hslLightness < 0.5 ? "white" : "#18232b"
            visible: !control.enabled && control.checkState === Qt.Checked
            Accessible.ignored: true
        }
    }

    readonly property var panels: [
        {id: "left", title: qsTr("Left panel")},
        {id: "right", title: qsTr("Right panel")},
        {id: "top", title: qsTr("Top panel")},
        {id: "bottom", title: qsTr("Bottom panel")}
    ]

    readonly property var solarEvents: [
        {id: "", title: qsTr("Next event")},
        {id: "day_night_mode_sunrise", title: qsTr("Sunrise")},
        {id: "day_night_mode_sunset", title: qsTr("Sunset")}
    ]

    readonly property var orderedWidgetsForLayout: {
        const revision = page.profiles.widgets
        return page.profiles.widgetsForLayout(layoutChoice.currentValue)
    }

    title: qsTr("Configure widgets")
    actions: [
        Kirigami.Action {
            text: qsTr("Back")
            icon.name: "go-previous"
            onTriggered: page.closeRequested()
        },
        Kirigami.Action {
            objectName: "resetMapWidgets"
            text: qsTr("Restore defaults")
            icon.name: "edit-undo"
            onTriggered: resetConfirmation.open()
        }
    ]

    QQC.Dialog {
        id: resetConfirmation
        objectName: "resetWidgetsConfirmation"
        parent: QQC.Overlay.overlay
        title: qsTr("Configure widgets")
        modal: true
        margins: page.compactLayout ? 0 : Kirigami.Units.largeSpacing
        x: (parent.width - width) / 2
        y: page.compactLayout ? parent.height - height : (parent.height - height) / 2
        width: page.compactLayout ? parent.width
                                  : Math.min(parent.width - 2 * margins, Kirigami.Units.gridUnit * 22)
        height: Math.min(implicitHeight, parent.height - 2 * margins)

        contentItem: QQC.Label {
            text: qsTr("Reset all widget settings for this profile to their defaults?")
            wrapMode: Text.Wrap
        }

        footer: QQC.DialogButtonBox {
            QQC.Button {
                objectName: "cancelWidgetReset"
                text: qsTr("Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
            }
            QQC.Button {
                objectName: "confirmWidgetReset"
                text: qsTr("Reset")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
            }
        }

        onAccepted: page.profiles.resetWidgets()
        Connections {
            target: page.profiles
            function onActiveChanged() { resetConfirmation.close() }
        }
    }

    ColumnLayout {
        QQC.Button {
            id: panelOrderToggle
            objectName: "editWidgetPanelOrder"
            text: checked ? qsTr("Close panel order") : qsTr("Edit panel order")
            checkable: true
            checked: page.initialPanel !== ""
        }
        QQC.ComboBox {
            id: layoutChoice
            visible: panelOrderToggle.checked
            objectName: "widgetLayoutChoice"
            textRole: "title"
            valueRole: "id"
            currentIndex: page.initialLayout === "landscape" ? 1 : 0
            model: [{id: "portrait", title: qsTr("Portrait")},
                    {id: "landscape", title: qsTr("Landscape")}]
        }
        QQC.TabBar {
            id: panelTabs
            visible: (page.compactLayout || page.initialPanel !== "") && panelOrderToggle.checked
            Layout.fillWidth: true
            currentIndex: {
                const index = page.panels.findIndex(panel => panel.id === page.initialPanel)
                return index < 0 ? 1 : index
            }

            Repeater {
                model: page.panels
                delegate: QQC.TabButton {
                    id: panelTab
                    required property var modelData
                    objectName: "widgetPanelTab-" + modelData.id
                    text: modelData.title
                    Accessible.name: text
                    implicitHeight: Kirigami.Units.gridUnit * 3

                    contentItem: Item {
                        Rectangle {
                            anchors.centerIn: parent
                            width: Kirigami.Units.gridUnit * 0.9
                            height: Kirigami.Units.gridUnit * 1.3
                            radius: Kirigami.Units.smallSpacing / 2
                            color: "transparent"
                            border.color: panelTab.checked ? Kirigami.Theme.highlightColor : Kirigami.Theme.disabledTextColor
                            Rectangle {
                                anchors.left: panelTab.modelData.id === "right" ? undefined : parent.left
                                anchors.right: panelTab.modelData.id === "left" ? undefined : parent.right
                                anchors.top: panelTab.modelData.id === "bottom" ? undefined : parent.top
                                anchors.bottom: panelTab.modelData.id === "top" ? undefined : parent.bottom
                                width: parent.width / 3
                                height: parent.height / 3
                                color: parent.border.color
                            }
                        }
                    }
                }
            }
        }
        Repeater {
            model: page.panels
            delegate: ColumnLayout {
                id: panelSection
                required property var modelData
                required property int index
                Layout.fillWidth: true
                visible: panelOrderToggle.checked && ((!page.compactLayout && page.initialPanel === "")
                         || index === panelTabs.currentIndex)
                readonly property var orderedWidgets: page.orderedWidgetsForLayout
                    .filter(widget => widget.placement === modelData.id)
                Kirigami.Heading { text: panelSection.modelData.title; level: 3 }
                QQC.Label {
                    visible: page.compactLayout && panelSection.orderedWidgets.length === 0
                    Layout.fillWidth: true
                    text: qsTr("No widgets assigned to this panel")
                    wrapMode: Text.Wrap
                }
                Repeater {
                    model: panelSection.orderedWidgets
                    delegate: RowLayout {
                        id: panelRow
                        required property var modelData
                        required property int index
                        objectName: "panelWidget-" + modelData.id
                        readonly property bool widgetEnabled: modelData.enabled
                        Layout.fillWidth: true
                        Layout.minimumHeight: page.compactLayout ? Kirigami.Units.gridUnit * 2.5 : 0
                        QQC.Label {
                            Layout.fillWidth: true
                            text: panelRow.modelData.label
                            opacity: panelRow.modelData.enabled ? 1 : 0.6
                            wrapMode: Text.Wrap
                        }
                        QQC.ToolButton {
                            objectName: "panelMoveUp-" + panelRow.modelData.id
                            text: "↑"
                            Accessible.name: qsTr("Move %1 up in panel").arg(panelRow.modelData.label)
                            enabled: panelRow.index > 0
                            onClicked: page.profiles.moveWidgetInPanel(panelRow.modelData.id, -1, layoutChoice.currentValue)
                        }
                        QQC.ToolButton {
                            objectName: "panelMoveDown-" + panelRow.modelData.id
                            text: "↓"
                            Accessible.name: qsTr("Move %1 down in panel").arg(panelRow.modelData.label)
                            enabled: panelRow.index + 1 < panelSection.orderedWidgets.length
                            onClicked: page.profiles.moveWidgetInPanel(panelRow.modelData.id, 1, layoutChoice.currentValue)
                        }
                    }
                }
            }
        }
        Repeater {
            model: [{ key: "maneuvers", title: qsTr("Maneuvers") },
                    { key: "trip", title: qsTr("Trip information") },
                    { key: "location", title: qsTr("Location") },
                    { key: "coordinates", title: qsTr("Coordinates") },
                    { key: "markers", title: qsTr("Map markers") },
                    { key: "solar", title: qsTr("Sunrise and sunset") },
                    { key: "device", title: qsTr("Device information") },
                    { key: "recording", title: qsTr("Trip recording"), available: page.recordingAvailable },
                    { key: "obd", title: qsTr("Vehicle metrics"), available: page.vehicleMetricsAvailable },
                    { key: "sensors", title: qsTr("External sensors"), available: page.externalSensorsAvailable },
                    { key: "development", title: qsTr("Development"), available: page.developmentAvailable }
                ]
            delegate: ColumnLayout {
                id: section
                required property var modelData
                Layout.fillWidth: true
                readonly property var widgets: page.profiles.widgets.filter(widget => widget.panel === modelData.key)

                Kirigami.Heading {
                    text: section.modelData.title
                    level: 2
                }
                QQC.Label {
                    visible: section.modelData.available === false
                    text: qsTr("Enable the plugin to use these widgets. Saved settings are retained.")
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }

                Repeater {
                    model: section.widgets
                    delegate: RowLayout {
                        id: widgetRow
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true

                        WidgetCheckBox {
                            objectName: "showWidget-" + widgetRow.modelData.id
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: widgetRow.modelData.label
                            checked: widgetRow.modelData.enabled
                            enabled: section.modelData.available !== false
                            onToggled: page.profiles.setWidgetVisible(widgetRow.modelData.id, checked)
                        }
                        QQC.ToolButton {
                            objectName: "widgetFormat-" + widgetRow.modelData.id
                            visible: section.modelData.key === "coordinates"
                            icon.name: "configure"
                            Accessible.name: qsTr("Coordinate format for %1").arg(widgetRow.modelData.label)
                            onClicked: {
                                formatDialog.widgetId = widgetRow.modelData.id
                                const formats = page.profiles.coordinateFormatIds.slice()
                                if (widgetRow.modelData.format && !formats.includes(widgetRow.modelData.format))
                                    formats.push(widgetRow.modelData.format)
                                formatChoice.model = [{id: "", title: qsTr("Primary coordinate format")}].concat(
                                    formats.map(id => ({id: id, title: page.profiles.coordinateFormatTitle(id)})))
                                formatChoice.currentIndex = formatChoice.indexOfValue(widgetRow.modelData.format)
                                formatDialog.open()
                            }
                        }
                        QQC.ToolButton {
                            objectName: "solarWidgetSettings-" + widgetRow.modelData.id
                            visible: widgetRow.modelData.id === "day_night_mode_sun_position"
                            icon.name: "configure"
                            Accessible.name: qsTr("Sun position settings")
                            onClicked: {
                                const event = widgetRow.modelData.solarEvent
                                if (page.compactLayout) {
                                    solarMode.currentEvent = event
                                    solarMode.open()
                                } else {
                                    solarChoice.currentIndex = solarChoice.indexOfValue(event)
                                    solarDialog.open()
                                }
                            }
                        }
                        QQC.ToolButton {
                            objectName: "markerWidgetSettings-" + widgetRow.modelData.id
                            visible: section.modelData.key === "markers"
                            icon.name: "configure"
                            Accessible.name: qsTr("Settings for %1").arg(widgetRow.modelData.label)
                            onClicked: {
                                markerDialog.widgetId = widgetRow.modelData.id
                                markerMode.currentIndex = markerMode.indexOfValue(widgetRow.modelData.markerMode)
                                markerClick.currentIndex = markerClick.indexOfValue(widgetRow.modelData.markerClick)
                                markerDialog.open()
                            }
                        }
                        QQC.ToolButton {
                            objectName: "widgetAverageSpeedSettings-" + widgetRow.modelData.id
                            visible: widgetRow.modelData.id === "average_speed"
                            icon.name: "configure"
                            Accessible.name: qsTr("Average speed settings")
                            onClicked: {
                                averageSlider.value = widgetRow.modelData.interval < 60
                                    ? widgetRow.modelData.interval / 15 - 1
                                    : widgetRow.modelData.interval / 60 + 2
                                skipStops.checked = widgetRow.modelData.skipStops
                                averageDialog.open()
                            }
                        }
                        QQC.ToolButton {
                            objectName: "widgetPlacement-" + widgetRow.modelData.id
                            visible: widgetRow.modelData.placement !== undefined
                            icon.name: "view-split-left-right"
                            Accessible.name: qsTr("Panel for %1").arg(widgetRow.modelData.label)
                            onClicked: {
                                placementDialog.widgetId = widgetRow.modelData.id
                                placementChoice.currentIndex = placementChoice.indexOfValue(widgetRow.modelData.placement)
                                placementDialog.open()
                            }
                        }
                        QQC.ToolButton {
                            objectName: "moveWidgetUp-" + widgetRow.modelData.id
                            visible: widgetRow.modelData.placement === undefined
                            icon.name: "go-up"
                            Accessible.name: qsTr("Move %1 up").arg(widgetRow.modelData.label)
                            enabled: section.modelData.available !== false && widgetRow.index > 0
                            onClicked: page.profiles.moveWidget(widgetRow.modelData.id, -1)
                        }
                        QQC.ToolButton {
                            objectName: "moveWidgetDown-" + widgetRow.modelData.id
                            visible: widgetRow.modelData.placement === undefined
                            icon.name: "go-down"
                            Accessible.name: qsTr("Move %1 down").arg(widgetRow.modelData.label)
                            enabled: section.modelData.available !== false && widgetRow.index + 1 < section.widgets.length
                            onClicked: page.profiles.moveWidget(widgetRow.modelData.id, 1)
                        }
                    }
                }
            }
        }
    }

    QQC.Dialog {
        id: placementDialog
        objectName: "widgetPlacementDialog"
        property string widgetId
        title: qsTr("Widget panel")
        anchors.centerIn: QQC.Overlay.overlay
        modal: true
        standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
        Component.onCompleted: standardButton(QQC.Dialog.Ok).objectName = "widgetPlacementConfirm"
        onAccepted: page.profiles.setWidgetPlacement(widgetId, placementChoice.currentValue)
        contentItem: QQC.ComboBox {
            id: placementChoice
            objectName: "widgetPlacementChoice"
            textRole: "title"
            valueRole: "id"
            model: [{id: "left", title: qsTr("Left")}, {id: "right", title: qsTr("Right")},
                    {id: "top", title: qsTr("Top")}, {id: "bottom", title: qsTr("Bottom")}]
            delegate: QQC.ItemDelegate {
                required property int index
                required property var modelData
                objectName: "widgetPlacementOption-" + modelData.id
                text: modelData.title
                width: placementChoice.width
                highlighted: placementChoice.highlightedIndex === index
            }
        }
    }

    QQC.Dialog {
        id: markerDialog
        objectName: "markerWidgetSettingsDialog"
        property string widgetId
        title: qsTr("Map marker")
        anchors.centerIn: QQC.Overlay.overlay
        modal: true
        standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
        onAccepted: {
            page.profiles.setMarkerWidgetOption(widgetId, "mode", markerMode.currentValue)
            page.profiles.setMarkerWidgetOption(widgetId, "click", markerClick.currentValue)
        }
        contentItem: ColumnLayout {
            QQC.Label { text: qsTr("Display") }
            QQC.ComboBox {
                id: markerMode
                objectName: "markerWidgetMode"
                textRole: "title"
                valueRole: "id"
                model: [{id: "distance", title: qsTr("Distance")}, {id: "eta", title: qsTr("Estimated arrival time")}]
            }
            QQC.Label { text: qsTr("On tap") }
            QQC.ComboBox {
                id: markerClick
                objectName: "markerWidgetClick"
                textRole: "title"
                valueRole: "id"
                model: [{id: "switch", title: qsTr("Switch mode")}, {id: "location", title: qsTr("Go to marker location")}]
            }
        }
    }

    QQC.Dialog {
        id: averageDialog
        objectName: "averageSpeedSettingsDialog"
        title: qsTr("Average speed")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(Math.max(0, (QQC.Overlay.overlay?.width ?? 390)
                                 - Math.max(0, averageDialog.leftMargin) - Math.max(0, averageDialog.rightMargin)),
                        Kirigami.Units.gridUnit * 23)
        modal: true
        standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
        onAccepted: page.profiles.setAverageSpeedOptions(averageSlider.seconds, skipStops.checked)
        contentItem: ColumnLayout {
            QQC.Label { id: averageIntervalLabel; text: qsTr("Time interval: %1").arg(averageSlider.seconds < 60
                ? qsTr("%1 seconds").arg(averageSlider.seconds)
                : qsTr("%1 minutes").arg(averageSlider.seconds / 60)) }
            QQC.Slider {
                id: averageSlider
                objectName: "averageSpeedInterval"
                Accessible.name: averageIntervalLabel.text
                Layout.fillWidth: true
                from: 0
                to: 62
                stepSize: 1
                snapMode: QQC.Slider.SnapAlways
                readonly property int seconds: value < 3 ? (value + 1) * 15 : (value - 2) * 60
            }
            QQC.CheckBox {
                id: skipStops
                objectName: "averageSpeedSkipStops"
                text: qsTr("Skip stops")
            }
            QQC.Button {
                objectName: "resetAverageSpeed"
                text: qsTr("Reset average speed")
                onClicked: page.averageSpeed?.reset()
            }
        }
    }

    QQC.Dialog {
        id: solarDialog
        objectName: "solarWidgetSettingsDialog"
        title: qsTr("Sun position")
        anchors.centerIn: QQC.Overlay.overlay
        modal: true
        standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
        onAccepted: page.profiles.setSolarWidgetEvent(solarChoice.currentValue)
        contentItem: QQC.ComboBox {
            id: solarChoice
            objectName: "solarWidgetEvent"
            Accessible.name: qsTr("Solar event")
            textRole: "title"
            valueRole: "id"
            model: page.solarEvents
            delegate: QQC.ItemDelegate {
                required property var modelData
                objectName: "solarEvent-" + modelData.id
                width: solarChoice.width
                text: modelData.title
            }
        }
    }

    QQC.Dialog {
        id: solarMode
        objectName: "solarWidgetModeDialog"
        property string currentEvent
        title: qsTr("Mode")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(QQC.Overlay.overlay.width - 2 * Kirigami.Units.largeSpacing,
                        Kirigami.Units.gridUnit * 23)
        height: Math.min(implicitHeight, QQC.Overlay.overlay.height - 2 * Kirigami.Units.largeSpacing)
        modal: true

        contentItem: ListView {
            id: solarModes
            readonly property int rowHeight: Math.max(Kirigami.Units.gridUnit * 2.5,
                                                     Kirigami.Units.iconSizes.medium)
            implicitHeight: count * rowHeight
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            model: [page.solarEvents[0], page.solarEvents[2], page.solarEvents[1]]
            QQC.ScrollBar.vertical: QQC.ScrollBar {}

            delegate: QQC.RadioDelegate {
                required property var modelData
                objectName: "solarMode-" + modelData.id
                width: solarModes.width
                height: solarModes.rowHeight
                text: modelData.title
                checked: solarMode.currentEvent === modelData.id
                onClicked: {
                    if (page.profiles.setSolarWidgetEvent(modelData.id))
                        solarMode.accept()
                }
            }
        }
    }

    QQC.Dialog {
        id: formatDialog
        objectName: "widgetCoordinateFormatDialog"
        property string widgetId
        title: qsTr("Coordinate format")
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(Math.max(0, (QQC.Overlay.overlay?.width ?? 390)
                                 - Math.max(0, formatDialog.leftMargin) - Math.max(0, formatDialog.rightMargin)),
                        Kirigami.Units.gridUnit * 23)
        modal: true

        footer: QQC.DialogButtonBox {
            standardButtons: QQC.DialogButtonBox.Cancel
            onRejected: formatDialog.reject()
            QQC.Button {
                objectName: "applyWidgetCoordinateFormat"
                text: qsTr("Apply")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ApplyRole
                onClicked: {
                    if (page.profiles.setWidgetCoordinateFormat(formatDialog.widgetId, formatChoice.currentValue))
                        formatDialog.accept()
                }
            }
        }
        QQC.ComboBox {
            id: formatChoice
            objectName: "widgetCoordinateFormatChoice"
            textRole: "title"
            valueRole: "id"
            delegate: QQC.ItemDelegate {
                required property var modelData
                objectName: "widgetCoordinateFormat-" + modelData.id
                width: formatChoice.width
                text: modelData.title
            }
        }
    }
}
