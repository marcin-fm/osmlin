pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import QtQuick.Shapes
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "trackWaypointDialog"

    required property Tracks tracks
    property TrackRecorder recorder
    property var quickRecorder: recorder
    property bool compactLayout: false
    readonly property bool recordingAvailable: recorder !== null && recorder.state !== TrackRecorder.Idle
    property point location
    property string fileName
    property var original: ({})
    property bool confirmingDelete: false
    property string error
    property bool predefinedAutomatic: false
    property bool addressExpanded: false
    property bool descriptionExpanded: false
    readonly property bool editingRecording: original.id !== undefined
    readonly property bool editing: editingRecording || original.index !== undefined
    readonly property bool editingFields: !confirmingDelete && !predefinedAutomatic
    readonly property color markerColor: Qt.color(colorField.text.trim()
        || original.effective_color || "#d00d0d") ?? "#d00d0d"
    readonly property string markerIcon: iconField.text.trim() || original.effective_icon || "special_star"

    signal saved(string fileName)
    signal addressRequested(var options)
    signal notificationRequested(string message)
    signal dismissPlaceRequested()

    title: confirmingDelete ? qsTr("Delete waypoint?")
        : editing ? (compactLayout ? qsTr("Edit") : qsTr("Edit waypoint"))
        : compactLayout ? qsTr("Add track waypoint") : qsTr("Add waypoint")
    modal: true
    margins: compactLayout ? 0 : Kirigami.Units.largeSpacing
    width: compactLayout ? parent.width
        : Math.min(parent.width - 2 * margins, Kirigami.Units.gridUnit * 25)
    height: compactLayout && editingFields ? parent.height : Math.min(implicitHeight, parent.height - 2 * margins)
    x: (parent.width - width) / 2
    y: (parent.height - height) / 2

    function createQuickWaypoint(profiles, mapView) {
        if ((tracks?.count ?? 0) === 0 && !recordingAvailable) {
            notificationRequested(qsTranslate("Main", "No track or current recording is available."))
            return
        }
        const options = profiles?.savedQuickActionOptions("gpx.add") ?? {}
        if (options.predefined && !options.name && !options.address) {
            addressRequested(options)
            return
        }
        const file = options.track ?? ""
        if (options.predefined && file === "@current-recording"
                && recordingAvailable && (options.name || options.address)) {
            const appearance = { color: options.color ?? "", icon: options.icon ?? "",
                                 background: options.background ?? "",
                                 address: options.name ? (options.address ?? "") : "" }
            if (!quickRecorder.addWaypoint(mapView.center, options.name || options.address,
                                           options.category ?? "", options.description ?? "", appearance))
                notificationRequested(quickRecorder.error)
            return
        }
        if (options.predefined && file && tracks.rowForFile(file) >= 0
                && (options.name || options.address)) {
            const appearance = { color: options.color ?? "", icon: options.icon ?? "",
                                 background: options.background ?? "",
                                 address: options.name ? (options.address ?? "") : "" }
            if (!tracks.addWaypoint(file, mapView.center, options.name || options.address,
                                    options.category ?? "", options.description ?? "", appearance))
                notificationRequested(tracks.error)
            return
        }
        const waypoint = options.predefined
            ? { category: options.category ?? "", color: options.color ?? "",
                icon: options.icon ?? "", background: options.background ?? "",
                address: options.name ? (options.address ?? "") : "" }
            : {}
        if (options.predefined && (options.name || options.address))
            showForPredefined(mapView.center, options.name || options.address, options.description ?? "", waypoint)
        else
            showFor(mapView.center, "", "", file, waypoint)
    }

    function finishQuickAddress(pending, name, forceEditor) {
        const options = pending.options
        const appearance = { category: options.category ?? "", color: options.color ?? "",
                             icon: options.icon ?? "", background: options.background ?? "" }
        const file = options.track ?? ""
        if (!forceEditor && name && file === "@current-recording" && recordingAvailable) {
            if (!quickRecorder.addWaypoint(pending.location, name, options.category ?? "", options.description ?? "", appearance))
                notificationRequested(quickRecorder.error)
        } else if (!forceEditor && name && file && tracks.rowForFile(file) >= 0) {
            if (!tracks.addWaypoint(file, pending.location, name, options.category ?? "", options.description ?? "", appearance))
                notificationRequested(tracks.error)
        } else if (!forceEditor && name) {
            showForPredefined(pending.location, name, options.description ?? "", appearance)
        } else {
            showFor(pending.location, name, options.description ?? "", file, appearance)
        }
    }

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
        colorField.text = waypoint.color ?? ""
        iconField.text = waypoint.icon ?? ""
        const appearanceShape = waypoint.background ?? ""
        shapePicker.model = shapePicker.standardShapes
        if (shapePicker.indexOfValue(appearanceShape) < 0)
            shapePicker.model = shapePicker.standardShapes.concat([{label: appearanceShape, value: appearanceShape}])
        shapePicker.currentIndex = shapePicker.indexOfValue(appearanceShape)
        addressExpanded = address.text.length > 0
        descriptionExpanded = details.text.length > 0
        editor.contentY = 0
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
            if (editing) {
                dismissPlaceRequested()
            } else {
                const savedFile = recording ? "" : file
                notificationRequested(savedFile
                    ? qsTranslate("Main", "Waypoint saved to %1").arg(savedFile)
                    : qsTranslate("Main", "Waypoint saved to the current recording"))
            }
            saved(recording ? "" : file)
            close()
        } else {
            error = (recording ? recorder?.error : tracks.error) || qsTr("Could not save the GPX waypoint.")
        }
    }

    function askToDelete() {
        confirmingDelete = true
        error = ""
        editor.contentY = 0
    }

    component SectionLabel: QQC.Label {
        Layout.fillWidth: true
        Layout.topMargin: Kirigami.Units.largeSpacing
        visible: dialog.compactLayout && dialog.editingFields
        font.bold: true
        Accessible.role: Accessible.Heading
    }

    component MarkerShape: Shape {
        id: marker
        property string outline: "circle"
        required property color tint
        width: 36
        height: 36
        ShapePath {
            fillColor: marker.tint
            strokeWidth: -1
            PathSvg {
                path: {
                    switch (marker.outline) {
                    case "square": return "M4 0 H32 Q36 0 36 4 V32 Q36 36 32 36 H4 Q0 36 0 32 V4 Q0 0 4 0 Z"
                    case "octagon": return "M11 0 H25 L36 11 V25 L25 36 H11 L0 25 V11 Z"
                    case "comment": return "M4 0 H32 Q36 0 36 4 V27 Q36 31 32 31 H13 L3 36 V31 Q0 31 0 27 V4 Q0 0 4 0 Z"
                    default: return "M18 0 A18 18 0 1 1 18 36 A18 18 0 1 1 18 0 Z"
                    }
                }
            }
        }
    }

    contentItem: Flickable {
        id: editor
        objectName: "trackWaypointEditor"
        clip: true
        contentWidth: width
        contentHeight: fields.implicitHeight
        implicitHeight: fields.implicitHeight
        flickableDirection: Flickable.VerticalFlick
        boundsBehavior: Flickable.StopAtBounds
        QQC.ScrollBar.vertical: QQC.ScrollBar {}
    }

    ColumnLayout {
        id: fields
        parent: editor.contentItem
        width: editor.width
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

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 4
            visible: dialog.editingFields && dialog.compactLayout
            radius: 4
            color: "#eae7e4"

            MarkerShape {
                anchors.centerIn: parent
                outline: shapePicker.currentValue || dialog.original.effective_background || "circle"
                tint: dialog.markerColor

                Shape {
                    anchors.centerIn: parent
                    width: 24
                    height: 24
                    visible: dialog.markerIcon === "special_star" || dialog.markerIcon === "special_heart"
                    ShapePath {
                        fillColor: "white"
                        strokeWidth: -1
                        PathSvg {
                            path: dialog.markerIcon === "special_heart"
                                ? "M12 21 L3.7 12.6 A5 5 0 0 1 12 7 A5 5 0 0 1 20.3 12.6 Z"
                                : "M12 17.27 L18.18 21 L16.54 13.97 L22 9.24 L14.81 8.63 L12 2 L9.19 8.63 L2 9.24 L7.46 13.97 L5.82 21 Z"
                        }
                    }
                }
            }
        }

        QQC.TextField {
            id: waypointName
            objectName: "trackWaypointName"
            Layout.fillWidth: true
            visible: dialog.editingFields
            Layout.minimumHeight: dialog.compactLayout ? Kirigami.Units.gridUnit * 3 : implicitHeight
            placeholderText: qsTr("Name")
            Accessible.name: placeholderText
        }

        QQC.ItemDelegate {
            visible: dialog.compactLayout && dialog.editingFields && !dialog.addressExpanded
            Layout.fillWidth: true
            icon.name: "mark-location"
            text: qsTr("Add address")
            onClicked: {
                dialog.addressExpanded = true
                address.forceActiveFocus(Qt.OtherFocusReason)
            }
        }
        QQC.TextField {
            id: address
            objectName: "trackWaypointAddress"
            Layout.fillWidth: true
            visible: dialog.editingFields && (!dialog.compactLayout || dialog.addressExpanded)
            placeholderText: qsTr("Address")
            Accessible.name: placeholderText
        }
        QQC.ItemDelegate {
            visible: dialog.compactLayout && dialog.editingFields && !dialog.descriptionExpanded
            Layout.fillWidth: true
            icon.name: "document-edit"
            text: qsTr("Add description")
            onClicked: {
                dialog.descriptionExpanded = true
                details.forceActiveFocus(Qt.OtherFocusReason)
            }
        }

        QQC.TextField {
            id: details
            objectName: "trackWaypointDescription"
            Layout.fillWidth: true
            visible: dialog.editingFields && (!dialog.compactLayout || dialog.descriptionExpanded)
            placeholderText: qsTr("Description")
            Accessible.name: placeholderText
        }

        SectionLabel { text: qsTr("Select group") }
        QQC.TextField {
            id: category
            objectName: "trackWaypointCategory"
            Layout.fillWidth: true
            visible: dialog.editingFields
            placeholderText: qsTr("Group")
            Accessible.name: placeholderText
        }
        SectionLabel { text: qsTr("Select icon") }
        QQC.TextField {
            id: iconField
            objectName: "trackWaypointIcon"
            Layout.fillWidth: true
            visible: dialog.editingFields
            placeholderText: qsTr("Icon name (default: special_star)")
            Accessible.name: placeholderText
        }

        SectionLabel { text: qsTr("Select color") }
        RowLayout {
            Layout.fillWidth: true
            visible: dialog.compactLayout && dialog.editingFields
            Repeater {
                model: ["#d00d0d", "#ff5425", "#eecc22", "#87e030", "#00862a", "#00ffff"]
                delegate: QQC.ToolButton {
                    id: swatch
                    required property string modelData
                    Layout.fillWidth: true
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 2.5
                    Layout.preferredHeight: Kirigami.Units.gridUnit * 2.5
                    checkable: true
                    checked: dialog.markerColor == Qt.color(modelData)
                    Accessible.name: qsTr("Set waypoint color to %1").arg(modelData)
                    onClicked: colorField.text = modelData
                    contentItem: Item {
                        Rectangle {
                            anchors.centerIn: parent
                            width: Math.min(parent.width, parent.height)
                            height: width
                            radius: width / 2
                            color: swatch.modelData
                            border.width: swatch.checked ? 2 : 0
                            border.color: Kirigami.Theme.textColor
                        }
                    }
                }
            }
        }
        QQC.TextField {
            id: colorField
            objectName: "trackWaypointColor"
            Layout.fillWidth: true
            visible: dialog.editingFields
            placeholderText: qsTr("Color (e.g. #d00d0d)")
            Accessible.name: placeholderText
        }

        SectionLabel { text: qsTr("Select shape") }
        QQC.ComboBox {
            id: shapePicker
            objectName: "trackWaypointShape"
            Layout.fillWidth: true
            visible: dialog.editingFields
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

        QQC.ItemDelegate {
            objectName: dialog.compactLayout ? "deleteTrackWaypoint" : ""
            visible: dialog.compactLayout && dialog.editing && !dialog.confirmingDelete
            Layout.fillWidth: true
            text: qsTr("Delete…")
            icon.name: "edit-delete"
            onClicked: dialog.askToDelete()
        }

        QQC.Label {
            Layout.fillWidth: true
            visible: dialog.confirmingDelete
            text: qsTr("Remove %1 from this track?").arg(dialog.original.name || qsTr("this waypoint"))
            wrapMode: Text.Wrap
        }

    }

    footer: ColumnLayout {
        spacing: 0

        Kirigami.InlineMessage {
            objectName: "trackWaypointError"
            Layout.fillWidth: true
            Layout.leftMargin: dialog.leftPadding
            Layout.rightMargin: dialog.rightPadding
            visible: dialog.error.length > 0
            text: dialog.error
            type: Kirigami.MessageType.Error
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }

        QQC.DialogButtonBox {
            Layout.fillWidth: true
            alignment: dialog.compactLayout ? 0 : Qt.AlignRight
            QQC.Button {
                objectName: dialog.compactLayout ? "" : "deleteTrackWaypoint"
                visible: !dialog.compactLayout && dialog.editing && !dialog.confirmingDelete
                text: qsTr("Delete…")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.DestructiveRole
                onClicked: dialog.askToDelete()
            }
            QQC.Button {
                text: qsTr("Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.ActionRole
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
}
