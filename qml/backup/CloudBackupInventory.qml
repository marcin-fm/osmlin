pragma Translator: "CloudBackupPage"
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

ColumnLayout {
    id: inventory
    required property CloudBackup backup
    required property bool signedIn
    required property real availableWidth
    property double trashNow: Date.now()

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

    Timer {
        objectName: "cloudTrashClock"
        interval: 60000
        repeat: true
        running: inventory.visible && inventory.signedIn && versionFilter.currentIndex === 3
        onRunningChanged: {
            if (running)
                inventory.trashNow = Date.now()
        }
        onTriggered: inventory.trashNow = Date.now()
    }

    QQC.Dialog {
        id: confirmDelete
        objectName: "confirmCloudVersionDeleteDialog"
        property var version: ({})
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(inventory.availableWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Delete this cloud version?")
        onAccepted: inventory.backup.deleteVersion(version)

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
                enabled: inventory.signedIn && !inventory.backup.busy
            }
        }
    }

    component TrashConfirmation: QQC.Dialog {
        id: trashConfirmation
        property var version: ({})
        required property string message
        required property string actionText
        anchors.centerIn: QQC.Overlay.overlay
        width: Math.min(inventory.availableWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
        modal: true
        QQC.Label {
            width: parent.width
            text: trashConfirmation.message
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
        footer: QQC.DialogButtonBox {
            standardButtons: QQC.DialogButtonBox.Cancel
            QQC.Button {
                text: trashConfirmation.actionText
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
                enabled: inventory.signedIn && !inventory.backup.busy
            }
        }
    }

    TrashConfirmation {
        id: confirmRestoreTrash
        title: qsTr("Restore cloud file from trash?")
        message: qsTr("Restore %1 in the cloud? This does not change local data.").arg(confirmRestoreTrash.version.name || "")
        actionText: qsTr("Restore from trash")
        onAccepted: inventory.backup.restoreFromTrash(version)
    }

    TrashConfirmation {
        id: confirmTrash
        title: qsTr("Move cloud file to trash?")
        message: qsTr("Move %1 and its current appearance settings to cloud trash? Local data will not be deleted.").arg(confirmTrash.version.name || "")
        actionText: qsTr("Move to trash")
        onAccepted: inventory.backup.moveToTrash(version)
    }


    QQC.Label {
        Layout.fillWidth: true
        text: qsTr("Browse cloud files")
    }
    QQC.Label {
        objectName: "cloudCurrentStorage"
        Layout.fillWidth: true
        readonly property var summary: inventory.storageSummary(true)
        visible: summary.count > 0
        text: summary.incomplete
              ? qsTr("Current files: at least %1 compressed (some sizes unavailable)").arg(UnitFormatter.dataSize(summary.bytes))
              : qsTr("Current files: %1 compressed").arg(UnitFormatter.dataSize(summary.bytes))
        wrapMode: Text.Wrap
    }
    QQC.Label {
        objectName: "cloudHistoryStorage"
        Layout.fillWidth: true
        readonly property var summary: inventory.storageSummary(false)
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
            for (const file of inventory.backup.files) {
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
        visible: !inventory.backup.busy && !inventory.backup.error.length && cloudFiles.count === 0
        text: {
            if (versionFilter.currentIndex === 3 && categoryFilter.currentIndex <= 0)
                return qsTr("Trash is empty")
            return inventory.backup.files.length === 0 ? qsTr("No cloud files") : qsTr("No files match this view")
        }
    }
    Repeater {
        id: cloudFiles
        model: {
            if (!inventory.signedIn)
                return []
            const view = versionFilter.currentIndex
            const category = categoryFilter.currentIndex > 0 ? categoryFilter.currentText : ""
            const files = Array.from(inventory.backup.files).filter(file => {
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
                        const deletion = inventory.backup.trashDeletionDescription(entry.modelData.updated,
                                                                              inventory.trashNow)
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
                visible: inventory.backup.canRestore(entry.modelData)
                enabled: !inventory.backup.busy
                text: qsTr("Restore copy")
                onClicked: inventory.backup.restore(entry.modelData)
            }
            QQC.Button {
                objectName: "trashCloudFile"
                visible: inventory.backup.canMoveToTrash(entry.modelData)
                enabled: !inventory.backup.busy
                text: qsTr("Move to trash…")
                onClicked: {
                    confirmTrash.version = entry.modelData
                    confirmTrash.open()
                }
            }
            QQC.Button {
                objectName: "restoreCloudTrash"
                visible: inventory.backup.canRestoreFromTrash(entry.modelData)
                enabled: !inventory.backup.busy
                text: qsTr("Restore from trash…")
                onClicked: {
                    confirmRestoreTrash.version = entry.modelData
                    confirmRestoreTrash.open()
                }
            }
            QQC.Button {
                objectName: "deleteCloudVersion"
                visible: !entry.modelData.deleted
                enabled: !inventory.backup.busy
                text: qsTr("Delete version…")
                onClicked: {
                    confirmDelete.version = entry.modelData
                    confirmDelete.open()
                }
            }
        }
    }
}
