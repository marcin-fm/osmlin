pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "globalPreferencesPage"
    title: qsTr("Application settings")

    required property ApplicationProfiles profiles
    required property bool storageAvailable
    property bool historyAvailable: false
    signal closeRequested
    signal languageRequested
    signal storageRequested
    signal historyRequested

    ProfileStartupSheet {
        id: startupSheet
        profiles: page.profiles
        availableProfileOptions: page.profiles.profiles.filter(profile => profile.available)
        selectionColor: Kirigami.Theme.highlightColor
    }

    actions: Kirigami.Action {
        text: qsTr("Back")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        QQC.Label {
            objectName: "globalSettingsScope"
            Layout.fillWidth: true
            text: qsTr("These settings apply to all profiles.")
            wrapMode: Text.WordWrap
        }

        Kirigami.Heading {
            level: 2
            text: qsTr("Startup")
        }
        ContrastSwitchDelegate {
            objectName: "globalSettingsRememberProfile"
            Layout.fillWidth: true
            visible: page.profiles !== null
            text: qsTr("Use last profile")
            checked: page.profiles?.rememberLast ?? false
            onToggled: page.profiles.rememberLast = checked
        }
        QQC.Label {
            text: qsTr("Default profile")
        }
        QQC.Button {
            objectName: "globalSettingsStartupEditor"
            text: page.profiles.rememberLast ? qsTr("Last used")
                : (page.profiles.profiles.find(profile => profile.id === page.profiles.startup)?.label ?? "")
            Accessible.name: qsTr("Default profile, all profiles: %1").arg(text)
            onClicked: startupSheet.open()
        }
        QQC.ComboBox {
            objectName: "globalSettingsStartupProfile"
            Accessible.name: qsTr("Default profile")
            implicitWidth: Kirigami.Units.gridUnit * 10
            visible: page.profiles !== null
            enabled: !(page.profiles?.rememberLast ?? false)
            model: page.profiles?.profiles.filter(profile => profile.available) ?? []
            textRole: "label"
            valueRole: "id"
            currentValue: page.profiles?.startup ?? ""
            onActivated: page.profiles.startup = currentValue
        }
        Kirigami.Heading {
            level: 2
            text: qsTr("Language")
        }
        QQC.Button {
            objectName: "globalSettingsLanguage"
            text: qsTr("Display language")
            icon.name: "preferences-desktop-locale"
            onClicked: page.languageRequested()
        }
        Kirigami.Heading {
            level: 2
            visible: page.storageAvailable
            text: qsTr("Storage")
        }
        QQC.Button {
            objectName: "globalSettingsStorage"
            visible: page.storageAvailable
            text: qsTr("Data storage")
            icon.name: "drive-harddisk"
            onClicked: page.storageRequested()
        }
        Kirigami.Heading {
            level: 2
            visible: page.historyAvailable
            text: qsTr("Privacy")
        }
        QQC.Button {
            objectName: "globalSettingsHistory"
            visible: page.historyAvailable
            text: qsTr("Search history")
            icon.name: "document-open-recent"
            onClicked: page.historyRequested()
        }
    }
}
