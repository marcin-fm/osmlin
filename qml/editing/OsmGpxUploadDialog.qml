pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "osmGpxUploadDialog"
    property OsmGpxUpload uploader
    property var files: []
    readonly property OsmAccount account: uploader?.account ?? null
    property bool submitted: false
    readonly property bool busy: uploader?.uploading ?? false

    parent: QQC.Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 24)
    title: qsTr("Upload GPX to OpenStreetMap")
    modal: true
    closePolicy: busy ? QQC.Popup.NoAutoClose : QQC.Popup.CloseOnEscape

    function choose(selected: var) {
        files = selected
        if (!busy) {
            submitted = false
            description.clear()
            const activity = uploader.defaultActivity(files)
            tags.text = activity.length ? "osmlin, " + activity : "osmlin"
            visibility.currentIndex = Math.max(0, visibility.indexOfValue(uploader.visibility))
        } else {
            submitted = true
        }
        open()
    }

    contentItem: ColumnLayout {
        Repeater {
            model: dialog.uploader?.savedUploads ?? []
            delegate: ColumnLayout {
                required property var modelData
                Layout.fillWidth: true
                QQC.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: parent.modelData.file + ": " + (parent.modelData.state === "uncertain"
                        ? qsTr("Upload may have succeeded. Check your OSM traces before retrying.")
                        : parent.modelData.error || qsTr("Not uploaded"))
                }
                RowLayout {
                    QQC.Button {
                        text: qsTr("Retry…")
                        enabled: !dialog.busy && (dialog.account?.signedIn ?? false)
                        onClicked: {
                            retryConfirmation.file = parent.parent.modelData.file
                            retryConfirmation.uncertain = parent.parent.modelData.state === "uncertain"
                            retryConfirmation.open()
                        }
                    }
                    QQC.Button {
                        text: qsTr("Dismiss…")
                        enabled: !dialog.busy
                        onClicked: {
                            dismissConfirmation.file = parent.parent.modelData.file
                            dismissConfirmation.uncertain = parent.parent.modelData.state === "uncertain"
                            dismissConfirmation.open()
                        }
                    }
                }
            }
        }
        QQC.Label {
            Layout.fillWidth: true
            text: qsTr("The uploaded trace includes its coordinates and timestamps.")
            wrapMode: Text.Wrap
        }
        QQC.TextField {
            id: description
            objectName: "osmGpxUploadDescription"
            Layout.fillWidth: true
            enabled: !dialog.submitted
            maximumLength: 255
            placeholderText: qsTr("Description (defaults to track filename)")
            Accessible.name: placeholderText
        }
        QQC.TextField {
            id: tags
            objectName: "osmGpxUploadTags"
            Layout.fillWidth: true
            enabled: !dialog.submitted
            maximumLength: 255
            placeholderText: qsTr("Tags, separated by commas")
            Accessible.name: placeholderText
        }
        QQC.ComboBox {
            id: visibility
            objectName: "osmGpxUploadVisibility"
            Layout.fillWidth: true
            enabled: !dialog.submitted
            textRole: "title"
            valueRole: "value"
            model: [
                { title: qsTr("Identifiable"), value: "identifiable" },
                { title: qsTr("Trackable"), value: "trackable" }
            ]
        }
        QQC.Label {
            Layout.fillWidth: true
            text: visibility.currentValue === "trackable"
                ? qsTr("Trace points are shared without a public link to your account.")
                : qsTr("The trace is publicly linked to your OpenStreetMap account.")
            wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.fillWidth: true
            visible: !dialog.submitted
            QQC.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: dialog.account?.signedIn ? qsTr("Signed in to OpenStreetMap")
                    : dialog.account?.signingIn ? qsTr("Finish signing in in your browser.")
                    : dialog.account?.error || qsTr("Sign in to upload your tracks.")
            }
            QQC.Button {
                visible: !dialog.account?.signedIn && !dialog.account?.signingIn
                text: qsTr("Sign in")
                onClicked: {
                    dialog.account.signIn()
                    if (dialog.account.signingIn)
                        Qt.openUrlExternally(dialog.account.authorizationUrl)
                }
            }
            QQC.Button {
                visible: dialog.account?.signingIn ?? false
                text: qsTr("Cancel sign-in")
                onClicked: dialog.account.signOut()
            }
        }
        QQC.Label {
            objectName: "osmGpxUploadStatus"
            Layout.fillWidth: true
            visible: text.length > 0
            text: dialog.uploader?.status ?? ""
            wrapMode: Text.Wrap
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
        QQC.ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(failureText.implicitHeight, Kirigami.Units.gridUnit * 6)
            visible: dialog.submitted && failureText.text.length > 0
            QQC.TextArea {
                id: failureText
                objectName: "osmGpxUploadFailures"
                readOnly: true
                textFormat: TextEdit.PlainText
                text: (dialog.uploader?.failures ?? []).join("\n")
                wrapMode: Text.Wrap
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }
    }
    QQC.Dialog {
        id: dismissConfirmation
        property string file
        property bool uncertain
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        title: qsTr("Dismiss saved upload?")
        modal: true
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.Cancel
        contentItem: QQC.Label {
            wrapMode: Text.Wrap
            text: dismissConfirmation.uncertain
                ? qsTr("This upload may have succeeded. Dismissing it removes the local warning, not the trace from OpenStreetMap.")
                : qsTr("Remove this upload from the retry list? The saved track will not be deleted.")
        }
        onAccepted: dialog.uploader.dismissSaved(file)
    }
    QQC.Dialog {
        id: retryConfirmation
        property string file
        property bool uncertain
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        title: qsTr("Retry track upload?")
        modal: true
        standardButtons: QQC.Dialog.Yes | QQC.Dialog.Cancel
        contentItem: QQC.Label {
            wrapMode: Text.Wrap
            text: retryConfirmation.uncertain
                ? qsTr("The previous upload may have succeeded. Confirm that you checked your OpenStreetMap traces before retrying.")
                : qsTr("Retry this saved upload?")
        }
        onAccepted: {
            dialog.submitted = dialog.uploader.retrySaved(file, uncertain)
        }
    }
    footer: QQC.DialogButtonBox {
        QQC.Button {
            objectName: "confirmOsmGpxUpload"
            text: qsTr("Upload")
            visible: !dialog.submitted
            enabled: dialog.account?.signedIn ?? false
            onClicked: {
                dialog.submitted = dialog.uploader.upload(dialog.files, description.text, tags.text, visibility.currentValue)
            }
        }
        QQC.Button {
            text: dialog.submitted ? qsTr("Close") : qsTr("Cancel")
            enabled: !dialog.busy
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
        }
    }
}
