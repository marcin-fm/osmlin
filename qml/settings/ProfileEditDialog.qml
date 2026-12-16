pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: editProfile
    objectName: "editApplicationProfileDialog"
    required property ApplicationProfiles profiles
    required property var activeProfile
    required property var profileOptions
    property bool renaming: false
    property string profileId
    property bool invalidName: false
    title: renaming ? qsTranslate("ProfilesPage", "Rename profile")
                    : qsTranslate("ProfilesPage", "New profile")
    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min((QQC.Overlay.overlay?.width ?? Kirigami.Units.gridUnit * 22)
                    - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
    modal: true

    function begin(rename) {
        renaming = rename
        profileId = profiles.active
        nameField.text = rename ? activeProfile.label : ""
        invalidName = false
        open()
    }

    onOpened: {
        nameField.forceActiveFocus()
        nameField.selectAll()
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing
        QQC.Label {
            visible: !editProfile.renaming
            text: qsTranslate("ProfilesPage", "Copy settings from")
        }
        AvailableProfileCombo {
            id: source
            objectName: "newApplicationProfileSource"
            Layout.fillWidth: true
            visible: !editProfile.renaming
            profileOptions: editProfile.profileOptions
            currentValue: editProfile.profileId
        }
        QQC.TextField {
            id: nameField
            objectName: "applicationProfileName"
            Layout.fillWidth: true
            placeholderText: qsTranslate("ProfilesPage", "Profile name")
            Accessible.name: placeholderText
            onAccepted: if (saveName.enabled) saveName.clicked()
            onTextEdited: editProfile.invalidName = false
        }
        QQC.Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            visible: editProfile.invalidName
            text: qsTranslate("ProfilesPage", "Choose a unique profile name.")
        }
    }

    footer: QQC.DialogButtonBox {
        QQC.Button {
            id: saveName
            objectName: "saveApplicationProfile"
            text: qsTranslate("ProfilesPage", "Save")
            enabled: nameField.text.trim().length > 0
            onClicked: {
                if (editProfile.renaming) {
                    if (!editProfile.profiles.renameProfile(editProfile.profileId, nameField.text)) {
                        editProfile.invalidName = true
                        return
                    }
                } else {
                    const profile = editProfile.profiles.createProfile(source.currentValue, nameField.text)
                    if (!profile) {
                        editProfile.invalidName = true
                        return
                    }
                    editProfile.profiles.active = profile
                }
                editProfile.close()
            }
        }
        QQC.Button {
            text: qsTranslate("ProfilesPage", "Cancel")
            onClicked: editProfile.close()
        }
    }
}
