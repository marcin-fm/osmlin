pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "profileTargetHub"
    required property ApplicationProfiles profiles
    required property string profileId
    readonly property var target: profiles.profiles.find(profile => profile.id === profileId)
    property bool invalidated: false
    signal closeRequested
    signal generalRequested(string profileId)
    Connections {
        target: page.profiles
        function onAvailabilityChanged() { page.invalidated = true }
    }
    title: target?.label ?? qsTr("Profile unavailable")
    actions: Kirigami.Action {
        text: qsTr("Back")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }
    ColumnLayout {
        width: page.availableWidth
        QQC.Label {
            Layout.fillWidth: true
            text: page.target && !page.invalidated ? qsTr("Editing profile: %1").arg(page.target.label)
                : qsTr("Profiles changed. Go back and open the profile again.")
            wrapMode: Text.Wrap
        }
        QQC.ItemDelegate {
            objectName: "profileTargetGeneralEntry"
            Layout.fillWidth: true
            activeFocusOnTab: true
            enabled: !!page.target && !page.invalidated
            text: qsTr("General")
            onClicked: page.generalRequested(page.profileId)
        }
    }
}
