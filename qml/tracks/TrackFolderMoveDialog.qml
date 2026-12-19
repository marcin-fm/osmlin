pragma Translator: "TracksPage"

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "trackFolderPicker"

    required property Tracks tracks
    required property real pageWidth
    property string folder: ""
    property var selectedTracks: []
    property var selectedFolders: []
    property var selectedGroups: []
    property string sourceFile: ""
    property bool movingSelection: false
    property var pendingConflicts: []
    property var failedTracks: []
    property var failedFolders: []
    property var plannedFiles: []
    property var resolutions: ({})
    property string moveError: ""
    property string destination: ""
    readonly property string conflictingFile: pendingConflicts[0] ?? ""
    readonly property var sourceFolders: movingSelection ? selectedFolders
        : sourceFile ? [] : folder ? [folder] : []

    signal folderMoved(string newPath)
    signal selectionMoveFinished(var tracks, var folders, var groups, string error)
    signal selectionMoveRequested()
    signal listRefreshRequested()

    function basename(path) {
        return path.substring(path.lastIndexOf("/") + 1)
    }

    function pick(file, multiple = false) {
        sourceFile = file
        movingSelection = multiple
        pendingConflicts = []
        failedTracks = []
        failedFolders = []
        plannedFiles = []
        resolutions = ({})
        moveError = ""
        destinations.currentIndex = 0
        open()
    }

    function startMove(selectedGroupTracks = []) {
        destination = destinations.currentValue
        moveError = ""
        if (movingSelection) {
            moveFiles(selectedTracks.concat(selectedGroupTracks))
        } else if (sourceFile) {
            moveFiles([sourceFile])
        } else {
            const name = basename(folder)
            if (!tracks.moveFolder(folder, destination)) {
                moveError = tracks.error
                return
            }
            folderMoved(destination ? destination + "/" + name : name)
            close()
        }
    }

    function moveFiles(filesToMove) {
        const pending = []
        const unique = [...new Set(filesToMove)].filter(file =>
            !sourceFolders.some(source => file.startsWith(source + "/")))
        const names = new Set()
        for (const file of unique) {
            if (tracks.rowForFile(file) < 0) {
                moveError = qsTr("A selected track is no longer available.")
                return
            }
            const name = basename(file)
            if (names.has(name)) {
                moveError = qsTr("Selected tracks have the same file name: %1").arg(name)
                return
            }
            names.add(name)
            if (tracks.hasMoveConflict(file, destination))
                pending.push(file)
        }
        for (const source of sourceFolders) {
            const target = destination ? destination + "/" + basename(source) : basename(source)
            if (destination === source || destination.startsWith(source + "/")
                    || (target !== source && tracks.folders.includes(target))) {
                moveError = qsTr("A selected folder cannot be moved to that destination.")
                return
            }
        }
        plannedFiles = unique
        pendingConflicts = pending
        if (!conflictingFile)
            executeMove()
    }

    function resolveConflict(resolution) {
        const file = conflictingFile
        if (resolution === Tracks.RefuseConflict) {
            close()
            return
        }
        const choices = Object.assign({}, resolutions)
        choices[file] = resolution
        resolutions = choices
        pendingConflicts = pendingConflicts.slice(1)
        if (!conflictingFile)
            executeMove()
    }

    function executeMove() {
        const failed = []
        const failedDirs = []
        for (const source of sourceFolders) {
            if (!tracks.moveFolder(source, destination)) {
                failedDirs.push(source)
                moveError = tracks.error
            }
        }
        for (const file of plannedFiles) {
            if (!tracks.moveTrack(file, destination, resolutions[file] ?? Tracks.RefuseConflict)) {
                failed.push(file)
                moveError = tracks.error
            }
        }
        failedTracks = failed
        failedFolders = failedDirs
        finishMove()
    }

    function finishMove() {
        if (movingSelection) {
            selectionMoveFinished(failedTracks, failedFolders, [], moveError)
        } else if (failedTracks.length > 0) {
            return
        }
        close()
        listRefreshRequested()
    }

    title: conflictingFile ? qsTr("Track already exists")
        : movingSelection ? qsTr("Move selected items") : sourceFile ? qsTr("Move track") : qsTr("Move folder")
    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(pageWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 24)
    modal: true
    closePolicy: conflictingFile ? QQC.Popup.NoAutoClose : QQC.Popup.CloseOnEscape
    standardButtons: conflictingFile ? QQC.Dialog.NoButton : QQC.Dialog.Cancel

    contentItem: ColumnLayout {
        QQC.ComboBox {
            id: destinations
            objectName: "trackFolderDestination"
            Layout.fillWidth: true
            visible: !dialog.conflictingFile
            Accessible.name: qsTr("Destination")
            textRole: "label"
            valueRole: "path"
            model: [{ path: "", label: qsTr("Tracks") }].concat((dialog.tracks?.folders ?? [])
                .filter(path => !dialog.sourceFolders.some(source => path === source || path.startsWith(source + "/")))
                .map(path => ({ path: path, label: path })))
        }
        QQC.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            visible: !!dialog.conflictingFile
            text: qsTr("%1 already exists in the destination. Replace it or keep both files?")
                .arg(dialog.basename(dialog.conflictingFile))
        }
        Kirigami.InlineMessage {
            objectName: "trackFolderMoveError"
            Layout.fillWidth: true
            type: Kirigami.MessageType.Error
            visible: text.length > 0
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
            text: dialog.moveError
        }
        QQC.Button {
            objectName: "confirmTrackFolderMove"
            Layout.alignment: Qt.AlignRight
            text: qsTr("Move")
            visible: !dialog.conflictingFile
            onClicked: {
                if (dialog.movingSelection)
                    dialog.selectionMoveRequested()
                else
                    dialog.startMove()
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing
            visible: !!dialog.conflictingFile
            QQC.Button {
                text: qsTr("Skip")
                onClicked: dialog.resolveConflict(Tracks.RefuseConflict)
            }
            QQC.Button {
                objectName: "duplicateTrackMove"
                text: qsTr("Keep both")
                onClicked: dialog.resolveConflict(Tracks.DuplicateTrack)
            }
            QQC.Button {
                objectName: "replaceTrackMove"
                text: qsTr("Replace")
                onClicked: dialog.resolveConflict(Tracks.ReplaceTrack)
            }
        }
    }
}
