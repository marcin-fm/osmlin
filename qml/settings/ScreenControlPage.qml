pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "screenControlPage"
    title: qsTr("Screen control")
    required property ApplicationProfiles profiles
    required property var durations
    signal closeRequested

    actions: Kirigami.Action {
        text: qsTr("Back")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }

    component PreferenceText: ColumnLayout {
        id: labels
        required property string title
        required property string subtitle
        spacing: 0

        QQC.Label {
            text: labels.title
            Layout.fillWidth: true
            wrapMode: Text.Wrap
        }
        QQC.Label {
            text: labels.subtitle
            color: Qt.alpha(Kirigami.Theme.textColor, 0.75)
            Layout.fillWidth: true
            wrapMode: Text.Wrap
        }
    }

    component PreferenceSwitch: ContrastSwitchDelegate {
        id: row
        Layout.fillWidth: true
        Layout.minimumHeight: 64
        Accessible.description: checked ? qsTr("Enabled") : qsTr("Disabled")
        contentItem: Item {
            readonly property real switchSpace: row.indicator.width + row.spacing
            implicitWidth: switchText.implicitWidth + switchSpace
            implicitHeight: switchText.implicitHeight

            PreferenceText {
                id: switchText
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: row.mirrored ? parent.switchSpace : 0
                anchors.rightMargin: row.mirrored ? 0 : parent.switchSpace
                title: row.text
                subtitle: row.Accessible.description
            }
        }
    }

    ColumnLayout {
        spacing: 0

        Kirigami.Heading {
            text: qsTr("Screen timeout")
            level: 4
            Layout.margins: Kirigami.Units.largeSpacing
        }
        PreferenceSwitch {
            objectName: "screenControlSystemTimeout"
            text: qsTr("Use system screen timeout")
            checked: page.profiles.systemScreenTimeout
            onToggled: page.profiles.systemScreenTimeout = checked
        }
        QQC.ItemDelegate {
            id: timeoutRow
            objectName: "screenControlWakeTime"
            enabled: !page.profiles.systemScreenTimeout
            Layout.fillWidth: true
            Layout.minimumHeight: 64
            text: qsTr("Wake time")
            Accessible.description: page.durations.find(
                option => option.seconds === page.profiles.screenWakeSeconds)?.name ?? ""
            contentItem: PreferenceText {
                title: timeoutRow.text
                subtitle: timeoutRow.Accessible.description
                opacity: timeoutRow.enabled ? 1 : 0.55
            }
            onClicked: durationSheet.open()
        }
        Kirigami.Separator {
            Layout.fillWidth: true
        }
        Kirigami.Heading {
            text: qsTr("Navigation instructions")
            level: 4
            Layout.margins: Kirigami.Units.largeSpacing
        }
        QQC.Label {
            text: qsTranslate("ProfilesPage",
                              "Display inhibition depends on the desktop. It cannot wake or unlock a sleeping screen.")
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.largeSpacing
            wrapMode: Text.Wrap
        }
        PreferenceSwitch {
            objectName: "screenControlNavigationInstructions"
            text: qsTranslate("ProfilesPage", "Keep screen on for navigation instructions")
            checked: page.profiles.screenWakeInstructions
            onToggled: page.profiles.screenWakeInstructions = checked
        }
    }

    QQC.Popup {
        id: durationSheet
        objectName: "screenControlWakeTimeSheet"
        parent: QQC.Overlay.overlay
        y: parent.height - height
        width: parent.width
        height: Math.min(implicitHeight, parent.height)
        modal: true
        focus: true
        closePolicy: QQC.Popup.CloseOnEscape | QQC.Popup.CloseOnPressOutside
        property bool keepOn: true
        onAboutToShow: {
            const index = page.durations.findIndex(option => option.seconds === page.profiles.screenWakeSeconds)
            keepOn = index <= 0
            durationSlider.value = Math.max(1, index)
        }

        contentItem: ColumnLayout {
            QQC.Label {
                text: timeoutRow.text
                font.bold: true
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
            }
            QQC.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: durationChoices.implicitHeight
                contentWidth: availableWidth
                clip: true

                ColumnLayout {
                    id: durationChoices
                    width: parent.width
                    spacing: 0

                    QQC.Label {
                        text: qsTr("Choose how long the screen stays on after interacting with the app.")
                        Layout.fillWidth: true
                        Layout.margins: Kirigami.Units.smallSpacing
                        wrapMode: Text.Wrap
                    }
                    PreferenceSwitch {
                        objectName: "screenControlKeepOn"
                        text: page.durations[0].name
                        checked: durationSheet.keepOn
                        onToggled: durationSheet.keepOn = checked
                    }
                    RowLayout {
                        visible: !durationSheet.keepOn
                        Layout.fillWidth: true
                        Layout.margins: Kirigami.Units.smallSpacing
                        QQC.Label {
                            text: timeoutRow.text
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                        }
                        QQC.Label {
                            text: page.durations[Math.round(durationSlider.value)]?.name ?? ""
                            wrapMode: Text.Wrap
                        }
                    }
                    QQC.Slider {
                        id: durationSlider
                        objectName: "screenControlDurationSlider"
                        visible: !durationSheet.keepOn
                        Layout.fillWidth: true
                        from: 1
                        to: page.durations.length - 1
                        stepSize: 1
                        snapMode: QQC.Slider.SnapAlways
                        Accessible.name: timeoutRow.text
                        Accessible.description: page.durations[Math.round(value)]?.name ?? ""
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true

                QQC.Button {
                    objectName: "cancelScreenControlWakeTime"
                    text: qsTr("Cancel")
                    Layout.fillWidth: true
                    onClicked: durationSheet.close()
                }
                QQC.Button {
                    objectName: "applyScreenControlWakeTime"
                    text: qsTr("Apply")
                    highlighted: true
                    Layout.fillWidth: true
                    onClicked: {
                        page.profiles.screenWakeSeconds = durationSheet.keepOn ? 0
                            : page.durations[Math.round(durationSlider.value)].seconds
                        durationSheet.close()
                    }
                }
            }
        }
    }
}
