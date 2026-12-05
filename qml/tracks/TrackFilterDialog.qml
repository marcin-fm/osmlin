pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "trackFilterDialog"

    required property SmartTrackFolders smartFolders
    required property var folders
    property string editingName
    property var availableFolders: []
    property var selectedFolders: []
    property var activityOptions: []
    property var availableActivities: []
    property var selectedActivities: []
    property var filterValues: ({})
    property var exactFromMillis
    property var exactToMillis
    property string originalFromDate
    property string originalToDate
    property var selectedFields: ({ cities: [], colors: [], widths: [] })
    property string error
    property var metricRanges: [
        { key: "MovingTime", label: qsTr("Time in motion (min)"), scale: 60 },
        { key: "AverageSpeed", label: qsTr("Average speed (km/h)"), scale: 1 / 3.6 },
        { key: "MaximumSpeed", label: qsTr("Maximum speed (km/h)"), scale: 1 / 3.6 },
        { key: "Uphill", label: qsTr("Uphill (m)"), scale: 1 },
        { key: "Downhill", label: qsTr("Downhill (m)"), scale: 1 },
        { key: "AverageAltitude", label: qsTr("Average altitude (m)"), scale: 1 },
        { key: "SensorSpeed", label: qsTr("Average sensor speed (km/h)"), scale: 1 / 3.6 },
        { key: "PeakSensorSpeed", label: qsTr("Maximum sensor speed (km/h)"), scale: 1 / 3.6 },
        { key: "HeartRate", label: qsTr("Average heart rate (bpm)"), scale: 1 },
        { key: "PeakHeartRate", label: qsTr("Maximum heart rate (bpm)"), scale: 1 },
        { key: "Cadence", label: qsTr("Average cadence (rpm)"), scale: 1 },
        { key: "PeakCadence", label: qsTr("Maximum cadence (rpm)"), scale: 1 },
        { key: "Power", label: qsTr("Average power (W)"), scale: 1 },
        { key: "PeakPower", label: qsTr("Maximum power (W)"), scale: 1 },
        { key: "Temperature", label: qsTr("Average temperature (°C)"), scale: 1 },
        { key: "PeakTemperature", label: qsTr("Maximum temperature (°C)"), scale: 1 }
    ]

    signal filtersRequested(var criteria)
    signal folderSaved(string name)

    function start(criteria: var, name: string) {
        editingName = name
        folderName.text = name
        nameFilter.text = criteria.name ?? ""
        availableFolders = folders.slice()
        selectedFolders = criteria.folders ? criteria.folders.slice()
                         : criteria.folder !== undefined ? [criteria.folder] : []
        for (const folder of selectedFolders)
            if (folder && !availableFolders.includes(folder))
                availableFolders.push(folder)
        selectedActivities = criteria.activities ? criteria.activities.slice() : []
        selectedFields = { cities: criteria.cities ? criteria.cities.slice() : [],
                           colors: criteria.colors ? criteria.colors.slice() : [],
                           widths: criteria.widths ? criteria.widths.slice() : [] }
        availableActivities = [{id: "", label: qsTr("No activity")}].concat(activityOptions)
        for (const activity of selectedActivities)
            if (!availableActivities.some(item => item.id === activity))
                availableActivities.push({id: activity, label: activity})
        exactFromMillis = criteria.fromMillis
        exactToMillis = criteria.toMillis
        originalFromDate = criteria.from ?? (exactFromMillis !== undefined
                           ? Qt.formatDate(new Date(exactFromMillis), "yyyy-MM-dd") : "")
        originalToDate = criteria.to ?? (exactToMillis !== undefined
                         ? Qt.formatDate(new Date(exactToMillis), "yyyy-MM-dd") : "")
        fromDate.text = originalFromDate
        toDate.text = originalToDate
        minimumDistance.text = displayNumber(criteria.minDistance, 1000)
        maximumDistance.text = displayNumber(criteria.maxDistance, 1000)
        minimumDuration.text = displayNumber(criteria.minDuration, 60)
        maximumDuration.text = displayNumber(criteria.maxDuration, 60)
        minimumAltitude.text = displayNumber(criteria.minAltitude, 1)
        maximumAltitude.text = displayNumber(criteria.maxAltitude, 1)
        for (let i = 0; i < metricFields.count; ++i) {
            const field = metricFields.itemAt(i)
            const metric = metricRanges[i]
            field.minimum = displayNumber(criteria["min" + metric.key], metric.scale)
            field.maximum = displayNumber(criteria["max" + metric.key], metric.scale)
        }
        visibleFilter.checked = criteria.visible ?? false
        waypointFilter.checked = criteria.waypoints ?? false
        vehicleFilter.checked = criteria.vehicleMetrics ?? false
        error = ""
        open()
    }

    function displayNumber(value: var, scale: real): string {
        return value === undefined ? "" : (value / scale).toLocaleString(Qt.locale(), "g", 12)
    }

    function storeNumber(result: var, key: string, value: string, scale: real) {
        if (value.trim().length === 0)
            return
        try {
            result[key] = Number.fromLocaleString(Qt.locale(), value) * scale
        } catch (exception) {
            result[key] = NaN
        }
    }

    function criteria(): var {
        const result = {
            name: nameFilter.text,
            from: fromDate.text,
            to: toDate.text,
            visible: visibleFilter.checked,
            waypoints: waypointFilter.checked
        }
        if (exactFromMillis !== undefined && fromDate.text === originalFromDate) {
            delete result.from
            result.fromMillis = exactFromMillis
        }
        if (exactToMillis !== undefined && toDate.text === originalToDate) {
            delete result.to
            result.toMillis = exactToMillis
        }
        if (selectedFolders.length > 0)
            result.folders = selectedFolders
        if (selectedActivities.length > 0)
            result.activities = selectedActivities
        for (const key of ["cities", "colors", "widths"])
            if (selectedFields[key].length > 0)
                result[key] = selectedFields[key]
        result.vehicleMetrics = vehicleFilter.checked
        storeNumber(result, "minDistance", minimumDistance.text, 1000)
        storeNumber(result, "maxDistance", maximumDistance.text, 1000)
        storeNumber(result, "minDuration", minimumDuration.text, 60)
        storeNumber(result, "maxDuration", maximumDuration.text, 60)
        storeNumber(result, "minAltitude", minimumAltitude.text, 1)
        storeNumber(result, "maxAltitude", maximumAltitude.text, 1)
        for (let i = 0; i < metricFields.count; ++i) {
            const field = metricFields.itemAt(i)
            const metric = metricRanges[i]
            storeNumber(result, "min" + metric.key, field.minimum, metric.scale)
            storeNumber(result, "max" + metric.key, field.maximum, metric.scale)
        }
        return result
    }

    function valuesFor(key: string): var {
        const values = (filterValues[key] ?? [""]).slice()
        for (const value of selectedFields[key])
            if (!values.includes(value))
                values.push(value)
        return values
    }

    function toggleField(key: string, value: string, checked: bool) {
        const values = selectedFields[key].slice()
        const index = values.indexOf(value)
        if (checked && index < 0)
            values.push(value)
        else if (!checked && index >= 0)
            values.splice(index, 1)
        const updated = Object.assign({}, selectedFields)
        updated[key] = values
        selectedFields = updated
    }

    title: editingName ? qsTr("Edit smart folder") : qsTr("Filter tracks")
    modal: true
    standardButtons: QQC.Dialog.Cancel
    onOpened: filters.contentItem.contentY = 0

    component NumberField: QQC.TextField {
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        inputMethodHints: Qt.ImhFormattedNumbersOnly
        Accessible.name: placeholderText
    }

    contentItem: ColumnLayout {
        QQC.ScrollView {
            id: filters
            Layout.fillWidth: true
            Layout.fillHeight: true
            implicitHeight: Math.min(fields.implicitHeight, Math.max(100, dialog.parent.height
                                    - Kirigami.Units.gridUnit * 10))
            contentWidth: availableWidth
            clip: true

            ColumnLayout {
                id: fields
                width: filters.availableWidth

                QQC.TextField {
                    id: nameFilter
                    objectName: "filterTrackName"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Track name")
                    Accessible.name: placeholderText
                }
                QQC.Label { text: qsTr("Track folders (none selected means all)") }
                Repeater {
                    model: [""].concat(dialog.availableFolders)
                    delegate: QQC.CheckBox {
                        required property string modelData
                        objectName: "filterFolder-" + modelData
                        Layout.fillWidth: true
                        text: modelData === "" ? qsTr("All folders") : modelData
                        Accessible.name: qsTr("Track folder: %1").arg(text)
                        checked: dialog.selectedFolders.includes(modelData)
                        onToggled: {
                            let selected = dialog.selectedFolders.slice()
                            const index = selected.indexOf(modelData)
                            if (checked && index < 0)
                                selected.push(modelData)
                            else if (!checked && index >= 0)
                                selected.splice(index, 1)
                            dialog.selectedFolders = selected
                        }
                    }
                }
                QQC.Label { text: qsTr("Activities (none selected means all)") }
                Repeater {
                    model: dialog.availableActivities
                    delegate: QQC.CheckBox {
                        required property var modelData
                        objectName: "filterActivity-" + modelData.id
                        Layout.fillWidth: true
                        text: modelData.label
                        Accessible.name: qsTr("Activity: %1").arg(text)
                        checked: dialog.selectedActivities.includes(modelData.id)
                        onToggled: {
                            let selected = dialog.selectedActivities.slice()
                            const index = selected.indexOf(modelData.id)
                            if (checked && index < 0)
                                selected.push(modelData.id)
                            else if (!checked && index >= 0)
                                selected.splice(index, 1)
                            dialog.selectedActivities = selected
                        }
                    }
                }
                Repeater {
                    model: [{key: "cities", label: qsTr("Nearest city")},
                            {key: "colors", label: qsTr("Color")},
                            {key: "widths", label: qsTr("Width")}]
                    delegate: ColumnLayout {
                        id: fieldGroup
                        required property var modelData
                        Layout.fillWidth: true
                        QQC.Label { text: modelData.label + " " + qsTr("(none selected means all)") }
                        Repeater {
                            model: dialog.valuesFor(fieldGroup.modelData.key)
                            delegate: QQC.CheckBox {
                                required property string modelData
                                readonly property string fieldKey: fieldGroup.modelData.key
                                objectName: "filter-" + fieldKey + "-" + modelData
                                Layout.fillWidth: true
                                text: modelData === "" ? qsTr("Not specified") : modelData
                                Accessible.name: qsTr("%1: %2").arg(fieldGroup.modelData.label).arg(text)
                                checked: dialog.selectedFields[fieldKey].includes(modelData)
                                onToggled: dialog.toggleField(fieldKey, modelData, checked)
                            }
                        }
                    }
                }
                QQC.Label { text: qsTr("Date (YYYY-MM-DD)") }
                RowLayout {
                    Layout.fillWidth: true
                    QQC.TextField {
                        id: fromDate
                        objectName: "filterTrackFromDate"
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        placeholderText: qsTr("From")
                        Accessible.name: qsTr("From date (YYYY-MM-DD)")
                    }
                    QQC.TextField {
                        id: toDate
                        objectName: "filterTrackToDate"
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        placeholderText: qsTr("To")
                        Accessible.name: qsTr("To date (YYYY-MM-DD)")
                    }
                }
                QQC.Label { text: qsTr("Distance (km)") }
                RowLayout {
                    Layout.fillWidth: true
                    NumberField {
                        id: minimumDistance
                        objectName: "filterTrackMinDistance"
                        placeholderText: qsTr("Minimum distance")
                        Accessible.name: qsTr("Minimum distance (km)")
                    }
                    NumberField { id: maximumDistance; objectName: "filterTrackMaxDistance"; placeholderText: qsTr("Maximum distance"); Accessible.name: qsTr("Maximum distance (km)") }
                }
                QQC.Label { text: qsTr("Duration (min)") }
                RowLayout {
                    Layout.fillWidth: true
                    NumberField { id: minimumDuration; objectName: "filterTrackMinDuration"; placeholderText: qsTr("Minimum duration"); Accessible.name: qsTr("Minimum duration (min)") }
                    NumberField { id: maximumDuration; objectName: "filterTrackMaxDuration"; placeholderText: qsTr("Maximum duration"); Accessible.name: qsTr("Maximum duration (min)") }
                }
                QQC.Label { text: qsTr("Maximum altitude (m)") }
                RowLayout {
                    Layout.fillWidth: true
                    NumberField { id: minimumAltitude; objectName: "filterTrackMinAltitude"; placeholderText: qsTr("Minimum altitude"); Accessible.name: qsTr("Lower bound for maximum altitude (m)") }
                    NumberField { id: maximumAltitude; objectName: "filterTrackMaxAltitude"; placeholderText: qsTr("Maximum altitude"); Accessible.name: qsTr("Upper bound for maximum altitude (m)") }
                }
                Repeater {
                    id: metricFields
                    model: dialog.metricRanges
                    delegate: ColumnLayout {
                        id: metricGroup
                        required property var modelData
                        property alias minimum: minField.text
                        property alias maximum: maxField.text
                        Layout.fillWidth: true
                        QQC.Label { text: modelData.label }
                        RowLayout {
                            Layout.fillWidth: true
                            NumberField {
                                id: minField
                                objectName: "filterMinimum" + metricGroup.modelData.key
                                placeholderText: qsTr("Minimum")
                                Accessible.name: qsTr("Minimum %1").arg(metricGroup.modelData.label)
                            }
                            NumberField {
                                id: maxField
                                objectName: "filterMaximum" + metricGroup.modelData.key
                                placeholderText: qsTr("Maximum")
                                Accessible.name: qsTr("Maximum %1").arg(metricGroup.modelData.label)
                            }
                        }
                    }
                }
                QQC.CheckBox { id: visibleFilter; text: qsTr("Only tracks shown on map") }
                QQC.CheckBox { id: waypointFilter; text: qsTr("Only tracks with waypoints") }
                QQC.CheckBox { id: vehicleFilter; text: qsTr("Only tracks with vehicle metrics") }
            }
        }

        Kirigami.InlineMessage {
            objectName: "trackFilterError"
            Layout.fillWidth: true
            type: Kirigami.MessageType.Error
            text: dialog.error
            visible: text.length > 0
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        QQC.TextField {
            id: folderName
            objectName: "smartTrackFolderName"
            Layout.fillWidth: true
            placeholderText: qsTr("Smart folder name")
            Accessible.name: placeholderText
        }
        RowLayout {
            Layout.alignment: Qt.AlignRight
            QQC.Button {
                objectName: "applyTrackFilters"
                text: qsTr("Apply filters")
                onClicked: dialog.filtersRequested(dialog.criteria())
            }
            QQC.Button {
                objectName: "saveSmartTrackFolder"
                text: qsTr("Save smart folder")
                onClicked: {
                    if (dialog.smartFolders.save(dialog.editingName, folderName.text, dialog.criteria())) {
                        dialog.folderSaved(folderName.text.trim())
                        dialog.close()
                    } else {
                        dialog.error = dialog.smartFolders.error
                    }
                }
            }
        }
    }
}
