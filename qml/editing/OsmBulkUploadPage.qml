pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "osmBulkUploadPage"
    required property OsmBulkUpload upload
    required property OsmNotes notes
    required property OsmPoiEdits edits
    signal closeRequested
    property var selected: ({})
    title: qsTr("Upload OpenStreetMap drafts")
    actions: [Kirigami.Action {
        text: qsTr("Back")
        icon.name: "go-previous"
        enabled: !page.upload.running
        onTriggered: page.closeRequested()
    }]

    function setSelected(kind, draft, checked) {
        const next = Object.assign({}, selected)
        const key = kind + ":" + draft.id
        if (checked)
            next[key] = {kind: kind, id: String(draft.id), snapshot: draft}
        else
            delete next[key]
        selected = next
    }

    Connections {
        target: page.notes.account
        function onChanged() { confirmation.close() }
    }

    Connections {
        target: page.edits.account === page.notes.account ? null : page.edits.account
        function onChanged() { confirmation.close() }
    }

    ColumnLayout {
        spacing: Kirigami.Units.smallSpacing
        QQC.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Select drafts to publish. Notes are public and use your signed-in account when available; otherwise new notes are anonymous. POI changes require your OpenStreetMap account. Drafts with uncertain previous uploads must be checked and retried individually.")
        }
        Kirigami.Heading { text: qsTr("Notes"); level: 2 }
        QQC.Label {
            visible: page.notes.drafts.length === 0
            text: qsTr("No note drafts")
        }
        Repeater {
            model: page.notes.drafts
            QQC.CheckBox {
                id: note
                required property var modelData
                objectName: "osmBulkNote" + modelData.id
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                readonly property string operation: modelData.action === "CREATE" ? qsTr("New note")
                    : modelData.action === "DELETE" ? qsTr("Close note")
                    : modelData.action === "REOPEN" ? qsTr("Reopen note") : qsTr("Comment on note")
                text: modelData.text ? qsTr("%1: %2").arg(operation).arg(modelData.text)
                                     : qsTr("%1 %2").arg(operation).arg(modelData.id)
                contentItem: QQC.Label {
                    leftPadding: note.mirrored ? 0 : note.indicator.width + note.spacing
                    rightPadding: note.mirrored ? note.indicator.width + note.spacing : 0
                    text: note.text
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    verticalAlignment: Text.AlignVCenter
                }
                enabled: !page.upload.running && !modelData.publicationUncertain
                checked: !!page.selected["note:" + modelData.id]
                onToggled: page.setSelected("note", modelData, checked)
            }
        }
        Kirigami.Heading { text: qsTr("POI edits"); level: 2 }
        QQC.Label {
            visible: page.edits.drafts.length === 0
            text: qsTr("No POI drafts")
        }
        Repeater {
            model: page.edits.drafts
            QQC.CheckBox {
                id: poi
                required property var modelData
                objectName: "osmBulkPoi" + modelData.id
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                readonly property string operation: modelData.action === "create" ? qsTr("New point")
                    : modelData.action === "delete" ? qsTr("Marked for deletion") : qsTr("Modified point")
                text: qsTr("%1: %2").arg(operation).arg(modelData.tags.name || qsTr("Node %1").arg(modelData.id))
                contentItem: QQC.Label {
                    leftPadding: poi.mirrored ? 0 : poi.indicator.width + poi.spacing
                    rightPadding: poi.mirrored ? poi.indicator.width + poi.spacing : 0
                    text: poi.text
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    verticalAlignment: Text.AlignVCenter
                }
                enabled: !page.upload.running && !modelData.publicationUncertain
                checked: !!page.selected["poi:" + modelData.id]
                onToggled: page.setSelected("poi", modelData, checked)
            }
        }
        QQC.TextField {
            id: comment
            objectName: "osmBulkChangesetComment"
            Layout.fillWidth: true
            enabled: !page.upload.running
            placeholderText: qsTr("Changeset comment for POI edits")
            Accessible.name: placeholderText
            maximumLength: 255
        }
        QQC.Label {
            id: startError
            objectName: "osmBulkUploadError"
            Layout.fillWidth: true
            visible: text.length > 0
            wrapMode: Text.Wrap
            Accessible.role: Accessible.AlertMessage
        }
        ColumnLayout {
            QQC.Button {
                objectName: "osmBulkUploadStart"
                visible: !page.upload.running
                text: qsTr("Publish selected")
                enabled: !page.upload.running && Object.keys(page.selected).length > 0
                onClicked: {
                    confirmation.selection = Object.values(page.selected)
                    confirmation.comment = comment.text
                    confirmation.open()
                }
            }
            QQC.Button {
                text: qsTr("Stop after current upload")
                visible: page.upload.running
                onClicked: page.upload.cancel()
            }
        }
        Repeater {
            model: page.upload.results
            QQC.Label {
                required property var modelData
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                readonly property string draftName: modelData.kind === "note"
                    ? qsTr("Note %1").arg(modelData.id) : qsTr("Node %1").arg(modelData.id)
                text: qsTr("%1: %2").arg(draftName)
                    .arg(modelData.error || (modelData.remoteConfirmed && modelData.localRemoved ? qsTr("Published")
                         : modelData.remoteConfirmed ? qsTr("Published; local draft retained") : qsTr("Not published")))
            }
        }
    }

    QQC.Dialog {
        id: confirmation
        objectName: "osmBulkUploadConfirmation"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 24)
        modal: true
        title: qsTr("Publish selected drafts?")
        property var selection: []
        property string comment
        standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel
        onOpened: standardButton(QQC.Dialog.Ok).objectName = "acceptOsmBulkUpload"
        contentItem: QQC.Label {
            text: (confirmation.selection.length === 1
                   ? qsTr("1 selected draft will be sent to OpenStreetMap.")
                   : qsTr("%n selected drafts will be sent to OpenStreetMap.", "", confirmation.selection.length))
                  + " " + qsTr("You can stop after the current upload.")
            wrapMode: Text.Wrap
        }
        onAccepted: {
            startError.text = ""
            if (!page.upload.start(confirmation.selection, confirmation.comment))
                startError.text = qsTr("Unable to start. Sign in and enter a changeset comment for POI edits, and make sure no other upload is running.")
            else
                page.selected = ({})
        }
    }
}
