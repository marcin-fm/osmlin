pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "settingsLandingPage"
    title: qsTr("Settings")

    required property var activeProfile
    required property ApplicationProfiles profiles
    required property bool localBackupAvailable
    required property bool cloudAvailable
    signal closeRequested
    signal globalRequested
    signal configureRequested
    signal importRequested
    signal exportRequested
    signal localBackupRequested
    signal cloudRequested

    actions: Kirigami.Action {
        text: qsTr("Back")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }

    component SettingsRow: QQC.ItemDelegate {
        id: row
        property bool monochromeIcon: true
        Layout.fillWidth: true
        Layout.minimumHeight: Kirigami.Units.gridUnit * 3
        contentItem: RowLayout {
            spacing: Kirigami.Units.mediumSpacing
            Kirigami.Icon {
                source: row.icon.name
                isMask: row.monochromeIcon
                color: Kirigami.Theme.textColor
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Layout.preferredWidth
            }
            QQC.Label {
                Layout.fillWidth: true
                text: row.text
                elide: Text.ElideRight
            }
        }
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
            monochromeIcon: false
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
            objectName: "settingsLocalBackup"
            visible: page.localBackupAvailable
            text: qsTr("Backup and restore")
            icon.name: "document-export"
            onClicked: page.localBackupRequested()
        }
        QQC.Label {
            text: qsTr("App profiles")
            font.bold: true
            Layout.margins: Kirigami.Units.largeSpacing
        }
        Repeater {
            model: page.profiles.profiles.filter(profile => profile.id !== "default")
            ContrastSwitchDelegate {
                id: profileRow
                required property var modelData
                objectName: "settingsEnableProfile-" + modelData.id
                Layout.fillWidth: true
                Layout.minimumHeight: 48
                text: modelData.label
                checked: modelData.available
                contentItem: Item {
                    readonly property real switchSpace: profileRow.indicator.width + profileRow.spacing
                    implicitWidth: profileContent.implicitWidth + switchSpace
                    implicitHeight: profileContent.implicitHeight
                    RowLayout {
                        id: profileContent
                        objectName: "profileSwitchContent"
                        x: profileRow.mirrored ? parent.switchSpace : 0
                        width: Math.max(0, parent.width - parent.switchSpace)
                        height: parent.height
                        spacing: Kirigami.Units.mediumSpacing
                        Kirigami.Icon {
                            source: modelData.icon
                            isMask: true
                            color: Kirigami.Theme.textColor
                            Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                            Layout.preferredHeight: Layout.preferredWidth
                        }
                        QQC.Label {
                            Layout.fillWidth: true
                            text: modelData.label
                            elide: Text.ElideRight
                        }
                    }
                }
                onToggled: page.profiles.setAvailable(modelData.id, checked)
            }
        }
        SettingsRow {
            objectName: "settingsCreateProfile"
            text: qsTr("New profile")
            icon.name: "list-add"
            onClicked: createProfile.begin(false)
        }
        SettingsRow {
            objectName: "settingsImportProfiles"
            text: qsTr("Import app profiles")
            icon.name: "document-open"
            onClicked: page.importRequested()
        }
        SettingsRow {
            objectName: "settingsExportProfile"
            text: qsTr("Export current profile")
            icon.name: "document-save-as"
            onClicked: page.exportRequested()
        }
    }

    ProfileEditDialog {
        id: createProfile
        profiles: page.profiles
        activeProfile: page.activeProfile
        profileOptions: page.profiles.profiles.filter(profile => profile.available)
    }
}
