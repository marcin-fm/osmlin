pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC.Dialog {
    id: dialog
    objectName: "projectedFormatsDialog"

    required property var findFormats
    signal chosen(string formatId, string title)

    title: qsTr("Projected coordinate systems")
    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(QQC.Overlay.overlay?.width ?? 400, Kirigami.Units.gridUnit * 26)
    height: Math.min(QQC.Overlay.overlay?.height ?? 600, Kirigami.Units.gridUnit * 31)
    modal: true
    standardButtons: QQC.Dialog.Cancel

    onOpened: {
        search.clear()
        search.forceActiveFocus()
        refresh.restart()
    }

    Timer {
        id: refresh
        interval: 250
        onTriggered: results.model = dialog.findFormats(search.text)
    }

    contentItem: ColumnLayout {
        QQC.TextField {
            id: search
            objectName: "projectedFormatQuery"
            Layout.fillWidth: true
            placeholderText: qsTr("EPSG code, name, or area")
            onTextChanged: refresh.restart()
        }

        QQC.Label {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: results.count === 0 && !refresh.running
            text: qsTr("No matching coordinate systems")
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.Wrap
        }

        QQC.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: results.count > 0

            ListView {
                id: results
                objectName: "projectedFormatResults"
                clip: true
                reuseItems: true
                delegate: QQC.ItemDelegate {
                    id: row
                    required property var modelData
                    readonly property string description: qsTr("EPSG:%1 · %2").arg(modelData.code).arg(modelData.area)
                    objectName: "projectedFormat-" + modelData.code
                    width: ListView.view.width
                    text: modelData.title
                    Accessible.description: description
                    onClicked: {
                        dialog.chosen(modelData.id, modelData.title)
                        dialog.close()
                    }

                    contentItem: ColumnLayout {
                        spacing: Kirigami.Units.smallSpacing
                        QQC.Label {
                            Layout.fillWidth: true
                            text: row.text
                            wrapMode: Text.Wrap
                        }
                        QQC.Label {
                            Layout.fillWidth: true
                            text: row.description
                            wrapMode: Text.Wrap
                            font.pointSize: Kirigami.Theme.smallFont.pointSize
                        }
                    }
                }
            }
        }
    }
}
