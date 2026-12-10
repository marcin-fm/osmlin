pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

Kirigami.ScrollablePage {
    id: page
    objectName: "settingsLandingPage"
    title: qsTr("Settings")

    required property var activeProfile
    required property bool localBackupAvailable
    required property bool cloudAvailable
    signal closeRequested
    signal globalRequested
    signal configureRequested
    signal manageRequested
    signal localBackupRequested
    signal cloudRequested

    actions: Kirigami.Action {
        text: qsTr("Back")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }

    component SettingsRow: QQC.ItemDelegate {
        Layout.fillWidth: true
        Layout.minimumHeight: Kirigami.Units.gridUnit * 3
    }

    ColumnLayout {
        width: page.availableWidth
        spacing: 0

        SettingsRow {
            objectName: "settingsGlobal"
            text: qsTr("osmlin settings")
            icon.name: "configure"
            onClicked: page.globalRequested()
        }
        SettingsRow {
            objectName: "settingsCloud"
            visible: page.cloudAvailable
            text: qsTr("OsmAnd Cloud")
            icon.name: "folder-cloud"
            onClicked: page.cloudRequested()
        }
        SettingsRow {
            id: configureProfile
            objectName: "settingsSelectedProfile"
            visible: !!page.activeProfile
            text: page.activeProfile?.label ?? ""
            Accessible.name: qsTr("Configure profile: %1").arg(text)
            onClicked: page.configureRequested()
            contentItem: RowLayout {
                spacing: Kirigami.Units.mediumSpacing
                Kirigami.Icon {
                    source: page.activeProfile?.icon ?? ""
                    isMask: true
                    color: page.activeProfile?.color ?? Kirigami.Theme.textColor
                    Layout.preferredWidth: Kirigami.Units.iconSizes.medium
                    Layout.preferredHeight: Layout.preferredWidth
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    QQC.Label {
                        Layout.fillWidth: true
                        text: configureProfile.text
                        elide: Text.ElideRight
                    }
                    QQC.Label {
                        Layout.fillWidth: true
                        text: qsTr("Configure profile")
                        elide: Text.ElideRight
                    }
                }
            }
        }
        SettingsRow {
            objectName: "settingsManageProfiles"
            visible: !!page.activeProfile
            text: qsTr("Manage app profiles")
            icon.name: "view-list-details"
            onClicked: page.manageRequested()
        }
        SettingsRow {
            objectName: "settingsLocalBackup"
            visible: page.localBackupAvailable
            text: qsTr("Backup and restore")
            icon.name: "document-export"
            onClicked: page.localBackupRequested()
        }
    }
}
