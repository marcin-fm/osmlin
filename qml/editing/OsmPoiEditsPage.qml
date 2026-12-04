pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "osmPoiEditsPage"
    required property OsmPoiEdits edits
    signal closeRequested
    signal editRequested(var draft)
    signal showOnMap(point location)
    title: qsTr("OpenStreetMap edits")

    actions: [
        Kirigami.Action {
            text: qsTr("Export changes…")
            icon.name: "document-export"
            enabled: page.edits.drafts.length > 0
            onTriggered: exportPicker.open()
        },
        Kirigami.Action {
            text: qsTr("Back up drafts…")
            icon.name: "document-save"
            enabled: page.edits.drafts.length > 0
            onTriggered: backupPicker.open()
        },
        Kirigami.Action {
            text: qsTr("Back")
            icon.name: "go-previous"
            onTriggered: page.closeRequested()
        }
    ]

    FileDialog {
        id: backupPicker
        fileMode: FileDialog.SaveFile
        title: qsTr("Back up OpenStreetMap drafts")
        nameFilters: [qsTr("JSON files (*.json)")]
        defaultSuffix: "json"
        onAccepted: page.edits.exportBackup(selectedFile)
    }

    FileDialog {
        id: exportPicker
        fileMode: FileDialog.SaveFile
        title: qsTr("Export OpenStreetMap changes")
        nameFilters: [qsTr("OpenStreetMap change files (*.osc)")]
        defaultSuffix: "osc"
        onAccepted: page.edits.exportChanges(selectedFile)
    }

    QQC.Dialog {
        id: publishDialog
        objectName: "publishOsmPoiDialog"
        property string draftId
        property bool uncertain
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 24)
        title: qsTr("Publish POI to OpenStreetMap?")
        modal: true
        onOpened: comment.forceActiveFocus()

        contentItem: ColumnLayout {
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("This edit will be public and linked to your OpenStreetMap account.")
            }
            QQC.TextField {
                id: comment
                objectName: "osmPoiChangesetComment"
                Layout.fillWidth: true
                placeholderText: qsTr("Describe the change")
                Accessible.name: placeholderText
                maximumLength: 255
            }
            QQC.CheckBox {
                id: checkedPrevious
                Layout.fillWidth: true
                visible: publishDialog.uncertain
                text: qsTr("I checked that the previous change was not published.")
                contentItem: QQC.Label {
                    leftPadding: checkedPrevious.indicator.width + checkedPrevious.spacing
                    text: checkedPrevious.text
                    wrapMode: Text.Wrap
                }
            }
        }
        footer: QQC.DialogButtonBox {
            QQC.Button {
                objectName: "confirmPublishOsmPoi"
                text: qsTr("Publish")
                enabled: comment.text.trim().length > 0 && (!publishDialog.uncertain || checkedPrevious.checked)
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
            }
            QQC.Button {
                text: qsTr("Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
            }
        }
        onAccepted: page.edits.publish(draftId, comment.text, checkedPrevious.checked)
    }

    QQC.Dialog {
        id: discardDialog
        property string draftId
        anchors.centerIn: QQC.Overlay.overlay
        title: qsTr("Discard this draft?")
        modal: true
        standardButtons: QQC.Dialog.Discard | QQC.Dialog.Cancel
        onDiscarded: {
            page.edits.discard(draftId)
            close()
        }
    }

    ColumnLayout {
        RowLayout {
            Layout.fillWidth: true
            visible: (page.edits.account?.available ?? false) && page.edits.drafts.length > 0
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: page.edits.account?.signedIn ? qsTr("Signed in to OpenStreetMap")
                    : page.edits.account?.signingIn ? qsTr("Finish signing in in your browser.")
                    : page.edits.account?.error || qsTr("Sign in to publish from your OpenStreetMap account.")
            }
            QQC.Button {
                visible: !page.edits.account?.signedIn && !page.edits.account?.signingIn
                text: qsTr("Sign in")
                onClicked: {
                    page.edits.account.signIn()
                    if (page.edits.account.signingIn)
                        Qt.openUrlExternally(page.edits.account.authorizationUrl)
                }
            }
            QQC.Button {
                visible: (page.edits.account?.signedIn ?? false) || (page.edits.account?.signingIn ?? false)
                enabled: !page.edits.publishingId.length
                text: page.edits.account?.signingIn ? qsTr("Cancel sign-in") : qsTr("Sign out")
                onClicked: page.edits.account.signOut()
            }
        }
        Kirigami.InlineMessage {
            objectName: "osmPoiPublicationStatus"
            Layout.fillWidth: true
            visible: text.length > 0
            type: page.edits.publishingId.length ? Kirigami.MessageType.Information : Kirigami.MessageType.Positive
            text: page.edits.publicationStatus
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
        Kirigami.InlineMessage {
            objectName: "osmPoiPublicationError"
            Layout.fillWidth: true
            visible: page.edits.error.length > 0
            type: Kirigami.MessageType.Error
            text: page.edits.error
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        ColumnLayout {
            Layout.fillWidth: true
            visible: Object.keys(page.edits.conflict).length > 0
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: visible ? qsTr("Conflicting tag: %1\nOriginal: %2\nYour value: %3\nCurrent OSM value: %4")
                    .arg(page.edits.conflict.key)
                    .arg(page.edits.conflict.original[page.edits.conflict.key] ?? qsTr("(removed)"))
                    .arg(page.edits.conflict.local[page.edits.conflict.key] ?? qsTr("(removed)"))
                    .arg(page.edits.conflict.server[page.edits.conflict.key] ?? qsTr("(removed)")) : ""
            }
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Choose a value for this tag. The draft stays local until you publish again; other conflicts will be shown then.")
            }
            RowLayout {
                QQC.Button {
                    text: qsTr("Keep my values")
                    onClicked: page.edits.resolveConflict(true)
                }
                QQC.Button {
                    text: qsTr("Keep OSM values")
                    onClicked: page.edits.resolveConflict(false)
                }
            }
        }
        Kirigami.PlaceholderMessage {
            Layout.fillWidth: true
            visible: page.edits.drafts.length === 0
            text: qsTr("No POI drafts")
            explanation: qsTr("Touch and hold a location on the map to add a point of interest.")
        }
        Repeater {
            model: page.edits.drafts
            delegate: ColumnLayout {
                id: entry
                required property var modelData
                Layout.fillWidth: true
                QQC.Label {
                    Layout.fillWidth: true
                    font.bold: true
                    text: entry.modelData.tags.name ?? qsTr("Node %1").arg(entry.modelData.id)
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
                QQC.Label {
                    text: entry.modelData.action === "create" ? qsTr("New point")
                        : entry.modelData.action === "delete" ? qsTr("Marked for deletion") : qsTr("Modified point")
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing
                    QQC.Button {
                        objectName: "editOsmPoiDraft"
                        text: qsTr("Edit")
                        visible: entry.modelData.action !== "delete"
                        enabled: !page.edits.publishingId.length && !entry.modelData.publicationUncertain
                        onClicked: page.editRequested(entry.modelData)
                    }
                    QQC.Button {
                        text: qsTr("Show on map")
                        onClicked: page.showOnMap(entry.modelData.location)
                    }
                    QQC.Button {
                        objectName: "publishOsmPoiDraft"
                        text: entry.modelData.publicationUncertain ? qsTr("Retry publishing…") : qsTr("Publish…")
                        visible: page.edits.account?.signedIn ?? false
                        enabled: !page.edits.publishingId.length
                        onClicked: {
                            publishDialog.draftId = entry.modelData.id
                            publishDialog.uncertain = entry.modelData.publicationUncertain
                            comment.clear()
                            checkedPrevious.checked = false
                            publishDialog.open()
                        }
                    }
                    QQC.Button {
                        objectName: "discardOsmPoiDraft"
                        text: qsTr("Discard…")
                        enabled: !page.edits.publishingId.length
                        onClicked: {
                            discardDialog.draftId = entry.modelData.id
                            discardDialog.open()
                        }
                    }
                }
                Kirigami.Separator { Layout.fillWidth: true }
            }
        }
    }
}
