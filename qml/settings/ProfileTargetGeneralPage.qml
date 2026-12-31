pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "profileTargetGeneral"
    required property ApplicationProfiles profiles
    required property string profileId
    readonly property var target: profiles.profiles.find(profile => profile.id === profileId)
    property int angleRevision: 0
    readonly property int angle: {
        return angleRevision >= 0 ? profiles.angleUnitForProfile(profileId) : -1
    }
    signal closeRequested
    title: qsTr("General")
    actions: Kirigami.Action {
        text: qsTr("Back")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }
    Connections {
        target: page.profiles
        function onProfileAngleUnitChanged(id) {
            if (id === page.profileId)
                ++page.angleRevision
        }
        function onAvailabilityChanged() {
            // A removed or replaced profile must never receive a pending edit.
            if (angleSheet.visible)
                angleSheet.close()
            page.targetChangedWhileEditing = true
        }
    }
    property bool targetChangedWhileEditing: false
    header: QQC.Label {
        text: page.target && !page.targetChangedWhileEditing
              ? qsTr("Editing profile: %1").arg(page.target.label)
              : qsTr("Profiles changed. Go back and open the profile again.")
        wrapMode: Text.Wrap
        padding: Kirigami.Units.largeSpacing
        Accessible.role: Accessible.Heading
    }
    ColumnLayout {
        width: page.availableWidth
        QQC.Label {
            text: qsTr("Units & formats")
            font.bold: true
            Layout.margins: Kirigami.Units.largeSpacing
        }
        QQC.Label {
            visible: page.targetChangedWhileEditing
            text: qsTr("Profiles changed. Open the editor again to continue.")
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        QQC.ItemDelegate {
            id: angleRow
            objectName: "profileTargetAngle"
            readonly property string kind: "Angle"
            readonly property string title: qsTr("Angular unit")
            readonly property string description: ""
            readonly property int currentUnit: page.angle
            readonly property var options: angleSheet.angleUnits
            Layout.fillWidth: true
            enabled: !!page.target && !page.targetChangedWhileEditing && page.angle >= 0
            text: options.find(option => option.unit === currentUnit)?.name ?? ""
            Accessible.name: qsTr("%1, Angular unit: %2").arg(page.target?.label ?? "").arg(text)
            contentItem: ColumnLayout {
                QQC.Label { text: angleRow.title }
                QQC.Label { text: angleRow.text }
            }
            onClicked: {
                angleSheet.openFor(angleRow)
            }
        }
    }
    ProfileUnitSheet {
        id: angleSheet
        initialUnit: page.angle
        unitRow: angleRow
        selectionColor: page.target?.color ?? Kirigami.Theme.highlightColor
        scopeName: page.target?.label ?? ""
        onUnitApplied: (kind, unit) => {
            if (page.targetChangedWhileEditing || !page.target
                    || !page.profiles.setAngleUnitForProfile(page.profileId, unit))
                page.targetChangedWhileEditing = true
        }
    }
}
