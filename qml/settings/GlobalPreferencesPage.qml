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
        availableProfileOptions: page.profiles ? page.profiles.profiles.filter(profile => profile.available) : []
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
            visible: !!page.profiles
            text: qsTr("Startup")
        }
        QQC.Label {
            visible: !!page.profiles
            text: qsTr("Default profile")
        }
        QQC.Button {
            objectName: "globalSettingsStartupEditor"
            visible: !!page.profiles
            Layout.fillWidth: true
            text: !page.profiles ? "" : page.profiles.rememberLast ? qsTr("Last used")
                : (page.profiles.profiles.find(profile => profile.id === page.profiles.startup)?.label ?? "")
            Accessible.name: qsTr("Default profile, all profiles: %1").arg(text)
            contentItem: QQC.Label {
                text: parent.text
                wrapMode: Text.Wrap
                color: parent.palette.buttonText
                verticalAlignment: Text.AlignVCenter
            }
            onClicked: startupSheet.open()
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
