pragma ComponentBehavior: Bound
pragma Translator: "TracksPage"

import QtQuick
import QtQuick.Controls as QQC
import org.kde.kirigami as Kirigami
import Osmlin

QQC.ItemDelegate {
            id: entry
            required property Tracks tracks
            required property bool selecting
            required property var selection
            signal selectionRequested(string fileName, bool initial)
            signal trackRequested(int row, string name)
            signal exportRequested(string fileName)
            signal moveRequested(string fileName)
            required property string name
            required property string fileName
            required property bool shown
            objectName: "trackEntry"

            width: ListView.view.width
            text: name
            rightPadding: (entry.selecting ? trackCheck.width
                : visibilitySwitch.width + exportButton.width + moveButton.width) + Kirigami.Units.largeSpacing
            onPressAndHold: {
                if (!entry.selecting)
                    entry.selectionRequested(fileName, true)
            }
            onClicked: {
                if (entry.selecting) {
                    entry.selectionRequested(fileName, false)
                    return
                }
                const row = entry.tracks.rowForFile(fileName)
                if (row >= 0)
                    entry.trackRequested(row, name)
            }

            QQC.CheckBox {
                id: trackCheck
                objectName: "selectTrack-" + entry.fileName
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                visible: entry.selecting
                Accessible.name: qsTr("Track: %1").arg(entry.name)
                checked: entry.selection?.tracks.includes(entry.fileName) ?? false
                nextCheckState: () => checkState
                onClicked: entry.selectionRequested(entry.fileName, false)
            }

            QQC.Switch {
                id: visibilitySwitch
                objectName: "trackShown"
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                visible: !entry.selecting
                Accessible.name: qsTr("Show %1 on map").arg(entry.name)
                checked: entry.shown
                onToggled: {
                    if (!entry.tracks.setShown(entry.tracks.rowForFile(entry.fileName), checked))
                        checked = Qt.binding(() => entry.shown)
                }
            }

            QQC.ToolButton {
                id: exportButton
                objectName: "exportTrack"
                anchors.right: visibilitySwitch.left
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Export…")
                visible: !entry.selecting
                Accessible.name: qsTr("Export %1").arg(entry.name)
                onClicked: {
                    entry.exportRequested(entry.fileName)
                }
            }
            QQC.ToolButton {
                id: moveButton
                objectName: "moveTrackToFolder"
                visible: !entry.selecting && (entry.tracks?.folders.length ?? 0) > 0
                width: visible ? implicitWidth : 0
                anchors.right: exportButton.left
                anchors.verticalCenter: parent.verticalCenter
                icon.name: "folder-move"
                text: qsTr("Move")
                Accessible.name: qsTr("Move %1").arg(entry.name)
                onClicked: entry.moveRequested(entry.fileName)
            }
        }
