pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: moveDialog
    required property Tracks tracks
    required property int trackRow
    required property real pageWidth
    signal moved(string file)
    objectName: "changeTrackFolderDialog"
    property string moveError: ""
    property string conflictFile: ""
    property string moveDestination: ""
    property string movedFile: ""
    title: conflictFile ? qsTranslate("TrackOverviewPage", "Track already exists") : qsTranslate("TrackOverviewPage", "Change folder")
    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(moveDialog.pageWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 24)
    modal: true
    standardButtons: conflictFile ? QQC.Dialog.NoButton : QQC.Dialog.Cancel
    closePolicy: conflictFile ? QQC.Popup.NoAutoClose : QQC.Popup.CloseOnEscape
    onAboutToShow: {
        moveError = ""
        conflictFile = ""
        const file = moveDialog.tracks.fileName(moveDialog.trackRow)
        const slash = file.lastIndexOf("/")
        const folder = slash < 0 ? "" : file.substring(0, slash)
        destination.currentIndex = Math.max(0, destination.indexOfValue(folder))
    }
    function executeMove(file: string, resolution: int) {
        movedFile = ""
        if (moveDialog.tracks.moveTrack(file, moveDestination, resolution)) {
            moveDialog.moved(movedFile)
            close()
        } else {
            conflictFile = ""
            moveError = moveDialog.tracks.error
        }
    }
    Connections {
        target: moveDialog.tracks
        function onTracksRelocated(paths) {
            moveDialog.movedFile = paths[moveDialog.conflictFile] ?? ""
        }
    }
    contentItem: ColumnLayout {
        QQC.ComboBox {
            id: destination
            objectName: "overviewTrackDestination"
            Layout.fillWidth: true
            visible: !moveDialog.conflictFile
            Accessible.name: qsTranslate("TrackOverviewPage", "Destination")
            textRole: "label"
            valueRole: "path"
            model: [{ path: "", label: qsTranslate("TrackOverviewPage", "Tracks") }].concat(
                (moveDialog.tracks.folders ?? []).map(path => ({ path: path, label: path })))
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: !!moveDialog.conflictFile
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: qsTranslate("TrackOverviewPage", "%1 already exists in the destination. Replace it or keep both files?")
                .arg(moveDialog.conflictFile.split("/").pop())
        }
        Kirigami.InlineMessage {
            objectName: "overviewTrackMoveError"
            Layout.fillWidth: true
            type: Kirigami.MessageType.Error
            visible: moveDialog.moveError.length > 0
            text: moveDialog.moveError
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        QQC.Button {
            objectName: "confirmOverviewTrackMove"
            Layout.alignment: Qt.AlignRight
            text: qsTranslate("TrackOverviewPage", "Move")
            visible: !moveDialog.conflictFile
            onClicked: {
                const file = moveDialog.tracks.fileName(moveDialog.trackRow)
                moveDialog.moveDestination = destination.currentValue
                moveDialog.moveError = ""
                moveDialog.conflictFile = file
                if (!moveDialog.tracks.hasMoveConflict(file, moveDialog.moveDestination))
                    moveDialog.executeMove(file, Tracks.RefuseConflict)
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing
            visible: !!moveDialog.conflictFile
            QQC.Button {
                objectName: "cancelOverviewTrackConflict"
                text: qsTranslate("TrackOverviewPage", "Cancel")
                onClicked: moveDialog.close()
            }
            QQC.Button {
                objectName: "duplicateOverviewTrackMove"
                text: qsTranslate("TrackOverviewPage", "Keep both")
                onClicked: moveDialog.executeMove(moveDialog.conflictFile, Tracks.DuplicateTrack)
            }
            QQC.Button {
                objectName: "replaceOverviewTrackMove"
                text: qsTranslate("TrackOverviewPage", "Replace")
                onClicked: moveDialog.executeMove(moveDialog.conflictFile, Tracks.ReplaceTrack)
            }
        }
    }
}
