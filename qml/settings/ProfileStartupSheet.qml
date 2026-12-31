pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Popup {
    id: sheet
    required property ApplicationProfiles profiles
    required property var availableProfileOptions
    required property color selectionColor

    parent: QQC.Overlay.overlay
    y: parent.height - height
    width: parent.width
    height: Math.min(implicitHeight, parent.height)
    modal: true
    focus: true
    padding: 0
    closePolicy: QQC.Popup.CloseOnEscape | QQC.Popup.CloseOnPressOutside
    background: Rectangle { color: Kirigami.Theme.backgroundColor }

    component StartupChoice: QQC.RadioDelegate {
        id: startupChoice
        Layout.fillWidth: true
        implicitHeight: Math.max(48, implicitContentHeight + topPadding + bottomPadding)
        contentItem: QQC.Label {
            text: startupChoice.text
            wrapMode: Text.Wrap
            verticalAlignment: Text.AlignVCenter
            color: startupChoice.palette.text
            leftPadding: startupChoice.mirrored ? startupChoice.indicator.width + startupChoice.spacing : 0
            rightPadding: startupChoice.mirrored ? 0 : startupChoice.indicator.width + startupChoice.spacing
        }
        indicator: Rectangle {
            x: startupChoice.mirrored ? startupChoice.leftPadding : startupChoice.width - width - startupChoice.rightPadding
            y: (startupChoice.height - height) / 2
            implicitWidth: 20
            implicitHeight: 20
            radius: width / 2
            color: "transparent"
            border.width: 2
            border.color: startupChoice.checked ? (sheet.selectionColor)
                                                : Qt.alpha(Kirigami.Theme.textColor, 0.55)
            Accessible.ignored: true
            Rectangle {
                anchors.centerIn: parent
                width: 10
                height: width
                radius: width / 2
                color: sheet.selectionColor
                visible: startupChoice.checked
            }
        }
    }
    objectName: "profileStartupSheet"
    contentItem: ColumnLayout {
        spacing: 0
        QQC.Label {
            objectName: "profileStartupScope"
            text: qsTr("Default profile — All profiles")
            font.bold: true
            wrapMode: Text.Wrap
            Layout.fillWidth: true
            Layout.margins: 16
        }
        QQC.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            ColumnLayout {
                width: parent.width
                spacing: 0
                QQC.Label {
                    text: qsTranslate("ProfilesPage", "Select the profile that will be used on application start.")
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                    Layout.leftMargin: 16
                    Layout.rightMargin: 16
                    Layout.bottomMargin: 8
                }
                StartupChoice {
                    objectName: "profileStartupLastUsed"
                    text: qsTranslate("ProfilesPage", "Last used")
                    checked: !!sheet.profiles && sheet.profiles.rememberLast
                    Layout.fillWidth: true
                    onClicked: {
                        sheet.profiles.rememberLast = true
                        sheet.close()
                    }
                }
                Repeater {
                    model: sheet.availableProfileOptions
                    StartupChoice {
                        required property var modelData
                        objectName: "profileStartupChoice-" + modelData.id
                        text: modelData.label
                        checked: !sheet.profiles.rememberLast && sheet.profiles.startup === modelData.id
                        Layout.fillWidth: true
                        onClicked: {
                            sheet.profiles.startup = modelData.id
                            sheet.profiles.rememberLast = false
                            sheet.close()
                        }
                    }
                }
            }
        }
    }
}
