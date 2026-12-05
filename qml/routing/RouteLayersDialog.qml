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

    title: qsTr("Routes")
    modal: true
    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 24)
    height: Math.min(implicitHeight, parent.height - 2 * Kirigami.Units.largeSpacing)
    standardButtons: QQC.Dialog.Close

    contentItem: QQC.ScrollView {
        clip: true
        contentWidth: availableWidth
        implicitHeight: choices.implicitHeight

        ColumnLayout {
            id: choices
            width: parent.width
            spacing: 0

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
                    spacing: 0

                    QQC.SwitchDelegate {
                        objectName: "routeLayer-" + row.layerId
                        Layout.fillWidth: true
                        text: row.modelData.name
                        enabled: row.modelData.supported
                        checked: row.layerEnabled
                        onToggled: dialog.mapView.setRouteLayerEnabled(row.layerId, checked)
                    }

                    QQC.CheckDelegate {
                        objectName: row.layerId === "showCycleRoutes" ? "routeLayerNodes" : ""
                        Layout.fillWidth: true
                        visible: row.layerEnabled && row.modelData.supported && row.option !== ""
                                 && row.layerId === "showCycleRoutes"
                        text: row.modelData.optionLabel || ""
                        checked: row.option === "true"
                        onToggled: dialog.mapView.setRouteLayerOption(row.layerId, checked ? "true" : "false")
                    }

                    RowLayout {
                        Layout.leftMargin: Kirigami.Units.largeSpacing
                        Layout.rightMargin: Kirigami.Units.largeSpacing
                        Layout.fillWidth: true
                        visible: row.layerEnabled && row.modelData.supported && optionChoice.count > 0

                        QQC.Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            text: row.modelData.optionLabel || ""
                        }
                        QQC.ComboBox {
                            id: optionChoice
                            objectName: "routeLayerOption-" + row.layerId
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

                    QQC.Button {
                        objectName: row.layerId === "pisteRoutes" ? "switchToWinterRouteStyle" : ""
                        Layout.leftMargin: Kirigami.Units.largeSpacing
                        Layout.rightMargin: Kirigami.Units.largeSpacing
                        Layout.fillWidth: true
                        visible: row.layerId === "pisteRoutes" && !row.modelData.supported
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
                }
            }
            QQC.Label {
                Layout.fillWidth: true
                visible: dialog.visible && dialog.mapView.routeClassChoices.length > 0
                text: qsTr("Route details")
            }
            Repeater {
                model: dialog.visible ? dialog.mapView.routeClassChoices : []
                QQC.SwitchDelegate {
                    required property var modelData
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
