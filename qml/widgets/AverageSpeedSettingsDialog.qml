import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    required property var profiles
    property AverageSpeed averageSpeed
    property string editingProfile: ""
    property string editingProfileName: ""
    property string editingToken: ""
    property int editGeneration: 0
    property bool allowReset: false
    property bool editValid: false
    signal optionsApplied(string profile, int generation)

    objectName: "averageSpeedSettingsDialog"
    title: qsTranslate("WidgetsPage", "Average speed")
    anchors.centerIn: QQC.Overlay.overlay
    width: Math.min(Math.max(0, (QQC.Overlay.overlay?.width ?? 390)
                             - Math.max(0, leftMargin) - Math.max(0, rightMargin)),
                    Kirigami.Units.gridUnit * 23)
    modal: true
    standardButtons: QQC.Dialog.Ok | QQC.Dialog.Cancel

    function openFor(widget) {
        editingProfile = profiles.active
        editingToken = profiles.activeToken()
        editingProfileName = profiles.profiles.find(profile => profile.id === editingProfile)?.label ?? ""
        ++editGeneration
        editValid = true
        averageSlider.value = widget.interval < 60 ? widget.interval / 15 - 1 : widget.interval / 60 + 2
        takeStops.checked = !widget.skipStops
        open()
    }

    onAccepted: {
        if (!editValid || editingProfile !== profiles.active || editingToken !== profiles.activeToken())
            return
        const profile = editingProfile
        const generation = editGeneration
        editValid = false
        if (profiles.setAverageSpeedOptions(averageSlider.seconds, !takeStops.checked)
                && profiles.active === profile && editGeneration === generation
                && editingToken === profiles.activeToken())
            optionsApplied(profile, generation)
    }
    onRejected: editValid = false
    Connections {
        target: dialog.profiles
        function onActiveChanged() {
            ++dialog.editGeneration
            if (dialog.visible && dialog.editingToken !== dialog.profiles.activeToken())
                dialog.reject()
        }
    }
    contentItem: ColumnLayout {
        QQC.Label {
            objectName: "averageSpeedEditingProfile"
            Layout.fillWidth: true
            text: qsTr("Profile: %1").arg(dialog.editingProfileName)
            wrapMode: Text.Wrap
            Accessible.name: text
        }
        QQC.Label {
            id: averageIntervalLabel
            text: qsTranslate("WidgetsPage", "Time interval: %1").arg(averageSlider.seconds < 60
                ? qsTranslate("WidgetsPage", "%1 seconds").arg(averageSlider.seconds)
                : qsTranslate("WidgetsPage", "%1 minutes").arg(averageSlider.seconds / 60))
        }
        QQC.Slider {
            id: averageSlider
            objectName: "averageSpeedInterval"
            Accessible.name: averageIntervalLabel.text
            Layout.fillWidth: true
            from: 0
            to: 62
            stepSize: 1
            snapMode: QQC.Slider.SnapAlways
            readonly property int seconds: value < 3 ? (value + 1) * 15 : (value - 2) * 60
        }
        QQC.CheckBox {
            id: takeStops
            objectName: "averageSpeedTakeStops"
            text: qsTr("Take stops into account")
        }
        QQC.Button {
            objectName: "resetAverageSpeed"
            visible: dialog.allowReset
            text: qsTranslate("WidgetsPage", "Reset average speed")
            onClicked: {
                if (dialog.editValid && dialog.visible && dialog.editingProfile === dialog.profiles.active
                        && dialog.editingToken === dialog.profiles.activeToken())
                    dialog.averageSpeed?.reset()
            }
        }
    }
}
