pragma Translator: "TracksPage"

import QtQuick
import Osmlin

QtObject {
    required property Tracks tracks
    required property TrackList trackList
    required property var groups
    required property var subfolders
    required property int selectableCount
    property var selection: null
    property var selectionFailure: null
    readonly property string selectionError: selectionFailure?.message ?? ""
    readonly property bool selecting: selection !== null
    readonly property int selectionCount: selecting
        ? selection.tracks.length + selection.folders.length + selection.groups.length : 0

    function reportSelectionError(message: string) {
        // A second failure can have exactly the same translated message.
        selectionFailure = message ? { message: message } : null
    }

    function startSelection() {
        selectionFailure = null
        selection = { tracks: [], folders: [], groups: [] }
    }

    function modifySelection(kind: string, key: string, allowStart: bool) {
        if (!selecting) {
            if (!allowStart)
                return
            startSelection()
        }
        selectionFailure = null
        const next = Object.assign({}, selection)
        const current = next[kind]
        next[kind] = current.includes(key) ? current.filter(item => item !== key) : current.concat(key)
        selection = next
    }

    function selectedFiles(): var {
        const selected = selection
        return selected.tracks.concat(tracks.filesInFolders(selected.folders),
                                      trackList.filesInGroups(selected.groups))
    }

    function exportFiles(files: var, fromSelection: bool, picker: var) {
        selectionFailure = null
        if (files.length === 0) {
            reportSelectionError(qsTr("There are no tracks in the selection."))
            return
        }
        picker.sourceFiles = files.slice()
        picker.selectionSnapshot = fromSelection ? selection : null
        picker.open()
    }

    function toggleAll() {
        if (selectionCount === selectableCount) {
            startSelection()
        } else {
            selectionFailure = null
            selection = groups.length > 0
                ? { tracks: [], folders: [], groups: groups.map(group => group.key) }
                : { tracks: trackList.fileNames(), folders: subfolders, groups: [] }
        }
    }

    function finishSelection() {
        selectionFailure = null
        selection = null
    }

    function keepFailedOperations(remainingTracks: var, remainingFolders: var, remainingGroups: var, error: string) {
        if (remainingTracks.length === 0 && remainingFolders.length === 0 && remainingGroups.length === 0) {
            finishSelection()
        } else {
            selection = { tracks: remainingTracks, folders: remainingFolders, groups: remainingGroups }
            reportSelectionError(error)
        }
    }

    function deleteSelection() {
        const selected = selection
        const selectedTracks = new Set(selected.tracks.concat(trackList.filesInGroups(selected.groups)))
        const failedFolders = []
        const failedFiles = []
        let error = ""
        for (const folder of selected.folders) {
            if (!tracks.removeFolder(folder) && tracks.folders.includes(folder)) {
                failedFolders.push(folder)
                error = tracks.error
            }
        }
        for (const file of selectedTracks) {
            if (selected.folders.some(folder => file.startsWith(folder + "/")) && tracks.rowForFile(file) < 0)
                continue
            if (!tracks.removeTrackFile(file)) {
                failedFiles.push(file)
                error = tracks.error
            }
        }
        const failedGroups = selected.groups.filter(group => trackList.filesInGroups([group])
            .some(file => failedFiles.includes(file)))
        const groupedFiles = trackList.filesInGroups(failedGroups)
        keepFailedOperations(failedFiles.filter(file => !groupedFiles.includes(file)),
                             failedFolders, failedGroups, error)
    }

    function exportAccepted(backupForPage: var, picker: var) {
        const backup = backupForPage()
        if (backup.exportTracks(picker.sourceFiles, picker.selectedFile)) {
            if (picker.selectionSnapshot !== null && selection === picker.selectionSnapshot)
                finishSelection()
        } else {
            reportSelectionError(backup.error)
        }
    }

    function applyActivity(pendingFiles: var, activity: var): var {
        const failed = []
        let failure = ""
        for (const file of pendingFiles) {
            if (!tracks.setActivity(file, activity)) {
                failed.push(file)
                failure = tracks.error
            }
        }
        return { files: failed, error: failure }
    }
}
