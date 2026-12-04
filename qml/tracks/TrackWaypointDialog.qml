pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "trackWaypointDialog"

    required property Tracks tracks
    property TrackRecorder recorder
    readonly property bool recordingAvailable: recorder !== null && recorder.state !== TrackRecorder.Idle
    property point location
    property string fileName
    property var original: ({})
    property bool confirmingDelete: false
    property string error
    property bool predefinedAutomatic: false
    property string appearanceColor: ""
    property string appearanceIcon: ""
    property string appearanceShape: ""
    readonly property bool editingRecording: original.id !== undefined
    readonly property bool editing: editingRecording || original.index !== undefined

    signal saved(string fileName)

    title: confirmingDelete ? qsTr("Delete waypoint?")
        : editing ? qsTr("Edit waypoint") : qsTr("Add waypoint")
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.gridUnit * 2, Kirigami.Units.gridUnit * 25)

    function showFor(coordinates: point, name: string, description: string, fileName: string, waypoint: var) {
        predefinedAutomatic = false
        dialog.location = coordinates
        dialog.fileName = fileName
        dialog.original = waypoint
        dialog.confirmingDelete = false
        dialog.error = ""
        trackPicker.currentIndex = Math.max(0, tracks.rowForFile(fileName))
        currentRecording.checked = recordingAvailable && (fileName === "@current-recording" || (tracks?.count ?? 0) === 0)
        waypointName.text = name
        category.text = waypoint.category ?? ""
        details.text = description
        address.text = waypoint.address ?? ""
        appearanceColor = waypoint.color ?? ""
        appearanceIcon = waypoint.icon ?? ""
        appearanceShape = waypoint.background ?? ""
        colorField.text = appearanceColor
        iconField.text = appearanceIcon
        shapePicker.model = shapePicker.standardShapes
        if (shapePicker.indexOfValue(appearanceShape) < 0)
            shapePicker.model = shapePicker.standardShapes.concat([{label: appearanceShape, value: appearanceShape}])
        shapePicker.currentIndex = shapePicker.indexOfValue(appearanceShape)
        dialog.open()
    }

    function showForPredefined(coordinates: point, name: string, description: string, waypoint: var) {
        showFor(coordinates, name, description, "", waypoint)
        predefinedAutomatic = true
    }

    function commit() {
        const file = editing ? fileName : trackPicker.currentValue
        const recording = editingRecording || (!editing && currentRecording.checked)
        const name = waypointName.text.trim()
        const description = details.text
        const appearance = { color: colorField.text.trim(), icon: iconField.text.trim(),
                             background: shapePicker.currentValue }
        appearance.address = address.text.trim()
        let changed
        if (recording && !recorder)
            changed = false
        else if (recording && confirmingDelete)
            changed = recorder.removeWaypoint(original.id)
        else if (recording && editing)
            changed = recorder.updateWaypoint(original.id, name, category.text, description, appearance)
        else if (recording)
            changed = recorder.addWaypoint(location, name, category.text, description, appearance)
        else if (confirmingDelete)
            changed = tracks.removeWaypoint(file, original)
        else if (editing)
            changed = tracks.updateWaypoint(file, original, name, category.text, description, appearance)
        else
            changed = tracks.addWaypoint(file, location, name, category.text, description, appearance)
        if (changed) {
            saved(recording ? "" : file)
            close()
        } else {
            error = (recording ? recorder?.error : tracks.error) || qsTr("Could not save the GPX waypoint.")
        }
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        QQC.CheckBox {
            id: currentRecording
            objectName: "saveWaypointToCurrentRecording"
            Layout.fillWidth: true
            visible: !dialog.editing && dialog.recordingAvailable
            enabled: (dialog.tracks?.count ?? 0) > 0
            text: qsTr("Current track recording")
        }

        QQC.Label {
            Layout.fillWidth: true
            visible: !dialog.editing && !currentRecording.checked
            text: qsTr("GPX track")
        }

        QQC.ComboBox {
            id: trackPicker
            objectName: "waypointTrackPicker"
            Layout.fillWidth: true
            visible: !dialog.editing && !currentRecording.checked
            model: dialog.tracks
            textRole: "fileName"
            valueRole: "fileName"
            Accessible.name: qsTr("GPX track")
        }

        QQC.TextField {
            id: waypointName
            objectName: "trackWaypointName"
            Layout.fillWidth: true
            visible: !dialog.confirmingDelete && !dialog.predefinedAutomatic
            placeholderText: qsTr("Name")
            Accessible.name: placeholderText
        }

        QQC.TextField {
            id: category
            objectName: "trackWaypointCategory"
            Layout.fillWidth: true
            visible: !dialog.confirmingDelete && !dialog.predefinedAutomatic
            placeholderText: qsTr("Group")
            Accessible.name: placeholderText
        }

        QQC.TextField {
            id: details
            objectName: "trackWaypointDescription"
            Layout.fillWidth: true
            visible: !dialog.confirmingDelete && !dialog.predefinedAutomatic
            placeholderText: qsTr("Description")
            Accessible.name: placeholderText
        }

        QQC.TextField {
            id: address
            objectName: "trackWaypointAddress"
            Layout.fillWidth: true
            visible: !dialog.confirmingDelete && !dialog.predefinedAutomatic
            placeholderText: qsTr("Address")
            Accessible.name: placeholderText
        }

        QQC.TextField {
            id: colorField
            objectName: "trackWaypointColor"
            Layout.fillWidth: true
            visible: !dialog.confirmingDelete && !dialog.predefinedAutomatic
            placeholderText: qsTr("Color (e.g. #d00d0d)")
            Accessible.name: placeholderText
        }

        QQC.TextField {
            id: iconField
            objectName: "trackWaypointIcon"
            Layout.fillWidth: true
            visible: !dialog.confirmingDelete && !dialog.predefinedAutomatic
            placeholderText: qsTr("Icon name (default: special_star)")
            Accessible.name: placeholderText
        }

        QQC.ComboBox {
            id: shapePicker
            objectName: "trackWaypointShape"
            Layout.fillWidth: true
            visible: !dialog.confirmingDelete && !dialog.predefinedAutomatic
            textRole: "label"
            valueRole: "value"
            Accessible.name: qsTr("Shape")
            readonly property var standardShapes: [{label: qsTr("Default shape"), value: ""},
                    {label: qsTr("Circle"), value: "circle"},
                    {label: qsTr("Square"), value: "square"},
                    {label: qsTr("Octagon"), value: "octagon"},
                    {label: qsTr("Comment"), value: "comment"}]
            model: standardShapes
        }

        QQC.Label {
            Layout.fillWidth: true
            visible: dialog.confirmingDelete
            text: qsTr("Remove %1 from this track?").arg(dialog.original.name || qsTr("this waypoint"))
            wrapMode: Text.Wrap
        }

        Kirigami.InlineMessage {
            objectName: "trackWaypointError"
            Layout.fillWidth: true
            visible: dialog.error.length > 0
            text: dialog.error
            type: Kirigami.MessageType.Error
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
    }

    footer: QQC.DialogButtonBox {
        QQC.Button {
            objectName: "deleteTrackWaypoint"
            visible: dialog.editing && !dialog.confirmingDelete
            text: qsTr("Delete…")
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.DestructiveRole
            onClicked: {
                dialog.confirmingDelete = true
                dialog.error = ""
            }
        }
        QQC.Button {
            text: qsTr("Cancel")
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
            onClicked: {
                if (dialog.confirmingDelete) {
                    dialog.confirmingDelete = false
                    dialog.error = ""
                } else {
                    dialog.close()
                }
            }
        }
        QQC.Button {
            objectName: "saveTrackWaypoint"
            enabled: dialog.editing || (currentRecording.checked && dialog.recordingAvailable)
                || (!currentRecording.checked && trackPicker.currentIndex >= 0)
            text: dialog.confirmingDelete ? qsTr("Delete") : qsTr("Save")
            QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ApplyRole
            onClicked: dialog.commit()
        }
    }
}
