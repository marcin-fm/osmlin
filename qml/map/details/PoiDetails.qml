pragma ComponentBehavior: Bound
pragma Translator: "PlacePanel"

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

ColumnLayout {
    id: root

    required property var osmPoi
    signal copyRequested(string text)
    signal contactChoicesRequested(var choices)

    visible: Object.keys(osmPoi.names ?? ({})).length > 0
             || Object.keys(osmPoi.alternateNames ?? ({})).length > 0
             || (osmPoi.description ?? "").length > 0
             || (osmPoi.openingHours ?? "").length > 0
             || (osmPoi.contacts ?? []).length > 0

    Repeater {
        model: [
            { title: qsTr("Names"), entries: root.osmPoi.names ?? ({}) },
            { title: qsTr("Alternate names"), entries: root.osmPoi.alternateNames ?? ({}) }
        ]
        delegate: ColumnLayout {
            id: namesGroup
            required property var modelData
            readonly property var keys: Object.keys(modelData.entries).sort()
            visible: keys.length > 0
            Layout.fillWidth: true
            QQC.Button {
                id: namesButton
                objectName: namesGroup.modelData.title === qsTr("Names") ? "poiNames" : "poiAlternateNames"
                text: namesGroup.modelData.title + " (" + namesGroup.keys.length + ")"
                checkable: true
                Accessible.role: Accessible.Button
                Accessible.name: namesButton.text
                Accessible.description: checked ? qsTr("Expanded") : qsTr("Collapsed")
            }
            QQC.ScrollView {
                visible: namesButton.checked
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(namesColumn.implicitHeight, Kirigami.Units.gridUnit * 6)
                clip: true
                contentWidth: availableWidth
                Column {
                    id: namesColumn
                    width: parent.width
                    Repeater {
                        model: namesButton.checked ? namesGroup.keys : []
                        delegate: RowLayout {
                            required property string modelData
                            width: namesColumn.width
                            QQC.Label {
                                id: nameLabel
                                objectName: (namesGroup.modelData.title === qsTr("Names") ? "poiName-" : "poiAlternateName-") + modelData
                                Layout.fillWidth: true
                                text: (modelData || qsTr("Local")) + ": " + namesGroup.modelData.entries[modelData]
                                wrapMode: Text.Wrap
                                TapHandler {
                                    onLongPressed: root.copyRequested(nameLabel.text)
                                }
                            }
                            QQC.Button {
                                objectName: (namesGroup.modelData.title === qsTr("Names") ? "copyPoiName-" : "copyPoiAlternateName-") + modelData
                                text: qsTr("Copy")
                                Accessible.name: qsTr("Copy %1").arg(nameLabel.text)
                                onClicked: root.copyRequested(nameLabel.text)
                            }
                        }
                    }
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        visible: (root.osmPoi.description ?? "").length > 0
        QQC.Label {
            id: poiDescription
            objectName: "poiDescription"
            Layout.fillWidth: true
            text: root.osmPoi.description ?? ""
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            TapHandler {
                onLongPressed: root.copyRequested(poiDescription.text)
            }
        }
        QQC.Button {
            objectName: "copyPoiDescription"
            text: qsTr("Copy")
            Accessible.name: qsTr("Copy description")
            onClicked: root.copyRequested(poiDescription.text)
        }
    }

    RowLayout {
        Layout.fillWidth: true
        visible: (root.osmPoi.openingHours ?? "").length > 0
        QQC.Label {
            id: openingHoursLabel
            objectName: "poiOpeningHours"
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: {
                if (!visible)
                    return ""
                const hours = qsTr("Opening hours: %1").arg(root.osmPoi.openingHours)
                if (typeof root.osmPoi.openNow !== "boolean")
                    return hours
                return (root.osmPoi.openNow ? qsTr("Open now") : qsTr("Closed now")) + "\n" + hours
            }
            wrapMode: Text.Wrap
            TapHandler {
                onLongPressed: root.copyRequested(openingHoursLabel.text)
            }
        }
        QQC.ToolButton {
            objectName: "copyPoiOpeningHours"
            text: qsTr("Copy opening hours")
            Accessible.name: text
            icon.name: "edit-copy"
            display: QQC.AbstractButton.IconOnly
            QQC.ToolTip.visible: hovered
            QQC.ToolTip.text: text
            onClicked: root.copyRequested(openingHoursLabel.text)
        }
    }

    Repeater {
        model: root.osmPoi.contacts ?? []
        delegate: RowLayout {
            required property var modelData
            Layout.fillWidth: true
            QQC.Button {
                Layout.fillWidth: true
                objectName: "poiContact-" + modelData.kind
                text: {
                    const labels = { phone: qsTr("Phone"), mobile: qsTr("Mobile"),
                                     email: qsTr("Email"), website: qsTr("Website") }
                    return labels[modelData.kind] + ": " + modelData.text
                }
                enabled: modelData.choices.some(choice => (choice.url ?? "").length > 0)
                onPressAndHold: root.copyRequested(modelData.text)
                onClicked: {
                    if (modelData.choices.length === 1)
                        Qt.openUrlExternally(modelData.choices[0].url)
                    else {
                        root.contactChoicesRequested(modelData.choices)
                    }
                }
            }
            QQC.Button {
                objectName: "copyPoiContact-" + modelData.kind
                text: qsTr("Copy")
                Accessible.name: qsTr("Copy %1").arg(modelData.text)
                onClicked: root.copyRequested(modelData.text)
            }
        }
    }

}
