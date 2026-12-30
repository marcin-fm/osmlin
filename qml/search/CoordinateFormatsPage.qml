pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "coordinateFormatsPage"

    required property ApplicationProfiles profiles
    required property point example
    property var preferred: []
    readonly property var choices: profiles.coordinateFormatChoices
    readonly property bool changed: preferred.join(",") !== Array.from(profiles.coordinateFormatIds).join(",")
    signal closeRequested
    Component.onCompleted: preferred = Array.from(profiles.coordinateFormatIds)

    title: qsTr("Coordinate formats")
    onBackRequested: event => {
        if (page.changed) {
            event.accepted = true
            discardDialog.open()
        }
    }
    actions: Kirigami.Action {
        objectName: "backFromCoordinateFormats"
        text: qsTr("Back")
        icon.name: "go-previous"
        onTriggered: {
            if (page.changed)
                discardDialog.open()
            else
                page.closeRequested()
        }
    }

    function move(index: int, offset: int) {
        const order = preferred.slice()
        const item = order.splice(index, 1)[0]
        order.splice(index + offset, 0, item)
        preferred = order
    }

    QQC.Dialog {
        id: discardDialog
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(QQC.Overlay.overlay.width - 2 * Kirigami.Units.largeSpacing,
                        Math.max(implicitWidth, 14 * Kirigami.Units.gridUnit))
        modal: true
        title: qsTr("Discard changes?")
        standardButtons: QQC.Dialog.Discard | QQC.Dialog.Cancel
        onOpened: {
            standardButton(QQC.Dialog.Discard).objectName = "discardCoordinateFormats"
            standardButton(QQC.Dialog.Cancel).objectName = "keepEditingCoordinateFormats"
        }
        onDiscarded: {
            close()
            page.closeRequested()
        }
    }

    ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        QQC.Label {
            Layout.fillWidth: true
            text: qsTr("The first format is used by default. Change the order or add another format.")
            wrapMode: Text.Wrap
        }

        Repeater {
            model: page.preferred
            RowLayout {
                id: row
                required property string modelData
                required property int index
                Layout.fillWidth: true
                readonly property string title: page.profiles.coordinateFormatTitle(modelData) || modelData

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    QQC.Label {
                        Layout.fillWidth: true
                        text: row.index === 0 ? qsTr("%1 · Primary").arg(row.title) : row.title
                        wrapMode: Text.Wrap
                    }
                    QQC.Label {
                        Layout.fillWidth: true
                        text: page.profiles.formatCoordinates(row.modelData, page.example) || "—"
                        wrapMode: Text.Wrap
                        color: Kirigami.Theme.textColor
                    }
                }
                QQC.ToolButton {
                    objectName: "raiseFormat-" + row.modelData
                    enabled: row.index > 0
                    text: "↑"
                    Accessible.name: qsTr("Move %1 up").arg(row.title)
                    onClicked: page.move(row.index, -1)
                }
                QQC.ToolButton {
                    objectName: "lowerFormat-" + row.modelData
                    enabled: row.index + 1 < page.preferred.length
                    text: "↓"
                    Accessible.name: qsTr("Move %1 down").arg(row.title)
                    onClicked: page.move(row.index, 1)
                }
                QQC.ToolButton {
                    objectName: "removeFormat-" + row.modelData
                    enabled: page.preferred.length > 1
                    text: "×"
                    Accessible.name: qsTr("Remove %1").arg(row.title)
                    onClicked: page.preferred = page.preferred.filter(id => id !== row.modelData)
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            QQC.ComboBox {
                id: available
                objectName: "availableCoordinateFormats"
                Layout.fillWidth: true
                enabled: count > 0
                textRole: "title"
                valueRole: "id"
                model: page.choices.filter(choice => !page.preferred.includes(choice.id))
                Accessible.name: qsTr("Available coordinate formats")
            }
            QQC.Button {
                objectName: "addCoordinateFormat"
                enabled: available.count > 0
                text: qsTr("Add")
                icon.name: "list-add"
                onClicked: page.preferred = [...page.preferred, available.currentValue]
            }
        }

        ProjectedFormatsDialog {
            id: projectedFormats
            findFormats: query => page.profiles.searchProjectedFormats(query, page.preferred)
            onChosen: formatId => page.preferred = [...page.preferred, formatId]
        }

        QQC.Button {
            objectName: "addProjectedFormat"
            text: qsTr("Add by EPSG code")
            onClicked: projectedFormats.open()
        }

        QQC.Button {
            objectName: "applyCoordinateFormats"
            Layout.alignment: Qt.AlignRight
            enabled: page.changed
            text: qsTr("Apply")
            icon.name: "dialog-ok-apply"
            onClicked: {
                page.profiles.coordinateFormatIds = page.preferred
                page.closeRequested()
            }
        }
    }
}
