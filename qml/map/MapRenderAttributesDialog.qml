pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "mapRenderAttributesDialog"

    required property MapView mapView
    property string group

    title: group === "details" ? qsTr("Details")
        : group === "hide" ? qsTr("Hide")
        : group === "depth" ? qsTr("Depth contours")
        : group === "transport" ? qsTr("Transport lines")
        : qsTr("Other map attributes")
    modal: true
    parent: QQC.Overlay.overlay
    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min((parent?.width ?? Kirigami.Units.gridUnit * 24) - 2 * Kirigami.Units.largeSpacing,
                    Kirigami.Units.gridUnit * 24)
    height: Math.min(implicitHeight, (QQC.Overlay.overlay?.height ?? Kirigami.Units.gridUnit * 24)
                    - 2 * Kirigami.Units.largeSpacing)
    standardButtons: QQC.Dialog.Close

    contentItem: QQC.ScrollView {
        objectName: "mapRenderAttributesScroll"
        clip: true
        contentWidth: availableWidth
        implicitHeight: choices.implicitHeight

        ColumnLayout {
            id: choices
            width: parent.width
            spacing: 0

            Repeater {
                model: dialog.visible ? (dialog.mapView.renderAttributeGroups[dialog.group] || []) : []
                delegate: ColumnLayout {
                    id: row
                    required property var modelData
                    readonly property string attribute: modelData.id
                    readonly property string value: dialog.mapView.renderAttributes[attribute] || ""
                    visible: dialog.group !== "depth" || row.modelData.boolean
                        || dialog.mapView.renderAttributes.depthContours === "true"
                    Layout.fillWidth: true
                    spacing: 0

                    QQC.SwitchDelegate {
                        id: attributeSwitch
                        objectName: row.attribute
                        Layout.fillWidth: true
                        visible: row.modelData.boolean
                        text: row.modelData.name
                        Accessible.description: row.modelData.description
                        checked: row.value === "true"
                        property bool verticalTouchSwipe: false
                        PointHandler {
                            acceptedDevices: PointerDevice.TouchScreen
                            property point origin
                            onActiveChanged: {
                                if (active) {
                                    origin = point.scenePosition
                                    attributeSwitch.verticalTouchSwipe = false
                                } else {
                                    Qt.callLater(() => attributeSwitch.verticalTouchSwipe = false)
                                }
                            }
                            onPointChanged: {
                                if (active && Math.abs(point.scenePosition.y - origin.y) > Kirigami.Units.gridUnit
                                        && Math.abs(point.scenePosition.y - origin.y) > Math.abs(point.scenePosition.x - origin.x))
                                    attributeSwitch.verticalTouchSwipe = true
                            }
                        }
                        onToggled: {
                            if (verticalTouchSwipe) {
                                checked = Qt.binding(() => row.value === "true")
                                return
                            }
                            dialog.mapView.setRenderAttribute(row.attribute, checked ? "true" : "false")
                        }
                    }

                    QQC.Label {
                        Layout.fillWidth: true
                        Layout.leftMargin: Kirigami.Units.largeSpacing
                        Layout.rightMargin: Kirigami.Units.largeSpacing
                        visible: !row.modelData.boolean
                        text: row.modelData.name
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                    }

                    QQC.ComboBox {
                        objectName: "mapAttribute-" + row.attribute
                        Layout.fillWidth: true
                        Layout.leftMargin: Kirigami.Units.largeSpacing
                        Layout.rightMargin: Kirigami.Units.largeSpacing
                        Layout.bottomMargin: Kirigami.Units.smallSpacing
                        visible: !row.modelData.boolean
                        Accessible.name: row.modelData.name
                        Accessible.description: row.modelData.description
                        model: [qsTr("Default"), ...row.modelData.values]
                        currentIndex: Math.max(0, row.modelData.values.indexOf(row.value) + 1)
                        onActivated: index => dialog.mapView.setRenderAttribute(
                            row.attribute, index === 0 ? "" : row.modelData.values[index - 1])
                    }

                    QQC.ComboBox {
                        objectName: "streetLightingTiming"
                        Layout.fillWidth: true
                        Layout.leftMargin: Kirigami.Units.largeSpacing
                        Layout.rightMargin: Kirigami.Units.largeSpacing
                        visible: row.modelData.nightOption && row.value === "true"
                        Accessible.name: qsTr("Show street lighting")
                        model: [qsTr("Always"), qsTr("Night map only")]
                        currentIndex: dialog.mapView.renderAttributes.streetLightingNight === "true" ? 1 : 0
                        onActivated: index => dialog.mapView.setRenderAttribute("streetLightingNight", index === 1 ? "true" : "")
                    }
                }
            }
        }
    }
}
