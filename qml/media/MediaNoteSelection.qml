pragma ComponentBehavior: Bound

import QtQuick
import Osmlin

Item {
    id: selection
    visible: false

    required property MediaNotes mediaNotes
    required property QtObject pageOwner

    property bool selecting: false
    property var selectedIds: []
    property var selectionNotes: []
    property string deleteError: ""

    readonly property var libraryNotes: selecting ? selectionNotes : mediaNotes.notes
    readonly property bool allNotesSelected: libraryNotes.length > 0
        && libraryNotes.every(note => selectedIds.includes(note.id))

    onSelectingChanged: {
        if (selecting)
            mediaNotes.beginSelection(pageOwner)
        else
            mediaNotes.endSelection(pageOwner)
    }

    Component.onDestruction: mediaNotes.endSelection(pageOwner)

    function enter(snapshot) {
        if (selecting)
            return
        selectionNotes = snapshot
        selectedIds = []
        deleteError = ""
        selecting = true
    }

    function toggle(id) {
        if (!selecting)
            enter(mediaNotes.notes)
        selectedIds = selectedIds.includes(id) ? selectedIds.filter(item => item !== id)
                                                : selectedIds.concat([id])
    }

    function exit() {
        selecting = false
        selectedIds = []
        selectionNotes = []
        deleteError = ""
    }

    function toggleAll() {
        selectedIds = allNotesSelected ? [] : libraryNotes.map(note => note.id)
    }

    function share() {
        deleteError = ""
        if (!mediaNotes.shareNotes(selectedIds))
            return false
        exit()
        return true
    }

    function deleteSelected(formatError) {
        const failed = []
        const errors = []
        const deleted = []
        for (const id of selectedIds) {
            if (!mediaNotes.removeNote(id, pageOwner)) {
                failed.push(id)
                errors.push(formatError(id, mediaNotes.error))
            } else {
                deleted.push(id)
            }
        }
        selectionNotes = selectionNotes.filter(note => !deleted.includes(note.id))
        selectedIds = failed
        deleteError = errors.join("\n")
        if (!failed.length)
            selecting = false
    }
}
