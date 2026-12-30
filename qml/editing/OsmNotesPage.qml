pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "osmNotesPage"

    required property OsmNotes notes
    required property string noteId
    property var note: ({})
    property string publishedNoteId: ""
    readonly property bool draftPublishing: noteId.length > 0 && notes.publishingDraftId === noteId
    readonly property OsmAccount account: notes.account
    signal closeRequested
    signal mapRequested(point location)

    title: !noteId.length ? qsTr("OpenStreetMap notes")
        : note.action?.length ? qsTr("Note draft")
        : qsTr("OpenStreetMap note")
    actions: [
        Kirigami.Action {
            text: qsTr("Back to map")
            icon.name: "go-previous"
            onTriggered: page.closeRequested()
        },
        Kirigami.Action {
            text: qsTr("Show on map")
            icon.name: "map-globe"
            visible: page.note.location !== undefined
            onTriggered: page.mapRequested(page.note.location)
        }
    ]

    function reload() {
        note = noteId.length ? notes.details(noteId) : ({})
    }

    Component.onCompleted: reload()
    Connections {
        target: page.notes
        function onNotesChanged() { page.reload() }
        function onNotePublished(draftId: string, noteId: string) {
            if (page.noteId !== draftId)
                return
            page.publishedNoteId = noteId
            page.noteId = noteId
            page.reload()
        }
    }

    function actionTitle(action) {
        switch (action) {
        case "CREATE": return qsTr("New note")
        case "MODIFY": return qsTr("Comment")
        case "DELETE": return qsTr("Resolve note")
        case "REOPEN": return qsTr("Reopen note")
        default: return qsTr("Note")
        }
    }

    ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        QQC.CheckBox {
            objectName: "showNearbyOsmNotes"
            text: qsTr("Show nearby OpenStreetMap notes")
            visible: !page.noteId.length
            checked: page.notes.nearbyEnabled
            onToggled: page.notes.nearbyEnabled = checked
        }
        QQC.CheckBox {
            objectName: "showClosedOsmNotes"
            text: qsTr("Include resolved notes")
            visible: !page.noteId.length && page.notes.nearbyEnabled
            checked: page.notes.showClosed
            onToggled: page.notes.showClosed = checked
        }
        QQC.Button {
            text: qsTr("Refresh nearby notes")
            visible: !page.noteId.length && page.notes.nearbyEnabled
            enabled: !page.notes.loading
            onClicked: page.notes.refresh()
        }
        QQC.Label {
            Layout.fillWidth: true
            text: page.notes.loading ? qsTr("Loading nearby notes…") : page.notes.error
            visible: text.length > 0
            wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.fillWidth: true
            visible: (page.account?.available ?? false) && (!page.noteId.length || !!page.note.action?.length)
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: page.account?.signedIn ? qsTr("Signed in to OpenStreetMap")
                    : page.account?.signingIn ? qsTr("Finish signing in in your browser.")
                    : page.account?.error || qsTr("Sign in to publish from your OpenStreetMap account.")
            }
            QQC.Button {
                objectName: "osmAccountSignIn"
                visible: !page.account?.signedIn && !page.account?.signingIn
                text: qsTr("Sign in")
                onClicked: {
                    page.account.signIn()
                    if (page.account.signingIn)
                        Qt.openUrlExternally(page.account.authorizationUrl)
                }
            }
            QQC.Button {
                visible: (page.account?.signedIn ?? false) || (page.account?.signingIn ?? false)
                enabled: !page.notes.publishingDraftId.length
                text: page.account?.signingIn ? qsTr("Cancel sign-in") : qsTr("Sign out")
                onClicked: page.account.signOut()
            }
        }
        Kirigami.InlineMessage {
            objectName: "osmNotePublicationStatus"
            Layout.fillWidth: true
            visible: text.length > 0
            type: page.notes.publicationError.length ? Kirigami.MessageType.Error : Kirigami.MessageType.Positive
            text: page.notes.publishingDraftId.length ? qsTr("Publishing note…")
                : page.notes.publicationError.length ? page.notes.publicationError
                : page.publishedNoteId === page.noteId && page.noteId.length ? qsTr("Published to OpenStreetMap.")
                : ""
            Accessible.role: page.notes.publicationError.length ? Accessible.AlertMessage : Accessible.StaticText
            Accessible.name: text
        }
        Kirigami.Heading {
            Layout.fillWidth: true
            level: 2
            text: qsTr("Local drafts")
            visible: !page.noteId.length
        }
        QQC.Label {
            Layout.fillWidth: true
            text: qsTr("Hold a map location to create a note, or tap an existing note to comment.")
            visible: !page.noteId.length && !page.notes.drafts.length
            wrapMode: Text.Wrap
        }
        Repeater {
            model: page.noteId.length ? [] : page.notes.drafts
            QQC.ItemDelegate {
                required property var modelData
                    objectName: "osmNoteDraft" + modelData.id
                Layout.fillWidth: true
                text: modelData.text.length ? modelData.text : page.actionTitle(modelData.action)
                onClicked: {
                    page.noteId = modelData.id
                    page.reload()
                }
            }
        }
        QQC.Label {
            Layout.fillWidth: true
            visible: page.noteId.length > 0
            text: page.note.id === undefined ? qsTr("This note is no longer available.")
                : page.note.action.length ? page.actionTitle(page.note.action)
                : page.note.closed ? qsTr("Resolved note #%1").arg(page.note.id)
                                   : qsTr("Open note #%1").arg(page.note.id)
            wrapMode: Text.Wrap
        }
        Repeater {
            model: page.note.comments ?? []
            ColumnLayout {
                required property var modelData
                Layout.fillWidth: true
                QQC.Label {
                    Layout.fillWidth: true
                    text: qsTr("%1 · %2").arg(parent.modelData.user || qsTr("Anonymous")).arg(parent.modelData.date || "")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
                QQC.Label {
                    Layout.fillWidth: true
                    text: parent.modelData.text || ""
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
                Kirigami.Separator { Layout.fillWidth: true }
            }
        }
        QQC.TextField {
            id: message
            objectName: "osmNoteMessage"
            Layout.fillWidth: true
            visible: page.note.id !== undefined
            readOnly: page.draftPublishing || (page.note.publicationUncertain ?? false)
            text: page.note.text ?? ""
            Accessible.name: qsTr("Note text")
            placeholderText: qsTr("Write a comment")
            maximumLength: 1000
        }
        Flow {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing
            visible: page.note.id !== undefined

            QQC.Button {
                objectName: "saveOsmNoteComment"
                text: page.note.action?.length ? qsTr("Update draft") : qsTr("Save comment draft")
                enabled: !message.readOnly && (message.text.trim().length > 0
                    || page.note.action === "DELETE" || page.note.action === "REOPEN")
                onClicked: page.notes.saveDraft(page.noteId, page.note.location, page.note.action || "MODIFY", message.text)
            }
            QQC.Button {
                objectName: "saveOsmNoteStatus"
                visible: !page.note.action?.length
                text: page.note.closed ? qsTr("Draft reopen") : qsTr("Draft resolution")
                onClicked: page.notes.saveDraft(page.noteId, page.note.location,
                                                page.note.closed ? "REOPEN" : "DELETE", message.text)
            }
            QQC.Button {
                objectName: "publishOsmNote"
                visible: page.note.action === "CREATE"
                enabled: !page.notes.publishingDraftId.length && message.text === page.note.text
                text: page.note.publicationUncertain ? qsTr("Retry publishing") : qsTr("Publish anonymously")
                onClicked: {
                    publishConfirmation.authenticated = false
                    publishConfirmation.open()
                }
            }
            QQC.Button {
                objectName: "publishSignedInOsmNote"
                visible: !!page.note.action?.length && (page.account?.signedIn ?? false)
                enabled: !page.notes.publishingDraftId.length && message.text === page.note.text
                text: qsTr("Publish with account")
                onClicked: {
                    publishConfirmation.authenticated = true
                    publishConfirmation.open()
                }
            }
            QQC.Button {
                objectName: "discardOsmNote"
                visible: !!page.note.action?.length
                enabled: !page.draftPublishing
                text: qsTr("Discard draft")
                onClicked: discardConfirmation.open()
            }
        }
        QQC.Button {
            objectName: "allOsmNoteDrafts"
            text: qsTr("All drafts")
            visible: page.noteId.length > 0
            onClicked: {
                if (message.text !== (page.note.text ?? ""))
                    discardChanges.open()
                else
                    page.showAllDrafts()
            }
        }
    }

    function showAllDrafts() {
        noteId = ""
        reload()
    }

    QQC.Dialog {
        id: discardChanges
        objectName: "discardOsmNoteChanges"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 4, Kirigami.Units.gridUnit * 20)
        title: qsTr("Discard changes?")
        modal: true
        standardButtons: QQC.Dialog.Discard | QQC.Dialog.Cancel
        onOpened: {
            standardButton(QQC.Dialog.Discard).objectName = "discardOsmNoteChangesButton"
            standardButton(QQC.Dialog.Cancel).objectName = "keepEditingOsmNote"
        }
        onDiscarded: page.showAllDrafts()
    }

    QQC.Dialog {
        id: publishConfirmation
        property bool authenticated: false
        objectName: "confirmPublishOsmNote"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 24)
        title: qsTr("Publish note to OpenStreetMap?")
        modal: true
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.Cancel
        onOpened: standardButton(QQC.Dialog.Yes).objectName = "acceptPublishOsmNote"
        onAccepted: {
            const retry = page.note.publicationUncertain ?? false
            if (authenticated)
                page.notes.publishSignedInDraft(page.noteId, retry)
            else
                page.notes.publishNewDraft(page.noteId, retry)
        }
        contentItem: QQC.Label {
            wrapMode: Text.Wrap
            text: page.note.publicationUncertain
                ? qsTr("The previous attempt might have published this change. Check OpenStreetMap before retrying to avoid a duplicate.")
                : publishConfirmation.authenticated ? qsTr("The change will be public and linked to your OpenStreetMap account.")
                : qsTr("The note text and map location will be public. Your name will not be attached.")
        }
    }

    QQC.Dialog {
        id: discardConfirmation
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        title: qsTr("Discard this note draft?")
        modal: true
        standardButtons: QQC.Dialog.Discard | QQC.Dialog.Cancel
        onDiscarded: {
            if (page.notes.removeDraft(page.noteId)) {
                page.noteId = ""
                page.reload()
            }
        }
    }
}
