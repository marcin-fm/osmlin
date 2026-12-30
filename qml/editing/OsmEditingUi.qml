pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import org.kde.kirigami as Kirigami
import Osmlin

Item {
    id: editing
    required property OsmNotes notes
    required property OsmPoiEdits edits
    required property OsmBulkUpload upload
    required property bool active
    required property var layers
    required property var mapView
    required property Item dialogParent
    required property Item overlay
    readonly property alias notesAction: osmNotesAction
    readonly property alias poiEditsAction: osmPoiEditsAction
    readonly property alias bulkUploadAction: osmBulkUploadAction
    signal dismissRequested()
    signal notificationRequested(string message)

    function openNote(id) {
        layers.push(osmNotesPage, { noteId: id })
    }

    function openSelectedNote(id) {
        const note = notes?.details(id)
        if (!note || note.id === undefined)
            return
        dismissRequested()
        openNote(id)
    }

    function newNote(location) {
        newOsmNote.showFor(location)
    }

    function editPoi(location, osmPoi) {
        const draft = osmPoi.id ? edits.draft(osmPoi.id) : ({})
        poiEditor.showFor(Object.assign({location}, osmPoi, draft))
    }

    function deletePoi(location, osmPoi) {
        deleteOsmPoi.source = Object.assign({location}, osmPoi)
        deleteOsmPoi.open()
    }

    Kirigami.Action {
        id: osmBulkUploadAction
        objectName: "osmBulkUploadAction"
        text: qsTranslate("Main", "Upload OpenStreetMap drafts")
        icon.name: "cloud-upload"
        visible: editing.active && editing.upload !== null
        onTriggered: editing.layers.push(osmBulkUploadPage)
    }
    Component {
        id: osmBulkUploadPage
        OsmBulkUploadPage {
            upload: editing.upload
            notes: editing.notes
            edits: editing.edits
            onCloseRequested: editing.layers.pop()
        }
    }
    Kirigami.Action {
        id: osmNotesAction
        objectName: "osmNotesAction"
        text: qsTranslate("Main", "OpenStreetMap notes")
        icon.name: "document-edit"
        visible: editing.active && editing.notes !== null
        onTriggered: editing.openNote("")
    }
    Component {
        id: osmNotesPage
        OsmNotesPage {
            notes: editing.notes
            onCloseRequested: editing.layers.pop()
            onMapRequested: location => {
                editing.layers.clear()
                editing.mapView.showPlace(location)
            }
        }
    }
    Kirigami.Action {
        id: osmPoiEditsAction
        objectName: "osmPoiEditsAction"
        text: qsTranslate("Main", "OpenStreetMap edits")
        icon.name: "document-edit"
        visible: editing.active && editing.edits !== null
        onTriggered: editing.layers.push(osmPoiEditsPage)
    }
    Component {
        id: osmPoiEditsPage
        OsmPoiEditsPage {
            edits: editing.edits
            onCloseRequested: editing.layers.pop()
            onEditRequested: draft => poiEditor.showFor(draft)
            onShowOnMap: location => editing.mapRequested(location)
        }
    }
    OsmPoiEditor {
        id: poiEditor
        parent: editing.dialogParent
        edits: editing.edits
        onSaved: {
            editing.dismissRequested()
            editing.notificationRequested(qsTranslate("Main", "OpenStreetMap draft saved"))
        }
    }
    QQC.Dialog {
        id: deleteOsmPoi
        objectName: "osmPoiDeletionConfirmation"
        parent: editing.dialogParent
        property var source: ({})
        anchors.centerIn: editing.overlay
        title: qsTranslate("Main", "Mark this point for deletion?")
        modal: true
        standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
        onAccepted: {
            if (editing.edits.markDeleted(source))
                editing.dismissRequested()
            else
                editing.notificationRequested(editing.edits.error)
        }
    }
    NewOsmNoteDialog {
        id: newOsmNote
        parent: editing.overlay
        anchors.centerIn: parent
        onSaveRequested: (location, text) => {
            if (editing.notes.saveDraft("", location, "CREATE", text)) {
                newOsmNote.close()
                editing.dismissRequested()
            } else {
                editing.notificationRequested(editing.notes.error)
            }
        }
    }
}
