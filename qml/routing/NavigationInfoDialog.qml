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
    property bool compactLayout: false
    property bool configuring: false
    property string latestAnnouncement: ""
    readonly property bool accessibilityEnabled: info?.enabled ?? false

    margins: compactLayout ? 0 : Kirigami.Units.largeSpacing
    width: compactLayout ? parent.width
        : Math.min(parent.width - 2 * margins, Kirigami.Units.gridUnit * 26)
    height: Math.min(implicitHeight, parent.height - 2 * margins)
    x: (parent.width - width) / 2
    y: compactLayout ? parent.height - height : (parent.height - height) / 2
    title: configuring ? qsTr("Accessibility settings") : qsTr("Navigation information")
    modal: true
    standardButtons: QQC.Dialog.Close
    onClosed: {
        directionDialog.close()
        configuring = false
        latestAnnouncement = ""
        view.contentY = 0
    }
    onOpened: settingsButton.forceActiveFocus(Qt.PopupFocusReason)

    function updateCompass() {
        info?.listenToCompass(visible && !configuring && info.enabled)
    }

    onVisibleChanged: updateCompass()
    onConfiguringChanged: {
        updateCompass()
        view.contentY = 0
        if (opened) {
            if (configuring)
                modeControl.forceActiveFocus(Qt.OtherFocusReason)
            else
                settingsButton.forceActiveFocus(Qt.OtherFocusReason)
        }
    }
    Connections {
        target: dialog.info
        function onEnabledChanged() {
            dialog.updateCompass()
            if (!dialog.accessibilityEnabled && directionDialog.visible)
                directionDialog.reject()
        }
        function onAnnounce(message) {
            if (dialog.visible)
                dialog.latestAnnouncement = message
        }
    }

    component PreferenceSwitch: ContrastSwitchDelegate {
        id: row
        Layout.fillWidth: true
        spacing: Kirigami.Units.largeSpacing
        implicitHeight: Math.max(Kirigami.Units.gridUnit * 3,
            contentItem.implicitHeight + topPadding + bottomPadding)
        contentItem: QQC.Label {
            text: row.text
            font: row.font
            wrapMode: Text.Wrap
            leftPadding: row.mirrored ? row.indicator.width + row.spacing : 0
            rightPadding: !row.mirrored ? row.indicator.width + row.spacing : 0
            verticalAlignment: Text.AlignVCenter
        }
    }

    component DialogView: Flickable {
        clip: true
        flickableDirection: Flickable.VerticalFlick
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: width
        contentHeight: implicitHeight
        QQC.ScrollBar.vertical: QQC.ScrollBar {}
    }

    component DirectionChoice: QQC.RadioButton {
        id: choice
        Layout.fillWidth: true
        implicitHeight: Math.max(Kirigami.Units.gridUnit * 2.5,
            contentItem.implicitHeight + topPadding + bottomPadding)
        Rectangle {
            parent: choice.indicator
            anchors.fill: parent
            radius: width / 2
            color: "transparent"
            border.color: Qt.alpha(choice.Kirigami.Theme.textColor, 0.65)
            visible: !choice.checked && choice.Kirigami.Theme.backgroundColor.hslLightness < 0.5
            Accessible.ignored: true
        }
    }

    contentItem: DialogView {
        id: view
        implicitHeight: dialog.configuring ? preferences.implicitHeight : information.implicitHeight

        ColumnLayout {
            id: information
            width: view.width
            visible: !dialog.configuring
            spacing: Kirigami.Units.smallSpacing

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
            PreferenceSwitch {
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
            id: preferences
            width: view.width
            visible: dialog.configuring
            spacing: Kirigami.Units.smallSpacing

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
            Kirigami.Heading {
                level: 4
                text: qsTr("Announce")
                Layout.topMargin: Kirigami.Units.largeSpacing
            }
            PreferenceSwitch {
                objectName: "navigationSmartAnnouncements"
                enabled: dialog.accessibilityEnabled
                text: qsTr("Announce only when direction changes")
                checked: dialog.info?.smartAnnouncements ?? true
                onToggled: dialog.info.smartAnnouncements = checked
            }
            QQC.Label { text: qsTr("Announcement interval") }
            QQC.ComboBox {
                objectName: "navigationAnnouncementInterval"
                Accessible.name: qsTr("Announcement interval")
                Layout.fillWidth: true
                enabled: dialog.accessibilityEnabled
                model: [qsTr("5 seconds"), qsTr("10 seconds"), qsTr("15 seconds"),
                        qsTr("20 seconds"), qsTr("30 seconds"), qsTr("45 seconds"),
                        qsTr("1 minute"), qsTr("1 minute 30 seconds"),
                        qsTr("2 minutes"), qsTr("3 minutes"), qsTr("5 minutes")]
                readonly property var intervals: [5, 10, 15, 20, 30, 45, 60, 90, 120, 180, 300]
                currentIndex: intervals.indexOf(dialog.info?.announcementSeconds ?? 10)
                onActivated: index => dialog.info.announcementSeconds = intervals[index]
            }
            QQC.ItemDelegate {
                id: directionStyle
                objectName: "navigationDirectionStyle"
                Layout.fillWidth: true
                enabled: dialog.accessibilityEnabled
                text: qsTr("Direction style")
                readonly property string currentStyle: dialog.info?.clockDirections
                    ? qsTr("Clockwise (12 sectors)") : qsTr("Sidewise (8 sectors)")
                Accessible.name: text + ", " + currentStyle
                contentItem: ColumnLayout {
                    QQC.Label { text: directionStyle.text }
                    QQC.Label {
                        text: directionStyle.currentStyle
                        color: Kirigami.Theme.disabledTextColor
                    }
                }
                onClicked: directionDialog.open()
            }
            PreferenceSwitch {
                objectName: "navigationDirectionAudio"
                enabled: dialog.accessibilityEnabled
                text: qsTr("Play a sound when turning away from the destination")
                checked: dialog.info?.directionAudio ?? false
                onToggled: dialog.info.directionAudio = checked
            }
            PreferenceSwitch {
                objectName: "navigationDirectionHaptics"
                enabled: dialog.accessibilityEnabled
                text: qsTr("Vibrate when turning away from the destination")
                checked: dialog.info?.directionHaptics ?? false
                onToggled: dialog.info.directionHaptics = checked
            }
            QQC.Button {
                objectName: "backToNavigationInformation"
                text: qsTr("Navigation information")
                icon.name: "go-previous"
                onClicked: dialog.configuring = false
            }
        }
    }

    QQC.Dialog {
        id: directionDialog
        objectName: "navigationDirectionDialog"
        parent: QQC.Overlay.overlay
        margins: dialog.margins
        modal: true
        width: dialog.width
        height: Math.min(implicitHeight, parent.height - 2 * margins)
        x: dialog.x
        y: dialog.compactLayout ? parent.height - height : (parent.height - height) / 2
        title: qsTr("Direction style")
        footer: QQC.Control {
            padding: Kirigami.Units.largeSpacing
            contentItem: RowLayout {
                spacing: Kirigami.Units.largeSpacing
                QQC.Button {
                    objectName: "cancelNavigationDirections"
                    Layout.fillWidth: true
                    text: qsTr("Cancel")
                    onClicked: directionDialog.reject()
                }
                QQC.Button {
                    objectName: "applyNavigationDirections"
                    Layout.fillWidth: true
                    text: qsTr("Apply")
                    highlighted: true
                    onClicked: directionDialog.accept()
                }
            }
        }
        onAboutToShow: {
            directionView.contentY = 0
            if (dialog.info?.clockDirections)
                clockDirections.checked = true
            else
                sidewiseDirections.checked = true
        }
        onAccepted: dialog.info.clockDirections = clockDirections.checked

        contentItem: DialogView {
            id: directionView
            implicitHeight: directionOptions.implicitHeight

            ColumnLayout {
                id: directionOptions
                width: directionView.width

                QQC.Label {
                    Layout.fillWidth: true
                    text: qsTr("Choose style to express relative directions while moving")
                    wrapMode: Text.Wrap
                }
                QQC.ButtonGroup { id: directions }
                DirectionChoice {
                    id: sidewiseDirections
                    objectName: "navigationSidewiseDirections"
                    text: qsTr("Sidewise (8 sectors)")
                    QQC.ButtonGroup.group: directions
                }
                DirectionChoice {
                    id: clockDirections
                    objectName: "navigationClockDirections"
                    text: qsTr("Clockwise (12 sectors)")
                    QQC.ButtonGroup.group: directions
                }
            }
        }
    }
}
