pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "globalPreferencesPage"
    title: qsTr("osmlin settings")

    required property ApplicationProfiles profiles
    required property bool storageAvailable
    signal closeRequested
    signal languageRequested
    signal storageRequested

    actions: Kirigami.Action {
        text: qsTr("Back")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }

    Kirigami.FormLayout {
        ContrastSwitchDelegate {
            objectName: "globalSettingsRememberProfile"
            Kirigami.FormData.label: qsTr("Startup:")
            visible: page.profiles !== null
            text: qsTr("Use last profile")
            checked: page.profiles?.rememberLast ?? false
            onToggled: page.profiles.rememberLast = checked
        }
        QQC.ComboBox {
            objectName: "globalSettingsStartupProfile"
            Kirigami.FormData.label: qsTr("Default profile:")
            implicitWidth: Kirigami.Units.gridUnit * 10
            visible: page.profiles !== null
            enabled: !(page.profiles?.rememberLast ?? false)
            model: page.profiles?.profiles.filter(profile => profile.available) ?? []
            textRole: "label"
            valueRole: "id"
            currentValue: page.profiles?.startup ?? ""
            onActivated: page.profiles.startup = currentValue
        }
        QQC.Button {
            objectName: "globalSettingsLanguage"
            text: qsTr("Display language")
            icon.name: "preferences-desktop-locale"
            onClicked: page.languageRequested()
        }
        QQC.Button {
            objectName: "globalSettingsStorage"
            visible: page.storageAvailable
            text: qsTr("Data storage")
            icon.name: "drive-harddisk"
            onClicked: page.storageRequested()
        }
    }
}
