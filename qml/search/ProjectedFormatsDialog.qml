pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "projectedFormatsDialog"

    required property var findFormats
    signal chosen(string formatId, string title)

    function choose(format) {
        chosen(format.id, format.title)
        close()
    }

    title: qsTr("Projected coordinate systems")
    anchors.centerIn: QQC.Overlay.overlay
    margins: Kirigami.Units.largeSpacing
    width: Math.min(Math.max(0, (QQC.Overlay.overlay?.width ?? 400) - leftMargin - rightMargin), Kirigami.Units.gridUnit * 26)
    height: Math.min(Math.max(0, (QQC.Overlay.overlay?.height ?? 600) - topMargin - bottomMargin), Kirigami.Units.gridUnit * 31)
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
        onTriggered: {
            results.model = dialog.findFormats(search.text)
            results.currentIndex = results.count > 0 ? 0 : -1
            results.positionViewAtBeginning()
        }
    }

    contentItem: ColumnLayout {
        ClearableSearchField {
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
                activeFocusOnTab: true
                keyNavigationEnabled: true
                function chooseCurrent() {
                    if (!refresh.running && currentItem)
                        dialog.choose(currentItem.modelData)
                }
                Keys.onReturnPressed: chooseCurrent()
                Keys.onEnterPressed: chooseCurrent()

                delegate: QQC.ItemDelegate {
                    id: row
                    required property var modelData
                    readonly property string description: qsTr("EPSG:%1 · %2").arg(modelData.code).arg(modelData.area)
                    readonly property bool keyboardCurrent: results.activeFocus && ListView.isCurrentItem
                    objectName: "projectedFormat-" + modelData.code
                    width: ListView.view.width
                    text: modelData.title
                    Accessible.description: description
                    onClicked: dialog.choose(modelData)

                    Rectangle {
                        anchors.fill: parent
                        color: "transparent"
                        border.color: Kirigami.Theme.highlightColor
                        border.width: 2
                        radius: Kirigami.Units.smallSpacing
                        visible: row.keyboardCurrent
                        Accessible.ignored: true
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
