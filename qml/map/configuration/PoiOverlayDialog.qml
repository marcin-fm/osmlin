pragma ComponentBehavior: Bound
pragma Translator: "ConfigureMapPage"

import QtQuick
import QtQuick.Controls as QQC
import org.kde.kirigami as Kirigami

QQC.Dialog {
        id: overlayDialog
        required property bool compactLayout
        required property real pageWidth
        required property real pageHeight
        required property color contrastText
        required property color contrastBackground
        required property string listName
        required property string choicePrefix
        required property var choices
        required property var selection
        signal choiceToggled(string key, bool checked)

        modal: true
        anchors.centerIn: QQC.Overlay.overlay
        width: overlayDialog.compactLayout ? Math.round(overlayDialog.pageWidth * 0.85)
            : Math.min(overlayDialog.pageWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 24)
        height: Math.min(implicitHeight, overlayDialog.pageHeight - 2 * Kirigami.Units.largeSpacing)
        padding: overlayDialog.compactLayout ? 0 : Kirigami.Units.smallSpacing

        background: Rectangle {
            radius: 4
            color: Kirigami.Theme.backgroundColor
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.18)
        }

        header: QQC.Label {
            text: overlayDialog.title
            leftPadding: overlayDialog.compactLayout ? 24 : Kirigami.Units.largeSpacing
            rightPadding: leftPadding
            topPadding: overlayDialog.compactLayout ? 20 : Kirigami.Units.largeSpacing
            bottomPadding: overlayDialog.compactLayout ? 10 : Kirigami.Units.smallSpacing
            font.pixelSize: overlayDialog.compactLayout ? Math.round(Kirigami.Units.gridUnit * 1.12)
                                                : Kirigami.Units.gridUnit
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
            Accessible.role: Accessible.Heading
        }

        footer: QQC.DialogButtonBox {
            alignment: Qt.AlignRight
            background: Rectangle {
                color: "transparent"
                Rectangle {
                    width: parent.width
                    height: 1
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.18)
                }
            }
            QQC.Button {
                objectName: overlayDialog.objectName + "Close"
                text: overlayDialog.compactLayout ? qsTr("Dismiss") : qsTr("Close")
                flat: overlayDialog.compactLayout
                onClicked: overlayDialog.close()
            }
        }

        contentItem: ListView {
            objectName: overlayDialog.listName
            implicitHeight: contentHeight
            clip: true
            model: overlayDialog.choices
            QQC.ScrollBar.vertical: QQC.ScrollBar {}
            delegate: QQC.CheckDelegate {
                Rectangle {
                    parent: choice.indicator
                    anchors.fill: parent
                    radius: 4
                    color: "transparent"
                    border.width: 1
                    border.color: Qt.rgba(overlayDialog.contrastText.r, overlayDialog.contrastText.g,
                                          overlayDialog.contrastText.b, 0.65)
                    visible: choice.enabled && !choice.checked && overlayDialog.contrastBackground.hslLightness < 0.5
                    Accessible.ignored: true
                }
                id: choice
                required property var modelData
                width: ListView.view.width
                height: overlayDialog.compactLayout ? Math.max(46, implicitHeight) : implicitHeight
                leftPadding: overlayDialog.compactLayout ? 24 : rightPadding
                rightPadding: overlayDialog.compactLayout ? 18 : Kirigami.Units.smallSpacing
                spacing: 12
                font.pixelSize: overlayDialog.compactLayout ? 16 : Kirigami.Units.gridUnit * 0.8
                objectName: overlayDialog.choicePrefix + modelData.key
                text: modelData.title
                icon.source: overlayDialog.compactLayout ? modelData.overlayIcon : ""
                icon.width: 24
                icon.height: 24
                icon.color: "transparent"
                checked: overlayDialog.selection.includes(modelData.key)
                onToggled: overlayDialog.choiceToggled(modelData.key, checked)
            }
        }
    }
