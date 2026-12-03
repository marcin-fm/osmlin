pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "navigationInfoDialog"

    property NavigationInfo info
    property bool configuring: false
    property string latestAnnouncement: ""

    anchors.centerIn: parent
    width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 22)
    title: configuring ? qsTr("Accessibility settings") : qsTr("Navigation information")
    modal: true
    standardButtons: QQC.Dialog.Close
    onClosed: {
        configuring = false
        latestAnnouncement = ""
    }
    onOpened: settingsButton.forceActiveFocus(Qt.PopupFocusReason)

    function updateCompass() {
        info?.listenToCompass(visible && !configuring && info.enabled)
    }

    onVisibleChanged: updateCompass()
    onConfiguringChanged: {
        updateCompass()
        if (opened) {
            if (configuring)
                modeControl.forceActiveFocus(Qt.OtherFocusReason)
            else
                settingsButton.forceActiveFocus(Qt.OtherFocusReason)
        }
    }
    Connections {
        target: dialog.info
        function onEnabledChanged() { dialog.updateCompass() }
        function onAnnounce(message) {
            if (dialog.visible)
                dialog.latestAnnouncement = message
        }
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        ColumnLayout {
            visible: !dialog.configuring

            QQC.Label {
                objectName: "navigationLocationUnavailable"
                Layout.fillWidth: true
                visible: (dialog.info?.enabled ?? false) && dialog.info.status.length === 0
                text: qsTr("No location information available. Check the location service and permissions.")
                wrapMode: Text.Wrap
            }
            QQC.Label {
                objectName: "navigationCompassUnavailable"
                Layout.fillWidth: true
                visible: (dialog.info?.enabled ?? false) && (dialog.info?.hasTarget ?? false)
                         && !(dialog.info?.headingAvailable ?? false)
                text: qsTr("Compass heading unavailable. Direction uses your course when moving, or a compass direction otherwise. Heading alignment feedback requires a compass.")
                wrapMode: Text.Wrap
            }
            QQC.Label {
                Layout.fillWidth: true
                visible: !(dialog.info?.enabled ?? false)
                text: qsTr("Accessibility is off for this profile.")
                wrapMode: Text.Wrap
            }
            Repeater {
                model: dialog.info?.enabled ? dialog.info.status : []
                delegate: QQC.Label {
                    required property int index
                    required property string modelData
                    objectName: "navigationInfoLine-" + index
                    Layout.fillWidth: true
                    text: modelData
                    wrapMode: Text.Wrap
                }
            }
            QQC.Switch {
                objectName: "automaticNavigationAnnouncements"
                visible: (dialog.info?.enabled ?? false) && dialog.info.hasTarget
                text: qsTr("Announce direction automatically")
                checked: dialog.info?.automatic ?? false
                onToggled: dialog.info.automatic = checked
            }
            QQC.Button {
                objectName: "announceNavigationHint"
                visible: dialog.info?.enabled ?? false
                text: qsTr("Announce navigation hint")
                Accessible.name: text
                onClicked: dialog.info.requestNavigationHint()
            }
            QQC.Label {
                objectName: "latestNavigationAnnouncement"
                Layout.fillWidth: true
                visible: text.length > 0
                text: dialog.latestAnnouncement
                wrapMode: Text.Wrap
            }
            QQC.Button {
                id: settingsButton
                objectName: "navigationAccessibilitySettings"
                text: qsTr("Accessibility settings")
                icon.name: "configure"
                onClicked: dialog.configuring = true
            }
        }

        ColumnLayout {
            visible: dialog.configuring

            QQC.Label { text: qsTr("Accessibility mode") }
            QQC.ComboBox {
                id: modeControl
                objectName: "navigationAccessibilityMode"
                Accessible.name: qsTr("Accessibility mode")
                Layout.fillWidth: true
                model: [qsTr("Follow system"), qsTr("On"), qsTr("Off")]
                currentIndex: dialog.info?.mode ?? NavigationInfo.System
                onActivated: dialog.info.mode = currentIndex
            }
            QQC.Switch {
                objectName: "navigationClockDirections"
                text: qsTr("Use clock directions")
                checked: dialog.info?.clockDirections ?? false
                onToggled: dialog.info.clockDirections = checked
            }
            QQC.Switch {
                text: qsTr("Announce only when direction changes")
                checked: dialog.info?.smartAnnouncements ?? true
                onToggled: dialog.info.smartAnnouncements = checked
            }
            QQC.Switch {
                objectName: "navigationDirectionAudio"
                text: qsTr("Play a sound when turning away from the destination")
                checked: dialog.info?.directionAudio ?? false
                onToggled: dialog.info.directionAudio = checked
            }
            QQC.Switch {
                objectName: "navigationDirectionHaptics"
                text: qsTr("Vibrate when turning away from the destination")
                checked: dialog.info?.directionHaptics ?? false
                onToggled: dialog.info.directionHaptics = checked
            }
            QQC.Label { text: qsTr("Announcement interval") }
            QQC.ComboBox {
                objectName: "navigationAnnouncementInterval"
                Accessible.name: qsTr("Announcement interval")
                Layout.fillWidth: true
                model: [qsTr("5 seconds"), qsTr("10 seconds"), qsTr("15 seconds"),
                        qsTr("20 seconds"), qsTr("30 seconds"), qsTr("45 seconds"),
                        qsTr("1 minute"), qsTr("1 minute 30 seconds"),
                        qsTr("2 minutes"), qsTr("3 minutes"), qsTr("5 minutes")]
                readonly property var intervals: [5, 10, 15, 20, 30, 45, 60, 90, 120, 180, 300]
                currentIndex: intervals.indexOf(dialog.info?.announcementSeconds ?? 10)
                onActivated: index => dialog.info.announcementSeconds = intervals[index]
            }
            QQC.Button {
                objectName: "backToNavigationInformation"
                text: qsTr("Navigation information")
                icon.name: "go-previous"
                onClicked: dialog.configuring = false
            }
        }
    }
}
