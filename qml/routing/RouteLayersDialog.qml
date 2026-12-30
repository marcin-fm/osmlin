pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "routeLayersDialog"

    required property MapView mapView
    property bool compactLayout: false
    property string selectedLayerId: ""
    readonly property var selectedLayer: selectedLayerId
        ? mapView.routeLayerChoices.find(layer => layer.id === selectedLayerId) : null
    property real listPosition: 0
    readonly property var layerIcons: ({
        showCycleRoutes: "ic_action_bicycle_dark",
        showMtbRoutes: "ic_action_bicycle_dark",
        hikingRoutesOSMC: "ic_action_pedestrian_dark",
        alpineHiking: "ic_action_pedestrian_dark",
        pisteRoutes: "ic_action_skiing",
        horseRoutes: "ic_action_horse",
        whiteWaterSports: "ic_action_sail_boat_dark",
        showRunningRoutes: "ic_action_pedestrian_dark",
        showFitnessTrails: "ic_action_pedestrian_dark",
        showDirtbikeTrails: "ic_action_motorcycle_dark",
        showClimbingRoutes: "ic_action_pedestrian_dark"
    })

    title: selectedLayer?.name ?? qsTr("Routes")
    modal: true
    parent: QQC.Overlay.overlay
    x: (parent.width - width) / 2
    y: compactLayout ? parent.height - height : (parent.height - height) / 2
    margins: compactLayout ? 0 : Kirigami.Units.largeSpacing
    width: compactLayout ? parent.width
        : Math.min(parent.width - 2 * margins, Kirigami.Units.gridUnit * 24)
    height: Math.min(implicitHeight, parent.height - 2 * margins)
    padding: compactLayout ? 0 : Kirigami.Units.smallSpacing
    standardButtons: QQC.Dialog.Close
    onClosed: {
        selectedLayerId = ""
        listPosition = 0
        routeList.contentY = 0
    }

    function showDetails(layerId: string): void {
        listPosition = routeList.contentY
        selectedLayerId = layerId
        routeList.contentY = 0
    }

    function showList(): void {
        selectedLayerId = ""
        Qt.callLater(() => { routeList.contentY = listPosition })
    }

    component RouteToggle: ContrastSwitchDelegate {
        Layout.fillWidth: true
        implicitHeight: Kirigami.Units.gridUnit * 3.2
        leftPadding: Kirigami.Units.largeSpacing * 2
        rightPadding: leftPadding
    }

    contentItem: Flickable {
        id: routeList
        clip: true
        flickableDirection: Flickable.VerticalFlick
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: width
        contentHeight: choices.implicitHeight
        implicitHeight: choices.implicitHeight
        QQC.ScrollBar.vertical: QQC.ScrollBar {}

        ColumnLayout {
            id: choices
            width: routeList.width
            spacing: 0

            QQC.ItemDelegate {
                objectName: "routeLayerList"
                visible: dialog.selectedLayerId !== ""
                Layout.fillWidth: true
                icon.name: "go-previous"
                text: qsTr("Back to routes")
                onClicked: dialog.showList()
            }

            Repeater {
                model: dialog.visible ? dialog.mapView.routeLayerChoices : []
                delegate: ColumnLayout {
                    id: row
                    required property var modelData
                    readonly property string layerId: modelData.id
                    readonly property bool layerEnabled: (dialog.mapView.routeLayerSettings.enabled || []).includes(layerId)
                    readonly property string option: {
                        const saved = (dialog.mapView.routeLayerSettings.options || {})[layerId]
                        if (saved && modelData.defaultOption !== ""
                                && (layerId === "showCycleRoutes"
                                    || (modelData.options || []).some(choice => choice.value === saved)))
                            return saved
                        return modelData.defaultOption
                    }

                    Layout.fillWidth: true
                    visible: !dialog.selectedLayerId || dialog.selectedLayerId === layerId
                    spacing: 0

                    readonly property bool inDetails: dialog.selectedLayerId === layerId
                    readonly property bool hasOptions: row.modelData.defaultOption !== ""
                        || (row.layerId === "pisteRoutes" && !row.modelData.supported)

                    RowLayout {
                        visible: dialog.compactLayout
                        Layout.fillWidth: true
                        spacing: 0

                        RouteToggle {
                            id: toggle
                            objectName: "routeLayer-" + row.layerId
                            text: row.modelData.name
                            enabled: row.modelData.supported
                            checked: row.layerEnabled
                            VerticalTouchSwipeGuard { id: routeSwipe }
                            onToggled: {
                                if (routeSwipe.swiped) {
                                    checked = Qt.binding(() => row.layerEnabled)
                                    return
                                }
                                dialog.mapView.setRouteLayerEnabled(row.layerId, checked)
                            }

                            contentItem: RowLayout {
                                spacing: Kirigami.Units.largeSpacing
                                Kirigami.Icon {
                                    source: dialog.layerIcons[row.layerId]
                                        ? "qrc:/profile-icons/" + dialog.layerIcons[row.layerId] + ".svg" : ""
                                    isMask: true
                                    color: !toggle.enabled ? dialog.Kirigami.Theme.disabledTextColor
                                        : toggle.checked ? dialog.Kirigami.Theme.highlightColor
                                        : dialog.Kirigami.Theme.textColor
                                    Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                                    Layout.preferredHeight: width
                                    Accessible.ignored: true
                                }
                                QQC.Label {
                                    Layout.fillWidth: true
                                    Layout.leftMargin: toggle.mirrored ? toggle.indicator.width : 0
                                    Layout.rightMargin: toggle.mirrored ? 0 : toggle.indicator.width
                                    text: toggle.text
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        QQC.ToolButton {
                            objectName: "routeLayerDetails-" + row.layerId
                            visible: !row.inDetails && row.hasOptions
                            Layout.fillHeight: true
                            Layout.preferredWidth: Kirigami.Units.gridUnit * 2.7
                            icon.name: "view-more-horizontal-symbolic"
                            text: "⋯"
                            display: QQC.AbstractButton.IconOnly
                            Accessible.name: qsTr("Settings for %1").arg(row.modelData.name)
                            onClicked: dialog.showDetails(row.layerId)
                        }
                    }

                    QQC.SwitchDelegate {
                        objectName: !dialog.compactLayout ? "routeLayer-" + row.layerId : ""
                        visible: !dialog.compactLayout
                        Layout.fillWidth: true
                        text: row.modelData.name
                        enabled: row.modelData.supported
                        checked: row.layerEnabled
                        onToggled: dialog.mapView.setRouteLayerEnabled(row.layerId, checked)
                    }

                    QQC.CheckDelegate {
                        objectName: !dialog.compactLayout && row.layerId === "showCycleRoutes" ? "routeLayerNodes" : ""
                        Layout.fillWidth: true
                        visible: !dialog.compactLayout && row.layerEnabled && row.modelData.supported && row.option !== ""
                                 && row.layerId === "showCycleRoutes"
                        text: row.modelData.optionLabel || ""
                        checked: row.option === "true"
                        onToggled: dialog.mapView.setRouteLayerOption(row.layerId, checked ? "true" : "false")
                    }

                    RowLayout {
                        Layout.leftMargin: Kirigami.Units.largeSpacing
                        Layout.rightMargin: Kirigami.Units.largeSpacing
                        Layout.fillWidth: true
                        visible: !dialog.compactLayout && row.layerEnabled && row.modelData.supported && optionChoice.count > 0

                        QQC.Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: row.modelData.optionLabel || ""
                        }
                        QQC.ComboBox {
                            id: optionChoice
                            objectName: !dialog.compactLayout ? "routeLayerOption-" + row.layerId : ""
                            Accessible.name: row.modelData.optionLabel || ""
                            model: row.modelData.options || []
                            textRole: "name"
                            valueRole: "value"
                            currentValue: row.option
                            onActivated: dialog.mapView.setRouteLayerOption(row.layerId, currentValue)
                            delegate: QQC.ItemDelegate {
                                required property int index
                                required property var modelData
                                objectName: optionChoice.objectName + "-" + index
                                width: optionChoice.width
                                text: modelData.name
                                highlighted: optionChoice.highlightedIndex === index
                            }
                        }
                    }

                    ColumnLayout {
                        id: options
                        readonly property bool colorChoices: row.layerId === "showCycleRoutes" || row.layerId === "hikingRoutesOSMC"
                        readonly property var entries: row.layerId === "showCycleRoutes"
                            ? [{ value: "false", name: qsTr("Route") }, { value: "true", name: qsTr("Node networks") }]
                            : (row.modelData.options || [])
                        Layout.fillWidth: true
                        Layout.margins: Kirigami.Units.largeSpacing * 2
                        visible: row.inDetails && row.layerEnabled && row.modelData.supported
                            && row.modelData.defaultOption !== "" && entries.length > 0

                        Kirigami.Heading {
                            Layout.fillWidth: true
                            level: 3
                            text: options.colorChoices ? qsTr("Color routes by…") : row.modelData.optionLabel
                            wrapMode: Text.Wrap
                        }

                        GridLayout {
                            columns: options.colorChoices ? options.entries.length : 1
                            Layout.fillWidth: true
                            rowSpacing: 0
                            columnSpacing: 0

                            Repeater {
                                model: options.entries
                                delegate: QQC.RadioDelegate {
                                    id: choice
                                    required property int index
                                    required property var modelData
                                    objectName: dialog.compactLayout ? "routeLayerOption-" + row.layerId + "-" + index : ""
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 0
                                    Layout.minimumHeight: Kirigami.Units.gridUnit * 2.4
                                    autoExclusive: false
                                    checked: row.option === modelData.value
                                    text: modelData.name
                                    background: Rectangle {
                                        color: (options.colorChoices && choice.checked) || choice.down || choice.hovered
                                            ? Qt.alpha(dialog.Kirigami.Theme.highlightColor, 0.18) : "transparent"
                                        border.color: choice.visualFocus || (options.colorChoices && choice.checked)
                                            ? dialog.Kirigami.Theme.highlightColor
                                            : options.colorChoices
                                                ? Qt.alpha(dialog.Kirigami.Theme.textColor, 0.3) : "transparent"
                                    }
                                    contentItem: QQC.Label {
                                        text: choice.text
                                        wrapMode: Text.Wrap
                                        verticalAlignment: Text.AlignVCenter
                                        horizontalAlignment: options.colorChoices ? Text.AlignHCenter : Text.AlignLeading
                                        leftPadding: !options.colorChoices && choice.mirrored ? choice.indicator.width : 0
                                        rightPadding: !options.colorChoices && !choice.mirrored ? choice.indicator.width : 0
                                    }
                                    Binding {
                                        target: choice.indicator
                                        property: "visible"
                                        value: !options.colorChoices
                                    }
                                    onClicked: {
                                        dialog.mapView.setRouteLayerOption(row.layerId, modelData.value)
                                        checked = Qt.binding(() => row.option === modelData.value)
                                    }
                                    Rectangle {
                                        parent: choice.indicator
                                        anchors.fill: parent
                                        radius: width / 2
                                        color: "transparent"
                                        border.color: Qt.alpha(dialog.Kirigami.Theme.textColor, 0.65)
                                        visible: !choice.checked && dialog.Kirigami.Theme.backgroundColor.hslLightness < 0.5
                                        Accessible.ignored: true
                                    }
                                }
                            }
                        }
                    }

                    QQC.Button {
                        objectName: row.layerId === "pisteRoutes" ? "switchToWinterRouteStyle" : ""
                        Layout.leftMargin: Kirigami.Units.largeSpacing
                        Layout.rightMargin: Kirigami.Units.largeSpacing
                        Layout.fillWidth: true
                        visible: row.layerId === "pisteRoutes" && !row.modelData.supported
                            && (!dialog.compactLayout || row.inDetails)
                        text: qsTr("Switch to Winter and ski")
                        onClicked: dialog.mapView.setMapAppearance(
                            "skimap", dialog.mapView.mapMagnifier, dialog.mapView.mapTextScale)
                    }

                    QQC.Label {
                        Layout.leftMargin: Kirigami.Units.largeSpacing
                        Layout.rightMargin: Kirigami.Units.largeSpacing
                        Layout.fillWidth: true
                        visible: !row.modelData.supported && row.layerId !== "pisteRoutes"
                        wrapMode: Text.Wrap
                        color: Kirigami.Theme.disabledTextColor
                        text: qsTr("Unavailable in this map style.")
                    }

                    Kirigami.Separator {
                        visible: dialog.compactLayout && !row.inDetails
                        Layout.fillWidth: true
                        Layout.leftMargin: Kirigami.Units.largeSpacing * 2
                    }
                }
            }
            QQC.Label {
                Layout.fillWidth: true
                visible: dialog.visible && !dialog.selectedLayerId && dialog.mapView.routeClassChoices.length > 0
                text: qsTr("Route details")
            }
            Repeater {
                model: dialog.visible ? dialog.mapView.routeClassChoices : []
                ContrastSwitchDelegate {
                    required property var modelData
                    visible: !dialog.selectedLayerId
                    Layout.fillWidth: true
                    leftPadding: Kirigami.Units.largeSpacing * (1 + modelData.depth)
                    objectName: "routeClass-" + modelData.id
                    text: modelData.name
                    checked: {
                        const values = dialog.mapView.routeLayerSettings.classes || {}
                        return values[modelData.id] === undefined ? modelData.defaultEnabled : values[modelData.id]
                    }
                    onToggled: dialog.mapView.setRouteClassEnabled(modelData.id, checked)
                }
            }
        }
    }
}
