pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: organizeDialog
    objectName: "organizeTrackFolderDialog"
    required property SmartTrackFolders smartFolders
    required property string smartFolder
    required property var organization
    required property var organizationOptions
    required property real pageWidth
    readonly property var option: organizationOptions[Math.max(0, organizeType.currentIndex)]

    signal organizationSaved()

    title: qsTranslate("TracksPage", "Organize by")
    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(pageWidth - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 24)
    height: Math.min(implicitHeight, Math.max(0, QQC.Overlay.overlay.height - 2 * Kirigami.Units.largeSpacing))
    modal: true

    function setStep(useSaved: bool) {
        const value = useSaved ? organization.stepSize * option.scale : option.size
        groupStep.text = option.scale && Number.isFinite(value)
            ? value.toLocaleString(Qt.locale(), "g", 12)
            : ""
    }

    function start() {
        const index = organizationOptions.findIndex(item => item.type === organization.type)
        organizeType.currentIndex = Math.max(0, index)
        setStep(index > 0)
        open()
    }

    contentItem: QQC.ScrollView {
      clip: true
      contentWidth: availableWidth
      ColumnLayout {
        width: parent.width
        QQC.ComboBox {
            id: organizeType
            objectName: "trackOrganizationType"
            Layout.fillWidth: true
            Accessible.name: qsTranslate("TracksPage", "Group tracks by")
            model: organizeDialog.organizationOptions
            textRole: "label"
            onActivated: organizeDialog.setStep(false)
        }
        QQC.TextField {
            id: groupStep
            objectName: "trackOrganizationStep"
            Layout.fillWidth: true
            visible: organizeDialog.option.scale > 0
            placeholderText: qsTranslate("TracksPage", "Group size (%1)").arg(organizeDialog.option.unit ?? "")
            Accessible.name: placeholderText
            inputMethodHints: Qt.ImhFormattedNumbersOnly
        }
        Kirigami.InlineMessage {
            objectName: "trackOrganizationError"
            Layout.fillWidth: true
            type: Kirigami.MessageType.Error
            visible: text.length > 0
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
            text: organizeDialog.smartFolders?.error ?? ""
        }
      }
    }
    footer: QQC.DialogButtonBox {
        QQC.Button {
            objectName: "cancelTrackOrganization"
            text: qsTranslate("TracksPage", "Cancel")
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
        }
        QQC.Button {
            objectName: "saveTrackOrganization"
            text: qsTranslate("TracksPage", "Apply")
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ActionRole
            onClicked: {
                let step = 0
                if (organizeDialog.option.scale) {
                    try {
                        step = Number.fromLocaleString(Qt.locale(), groupStep.text)
                            / organizeDialog.option.scale
                    } catch (exception) {
                        step = 0
                    }
                }
                if (organizeDialog.smartFolders.setOrganization(
                            organizeDialog.smartFolder, organizeDialog.option.type, step)) {
                    organizeDialog.close()
                    organizeDialog.organizationSaved()
                }
            }
        }
    }
}
