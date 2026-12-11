pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "cloudBackupPage"
    required property CloudBackup backup
    signal closeRequested
    readonly property bool signedIn: backup.state === CloudBackup.SignedIn
    readonly property bool awaitingCode: backup.state === CloudBackup.CodeRequired
    function storageSummary(current) {
        let total = 0
        let count = 0
        let incomplete = false
        for (const file of backup.files) {
            if (file.deleted || file.current !== current)
                continue
            ++count
            const size = file.compressedSize
            if (size === undefined || !Number.isSafeInteger(size) || size < 0
                    || total > Number.MAX_SAFE_INTEGER - size)
                incomplete = true
            else
                total += size
        }
        return { count: count, bytes: total, incomplete: incomplete }
    }
    property bool codeHelpVisible: false
    property double trashNow: Date.now()
    onAwaitingCodeChanged: {
        if (!awaitingCode)
            codeHelpVisible = false
    }

    Timer {
        objectName: "cloudTrashClock"
        interval: 60000
        repeat: true
        running: page.visible && page.signedIn && versionFilter.currentIndex === 3
        onRunningChanged: {
            if (running)
                page.trashNow = Date.now()
        }
        onTriggered: page.trashNow = Date.now()
    }

    title: qsTr("OsmAnd Cloud")
    actions: [
        Kirigami.Action {
            text: qsTr("Refresh")
            icon.name: "view-refresh"
            visible: page.signedIn
            enabled: !page.backup.busy
            onTriggered: page.backup.refresh()
        },
        Kirigami.Action {
            text: qsTr("Back")
            icon.name: "go-previous"
            onTriggered: page.closeRequested()
        }
    ]

    QQC.Dialog {
        id: confirmSignOut
        objectName: "confirmCloudSignOutDialog"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        margins: Kirigami.Units.largeSpacing
        width: Math.min(parent.width - 2 * margins, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Sign out of OsmAnd Cloud?")
        onAccepted: {
            email.clear()
            code.clear()
            page.backup.signOut()
        }

        QQC.Label {
            width: parent.width
            text: qsTr("You will need to sign in again to back up or restore data.")
            wrapMode: Text.Wrap
        }

        footer: QQC.DialogButtonBox {
            QQC.Button {
                objectName: "cancelCloudSignOut"
                text: qsTr("Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
            }
            QQC.Button {
                objectName: "confirmCloudSignOut"
                text: qsTr("Sign out")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
            }
        }
    }

    QQC.Dialog {
        id: confirmConflictCloud
        objectName: "confirmCloudConflictCloudDialog"
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Choose cloud version?")
        onAccepted: page.backup.resolveConflictWithCloud()
        QQC.Label {
            width: parent.width
            text: page.backup.conflict.type === "SEARCH_HISTORY" || page.backup.conflict.type === "NAVIGATION_HISTORY"
                  ? qsTr("Merge cloud history with local history? Automatic backup will be paused for review.")
                  : qsTr("Replace this favorites group with the cloud version and keep the local group as a copy?")
            wrapMode: Text.Wrap
        }
        footer: QQC.DialogButtonBox {
            standardButtons: QQC.DialogButtonBox.Cancel
            QQC.Button {
                objectName: "confirmCloudConflictCloud"
                text: qsTr("Choose cloud version")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
            }
        }
    }

    QQC.Dialog {
        id: confirmConflictLocal
        objectName: "confirmCloudConflictLocalDialog"
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Upload local version?")
        onAccepted: page.backup.resolveConflictWithLocal()
        QQC.Label {
            width: parent.width
            text: qsTr("Upload the local version as a new cloud version? Existing cloud versions are retained.")
            wrapMode: Text.Wrap
        }
        footer: QQC.DialogButtonBox {
            standardButtons: QQC.DialogButtonBox.Cancel
            QQC.Button {
                objectName: "confirmCloudConflictLocal"
                text: qsTr("Upload local version")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
            }
        }
    }

    QQC.Dialog {
        id: confirmUpload
        property string itemType
        property string itemKey
        property string itemLabel

        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Back up to OsmAnd Cloud?")
        onAccepted: page.backup.upload(itemType, itemKey)

        QQC.Label {
            width: parent.width
            text: qsTr("%1 will be uploaded to your account as a new cloud version.").arg(confirmUpload.itemLabel)
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }

        footer: QQC.DialogButtonBox {
            standardButtons: QQC.DialogButtonBox.Cancel
            QQC.Button {
                objectName: "confirmCloudUpload"
                text: qsTr("Back up")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
                enabled: page.signedIn && !page.backup.busy
            }
        }
    }

    QQC.Dialog {
        id: confirmDelete
        objectName: "confirmCloudVersionDeleteDialog"
        property var version: ({})
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Delete this cloud version?")
        onAccepted: page.backup.deleteVersion(version)

        QQC.Label {
            width: parent.width
            text: qsTr("Permanently delete the cloud version of %1 from %2?")
                .arg(confirmDelete.version.name || "")
                .arg(Qt.formatDateTime(new Date(confirmDelete.version.updated || 0), Locale.ShortFormat))
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }

        footer: QQC.DialogButtonBox {
            QQC.Button {
                objectName: "cancelCloudVersionDelete"
                text: qsTr("Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
            }
            QQC.Button {
                objectName: "confirmCloudVersionDelete"
                text: qsTr("Delete version")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.DestructiveRole
                onClicked: confirmDelete.accept()
                enabled: page.signedIn && !page.backup.busy
            }
        }
    }

    QQC.Dialog {
        id: confirmRestoreTrash
        property var version: ({})
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Restore cloud file from trash?")
        onAccepted: page.backup.restoreFromTrash(version)
        QQC.Label {
            width: parent.width
            text: qsTr("Restore %1 in the cloud? This does not change local data.").arg(confirmRestoreTrash.version.name || "")
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
        footer: QQC.DialogButtonBox {
            standardButtons: QQC.DialogButtonBox.Cancel
            QQC.Button {
                text: qsTr("Restore from trash")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
                enabled: page.signedIn && !page.backup.busy
            }
        }
    }

    QQC.Dialog {
        id: confirmTrash
        property var version: ({})
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(page.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Move cloud file to trash?")
        onAccepted: page.backup.moveToTrash(version)
        QQC.Label {
            width: parent.width
            text: qsTr("Move %1 and its current appearance settings to cloud trash? Local data will not be deleted.").arg(confirmTrash.version.name || "")
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
        footer: QQC.DialogButtonBox {
            standardButtons: QQC.DialogButtonBox.Cancel
            QQC.Button {
                text: qsTr("Move to trash")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
                enabled: page.signedIn && !page.backup.busy
            }
        }
    }

    ColumnLayout {
        Kirigami.InlineMessage {
            objectName: "cloudBackupError"
            Layout.fillWidth: true
            visible: page.backup.error.length > 0
            type: Kirigami.MessageType.Error
            text: page.backup.error
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        ColumnLayout {
            objectName: "cloudConflictReview"
            Layout.fillWidth: true
            visible: page.signedIn && !!page.backup.conflict.name
            QQC.Label {
                Layout.fillWidth: true
                text: qsTr("Conflict: %1 (%2)").arg(page.backup.conflict.name || "").arg(page.backup.conflict.type || "")
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            QQC.Label {
                objectName: "cloudConflictLocal"
                Layout.fillWidth: true
                text: qsTr("Local: %1 · %2")
                    .arg(Qt.formatDateTime(new Date(page.backup.conflict.modified || 0), Locale.ShortFormat))
                    .arg(UnitFormatter.dataSize(page.backup.conflict.size || 0))
                wrapMode: Text.Wrap
            }
            QQC.Label {
                objectName: "cloudConflictSourceModified"
                Layout.fillWidth: true
                visible: !!page.backup.conflict.remoteRow && !!page.backup.conflict.remoteRow.sourceModified
                text: visible ? qsTr("Cloud source modified: %1")
                                    .arg(Qt.formatDateTime(new Date(page.backup.conflict.remoteRow.sourceModified), Locale.ShortFormat)) : ""
                wrapMode: Text.Wrap
            }
            QQC.Label {
                objectName: "cloudConflictRemote"
                Layout.fillWidth: true
                text: page.backup.conflict.remoteRow && page.backup.conflict.remoteRow.name
                    ? qsTr("Cloud: %1 · %2").arg(Qt.formatDateTime(new Date(page.backup.conflict.remoteRow.updated), Locale.ShortFormat))
                        .arg(page.backup.conflict.remoteRow.deleted ? qsTr("Deleted") : UnitFormatter.dataSize(page.backup.conflict.remoteRow.size))
                    : qsTr("Cloud: no current version")
                wrapMode: Text.Wrap
            }
            QQC.Button {
                objectName: "resolveCloudConflictLocal"
                text: qsTr("Upload local version…")
                enabled: !page.backup.busy && page.backup.autoSync
                    && page.backup.syncCategoryEnabled(page.backup.conflict.type || "")
                    && !!page.backup.conflict.remoteRow && !!page.backup.conflict.remoteRow.name
                    && !page.backup.conflict.remoteRow.deleted
                onClicked: confirmConflictLocal.open()
            }
            QQC.Button {
                objectName: "resolveCloudConflictCloud"
                text: page.backup.conflict.type === "SEARCH_HISTORY" || page.backup.conflict.type === "NAVIGATION_HISTORY" ? qsTr("Merge cloud history…") : qsTr("Choose cloud version…")
                visible: page.backup.conflict.type === "FAVOURITES" || page.backup.conflict.type === "SEARCH_HISTORY" || page.backup.conflict.type === "NAVIGATION_HISTORY"
                enabled: !page.backup.busy && !!page.backup.conflict.remoteRow
                    && !!page.backup.conflict.remoteRow.name && !page.backup.conflict.remoteRow.deleted
                onClicked: confirmConflictCloud.open()
            }
        }
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: page.backup.result.length > 0
            type: Kirigami.MessageType.Positive
            text: page.backup.result
        }

        QQC.BusyIndicator {
            Layout.alignment: Qt.AlignHCenter
            running: page.backup.busy
            visible: running
            Accessible.name: qsTr("Contacting OsmAnd Cloud")
        }

        ColumnLayout {
            visible: !page.signedIn && !page.awaitingCode
            enabled: !page.backup.busy
            QQC.Label {
                Layout.fillWidth: true
                text: qsTr("Sign in to see the file versions stored in your OsmAnd Cloud account.")
                wrapMode: Text.Wrap
            }
            QQC.TextField {
                id: email
                objectName: "cloudEmail"
                readonly property bool validEmail: page.backup.canSubmitEmail(text)
                readonly property bool invalidEmail: text.trim().length > 0 && !validEmail
                Layout.fillWidth: true
                placeholderText: qsTr("Email address")
                Accessible.name: placeholderText
                Accessible.description: invalidEmail ? emailError.text : ""
                inputMethodHints: Qt.ImhEmailCharactersOnly
                maximumLength: 254
                onAccepted: {
                    if (validEmail)
                        page.backup.begin(text, true)
                }
            }
            Kirigami.InlineMessage {
                id: emailError
                objectName: "cloudEmailError"
                Layout.fillWidth: true
                visible: email.invalidEmail
                type: Kirigami.MessageType.Error
                text: qsTr("Enter a valid email address.")
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            QQC.Button {
                objectName: "cloudSignIn"
                text: qsTr("Sign in")
                enabled: email.validEmail
                onClicked: page.backup.begin(email.text, true)
            }
            QQC.Button {
                objectName: "cloudCreateAccount"
                text: qsTr("Create an account")
                enabled: email.validEmail
                onClicked: page.backup.begin(email.text, false)
            }
        }

        ColumnLayout {
            visible: page.awaitingCode
            enabled: !page.backup.busy
            QQC.Label {
                Layout.fillWidth: true
                text: qsTr("Enter the code sent to %1.").arg(page.backup.email)
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            QQC.TextField {
                id: code
                objectName: "cloudCode"
                Layout.fillWidth: true
                placeholderText: qsTr("Verification code")
                Accessible.name: placeholderText
                inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                maximumLength: 128
                onAccepted: {
                    if (text.trim().length > 0)
                        page.backup.verify(text)
                }
            }
            Flow {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing
                QQC.Button {
                    objectName: "cloudVerify"
                    text: qsTr("Verify")
                    enabled: code.text.trim().length > 0
                    onClicked: page.backup.verify(code.text)
                }
                QQC.Button {
                    objectName: "cloudCodeMissing"
                    text: qsTr("Didn't receive the code?")
                    onClicked: {
                        if (page.backup.codeResendDue()) {
                            page.codeHelpVisible = false
                            page.backup.resend()
                        } else {
                            page.codeHelpVisible = true
                        }
                    }
                }
                QQC.Button {
                    text: qsTr("Change email")
                    onClicked: {
                        code.clear()
                        page.backup.signOut()
                    }
                }
            }
            QQC.Label {
                objectName: "cloudCodeHelp"
                Layout.fillWidth: true
                visible: page.codeHelpVisible
                text: qsTr("Check your spam folder or request another verification code.")
                wrapMode: Text.Wrap
            }
            QQC.Button {
                objectName: "cloudResendCode"
                visible: page.codeHelpVisible
                text: qsTr("Send another code")
                onClicked: page.backup.resend()
            }
        }

        ColumnLayout {
            visible: page.signedIn
            QQC.Label {
                Layout.fillWidth: true
                text: page.backup.email
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            QQC.Label {
                objectName: "cloudLastBackupTime"
                Layout.fillWidth: true
                visible: page.backup.lastBackupTime > 0
                text: qsTr("Latest listed cloud file version: %1")
                    .arg(Qt.formatDateTime(new Date(page.backup.lastBackupTime), Locale.ShortFormat))
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            QQC.Label {
                objectName: "cloudLastManualUploadTime"
                Layout.fillWidth: true
                visible: page.backup.lastManualUploadTime > 0
                text: qsTr("Last completed manual item backup: %1")
                    .arg(Qt.formatDateTime(new Date(page.backup.lastManualUploadTime), Locale.ShortFormat))
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            QQC.Label {
                objectName: "cloudLastManualRestoreTime"
                Layout.fillWidth: true
                visible: page.backup.lastManualRestoreTime > 0
                text: qsTr("Last completed manual item restore: %1")
                    .arg(Qt.formatDateTime(new Date(page.backup.lastManualRestoreTime), Locale.ShortFormat))
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            QQC.Switch {
                objectName: "cloudAutoSync"
                text: qsTr("Automatically back up selected categories")
                checked: page.backup.autoSync
                onClicked: {
                    page.backup.autoSync = checked
                    checked = Qt.binding(() => page.backup.autoSync)
                }
            }
            Kirigami.InlineMessage {
                objectName: "cloudPreferenceError"
                Layout.fillWidth: true
                visible: page.backup.preferenceError.length > 0
                type: Kirigami.MessageType.Error
                text: page.backup.preferenceError
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
            QQC.Label {
                Layout.fillWidth: true
                text: qsTr("Automatic backup runs while signed in. Existing cloud changes require review; local deletions are not synchronized.")
                wrapMode: Text.Wrap
            }
            QQC.Button {
                objectName: "cloudRetryPending"
                text: qsTr("Retry interrupted upload")
                enabled: !page.backup.busy && page.backup.autoSync
                onClicked: page.backup.retryPendingUpload()
            }
            QQC.Label {
                Layout.fillWidth: true
                text: qsTr("A retry checks the cloud first, but may create another version if a previous upload succeeded and is not yet listed.")
                wrapMode: Text.Wrap
            }
            Repeater {
                model: [
                    {type: "GPX", label: qsTr("Tracks")},
                    {type: "FAVOURITES", label: qsTr("Favorites")},
                    {type: "SEARCH_HISTORY", label: qsTr("Search history")},
                    {type: "NAVIGATION_HISTORY", label: qsTr("Navigation history")}
                ]
                delegate: QQC.CheckBox {
                    required property var modelData
                    objectName: "cloudCategory" + modelData.type
                    text: modelData.label
                    checked: page.signedIn && page.backup.syncCategoryEnabled(modelData.type)
                    onClicked: {
                        page.backup.setSyncCategoryEnabled(modelData.type, checked)
                        checked = Qt.binding(() => page.signedIn && page.backup.syncCategoryEnabled(modelData.type))
                    }
                }
            }
            QQC.Button {
                text: qsTr("Back up selected categories now")
                enabled: page.backup.autoSync && !page.backup.busy
                onClicked: page.backup.syncNow()
            }
            QQC.Label {
                visible: page.backup.lastSyncTime > 0
                text: qsTr("Last completed automatic backup: %1")
                    .arg(Qt.formatDateTime(new Date(page.backup.lastSyncTime), Locale.ShortFormat))
                wrapMode: Text.Wrap
            }
            QQC.Button {
                objectName: "cloudSignOut"
                text: qsTr("Sign out")
                onClicked: confirmSignOut.open()
            }
            QQC.ComboBox {
                id: localItem
                objectName: "cloudLocalItem"
                Layout.fillWidth: true
                visible: count > 0
                model: page.signedIn ? page.backup.localItems : []
                textRole: "label"
                Accessible.name: qsTr("Item to back up")
                enabled: !page.backup.busy
            }
            QQC.Button {
                objectName: "uploadCloudGpx"
                visible: localItem.count > 0
                enabled: !page.backup.busy && localItem.currentIndex >= 0
                text: qsTr("Back up local item")
                onClicked: {
                    const item = localItem.model[localItem.currentIndex]
                    confirmUpload.itemType = item.type
                    confirmUpload.itemKey = item.key
                    confirmUpload.itemLabel = item.label
                    confirmUpload.open()
                }
            }
            QQC.Label {
                Layout.fillWidth: true
                text: qsTr("Browse cloud files")
            }
            QQC.Label {
                objectName: "cloudCurrentStorage"
                Layout.fillWidth: true
                readonly property var summary: page.storageSummary(true)
                visible: summary.count > 0
                text: summary.incomplete
                      ? qsTr("Current files: at least %1 compressed (some sizes unavailable)").arg(UnitFormatter.dataSize(summary.bytes))
                      : qsTr("Current files: %1 compressed").arg(UnitFormatter.dataSize(summary.bytes))
                wrapMode: Text.Wrap
            }
            QQC.Label {
                objectName: "cloudHistoryStorage"
                Layout.fillWidth: true
                readonly property var summary: page.storageSummary(false)
                visible: summary.count > 0
                text: summary.incomplete
                      ? qsTr("Historical versions: at least %1 compressed (some sizes unavailable)").arg(UnitFormatter.dataSize(summary.bytes))
                      : qsTr("Historical versions: %1 compressed").arg(UnitFormatter.dataSize(summary.bytes))
                wrapMode: Text.Wrap
            }
            QQC.ComboBox {
                id: versionFilter
                objectName: "cloudVersionFilter"
                Layout.fillWidth: true
                Accessible.name: qsTr("Cloud file view")
                model: [qsTr("All versions"), qsTr("Current files"), qsTr("History"), qsTr("Trash")]
            }
            QQC.ComboBox {
                id: categoryFilter
                objectName: "cloudCategoryFilter"
                Layout.fillWidth: true
                Accessible.name: qsTr("Cloud file category")
                model: {
                    const types = []
                    for (const file of page.backup.files) {
                        if (!types.includes(file.type))
                            types.push(file.type)
                    }
                    return [qsTr("All categories")].concat(types.sort())
                }
            }
            QQC.Label {
                objectName: "cloudTrashRetention"
                Layout.fillWidth: true
                visible: versionFilter.currentIndex === 3
                text: qsTr("OsmAnd Cloud lets you restore files from Trash for 30 days after deletion.")
                wrapMode: Text.Wrap
            }
            Kirigami.PlaceholderMessage {
                objectName: "cloudInventoryEmpty"
                Layout.fillWidth: true
                visible: !page.backup.busy && !page.backup.error.length && cloudFiles.count === 0
                text: {
                    if (versionFilter.currentIndex === 3 && categoryFilter.currentIndex <= 0)
                        return qsTr("Trash is empty")
                    return page.backup.files.length === 0 ? qsTr("No cloud files") : qsTr("No files match this view")
                }
            }
            Repeater {
                id: cloudFiles
                model: {
                    if (!page.signedIn)
                        return []
                    const view = versionFilter.currentIndex
                    const category = categoryFilter.currentIndex > 0 ? categoryFilter.currentText : ""
                    const files = Array.from(page.backup.files).filter(file => {
                        if (category && category !== file.type)
                            return false
                        switch (view) {
                        case 1: return file.current && !file.deleted
                        case 2: return !file.current && !file.deleted
                        case 3: return file.current && file.deleted
                        default: return true
                        }
                    })
                    // Android presents trash in descending deletion time; keep
                    // the service order in the other inventory views.
                    if (view === 3)
                        files.sort((a, b) => b.updated - a.updated)
                    return files
                }
                delegate: ColumnLayout {
                    id: entry
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    QQC.Label {
                        objectName: "cloudTrashMonth"
                        Layout.fillWidth: true
                        visible: text.length > 0
                        text: {
                            if (versionFilter.currentIndex !== 3)
                                return ""
                            const date = new Date(entry.modelData.updated)
                            const previousFile = cloudFiles.model[entry.index - 1]
                            if (previousFile) {
                                const previous = new Date(previousFile.updated)
                                if (date.getFullYear() === previous.getFullYear() && date.getMonth() === previous.getMonth())
                                    return ""
                            }
                            return date.toLocaleDateString(Qt.locale(), "MMMM yyyy")
                        }
                        font.bold: true
                    }
                    Kirigami.Separator { Layout.fillWidth: true }
                    QQC.Label {
                        objectName: "cloudFileName"
                        Layout.fillWidth: true
                        text: entry.modelData.name
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                    }
                    QQC.Label {
                        objectName: "cloudFileSourceModified"
                        Layout.fillWidth: true
                        visible: !entry.modelData.deleted && !entry.modelData.metadata
                                 && entry.modelData.sourceModified !== undefined
                        text: visible ? qsTr("Source modified: %1")
                                        .arg(new Date(entry.modelData.sourceModified).toLocaleString(Qt.locale(), Locale.ShortFormat)) : ""
                        wrapMode: Text.Wrap
                    }
                    QQC.Label {
                        objectName: "cloudCompressedSize"
                        Layout.fillWidth: true
                        visible: !entry.modelData.deleted && entry.modelData.compressedSize !== undefined
                        text: visible ? qsTr("Compressed size: %1").arg(UnitFormatter.dataSize(entry.modelData.compressedSize)) : ""
                        wrapMode: Text.Wrap
                    }
                    QQC.Label {
                        objectName: "cloudFileSummary"
                        Layout.fillWidth: true
                        text: {
                            if (versionFilter.currentIndex === 3) {
                                const deletion = page.backup.trashDeletionDescription(entry.modelData.updated,
                                                                                      page.trashNow)
                                return qsTr("%1 · %2").arg(entry.modelData.type).arg(deletion || qsTr("Deleted"))
                            }
                            return qsTr("%1 · %2 · %3 · %4")
                                .arg(entry.modelData.type)
                                .arg(Qt.formatDateTime(new Date(entry.modelData.updated), Locale.ShortFormat))
                                .arg(entry.modelData.deleted ? qsTr("Deleted")
                                     : entry.modelData.metadata ? qsTr("Metadata")
                                     : UnitFormatter.dataSize(entry.modelData.size))
                                .arg(entry.modelData.current ? (entry.modelData.deleted ? qsTr("In trash") : qsTr("Current"))
                                                           : qsTr("Historical version"))
                        }
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                    }
                    QQC.Button {
                        objectName: "restoreCloudGpx"
                        visible: page.backup.canRestore(entry.modelData)
                        enabled: !page.backup.busy
                        text: qsTr("Restore copy")
                        onClicked: page.backup.restore(entry.modelData)
                    }
                    QQC.Button {
                        objectName: "trashCloudFile"
                        visible: page.backup.canMoveToTrash(entry.modelData)
                        enabled: !page.backup.busy
                        text: qsTr("Move to trash…")
                        onClicked: {
                            confirmTrash.version = entry.modelData
                            confirmTrash.open()
                        }
                    }
                    QQC.Button {
                        objectName: "restoreCloudTrash"
                        visible: page.backup.canRestoreFromTrash(entry.modelData)
                        enabled: !page.backup.busy
                        text: qsTr("Restore from trash…")
                        onClicked: {
                            confirmRestoreTrash.version = entry.modelData
                            confirmRestoreTrash.open()
                        }
                    }
                    QQC.Button {
                        objectName: "deleteCloudVersion"
                        visible: !entry.modelData.deleted
                        enabled: !page.backup.busy
                        text: qsTr("Delete version…")
                        onClicked: {
                            confirmDelete.version = entry.modelData
                            confirmDelete.open()
                        }
                    }
                }
            }
        }
    }
}
