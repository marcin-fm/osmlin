pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

QQC.Dialog {
    id: dialog
    objectName: "trackGpsFilterDialog"
    required property Tracks tracks
    property string fileName
    property var limits: ({})
    property var summary: ({})
    property string error
    property string saveError
    readonly property var overlay: QQC.Overlay.overlay
    readonly property var fields: [
        {key: "speed", label: qsTr("Speed (m/s)")},
        {key: "altitude", label: qsTr("Altitude (m)")},
        {key: "hdop", label: qsTr("Horizontal dilution of precision (HDOP)")}
    ]

    title: qsTr("GPS filter")
    modal: true
    anchors.centerIn: overlay
    margins: Kirigami.Units.largeSpacing
    padding: Kirigami.Units.gridUnit
    width: Math.min(Kirigami.Units.gridUnit * 26, Math.max(0, (overlay?.width ?? 480) - 2 * margins))
    height: Math.min(implicitHeight, Math.max(0, (overlay?.height ?? 640) - 2 * margins))
    standardButtons: QQC.Dialog.Cancel
    onAboutToShow: scroll.contentItem.contentY = 0

    function start(file: string, name: string) {
        fileName = file
        copyName.text = name + "-copy"
        const slash = file.lastIndexOf("/")
        const folder = slash < 0 ? "" : file.substring(0, slash)
        destination.currentIndex = Math.max(0, destination.indexOfValue(folder))
        limits = tracks.gpsFilterLimits(file)
        smoothing.value = 0
        for (let i = 0; i < filterRows.count; ++i)
            filterRows.itemAt(i).reset()
        error = ""
        saveError = ""
        refresh()
        open()
    }

    function options(): var {
        let result = {smoothing: smoothing.value}
        for (let i = 0; i < filterRows.count; ++i) {
            const row = filterRows.itemAt(i)
            if (!row.enabledFilter)
                continue
            const value = row.selection()
            if (value === undefined)
                return undefined
            result[row.modelData.key] = value
        }
        return result
    }

    function refresh() {
        previewTimer.stop()
        const selected = options()
        summary = selected === undefined ? ({}) : tracks.previewGpsFilter(fileName, selected)
        error = summary.retained !== undefined ? "" : qsTr("Check the GPS filter limits.")
    }

    Timer {
        id: previewTimer
        interval: 180
        onTriggered: dialog.refresh()
    }

    QQC.Dialog {
        id: newFolderDialog
        objectName: "gpsFilterNewFolderDialog"
        property string error
        title: qsTr("New folder")
        anchors.centerIn: dialog.overlay
        margins: dialog.margins
        width: Math.min(dialog.width, Kirigami.Units.gridUnit * 22)
        modal: true
        standardButtons: QQC.Dialog.Cancel
        onOpened: folderName.forceActiveFocus()

        function createFolder() {
            const name = folderName.text.trim()
            const previousError = dialog.tracks.error
            const created = dialog.tracks.createFolder("", name)
            const operationError = dialog.tracks.error
            if (!created) {
                error = operationError
                dialog.tracks.restoreErrorIfUnchanged(operationError, previousError)
                return
            }
            if (operationError.length === 0)
                dialog.tracks.restoreErrorIfUnchanged(operationError, previousError)
            destination.currentIndex = destination.indexOfValue(name)
            dialog.saveError = ""
            close()
        }

        contentItem: ColumnLayout {
            QQC.TextField {
                id: folderName
                objectName: "gpsFilterNewFolderName"
                Layout.fillWidth: true
                placeholderText: qsTr("Folder name")
                Accessible.name: placeholderText
                onTextChanged: newFolderDialog.error = ""
                onAccepted: newFolderDialog.createFolder()
            }
            QQC.Label {
                objectName: "gpsFilterFolderError"
                Layout.fillWidth: true
                visible: text !== ""
                wrapMode: Text.Wrap
                text: newFolderDialog.error
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
                color: Kirigami.Theme.negativeTextColor
            }
            QQC.Button {
                objectName: "gpsFilterCreateFolder"
                Layout.alignment: Qt.AlignRight
                text: qsTr("Create")
                onClicked: newFolderDialog.createFolder()
            }
        }
    }

    contentItem: QQC.ScrollView {
        id: scroll
        objectName: "gpsFilterScroll"
        contentWidth: availableWidth
        contentHeight: filters.implicitHeight
        implicitHeight: contentHeight
        clip: true
        QQC.ScrollBar.horizontal.policy: QQC.ScrollBar.AlwaysOff

        ColumnLayout {
            id: filters
            width: scroll.availableWidth

            QQC.Label {
                text: qsTr("Smoothing: %1 m").arg(smoothing.value)
                Layout.fillWidth: true
                wrapMode: Text.Wrap
            }
            QQC.Slider {
                id: smoothing
                objectName: "gpsFilterSmoothing"
                Accessible.name: qsTr("Smoothing in meters")
                Layout.fillWidth: true
                from: 0
                to: 100
                stepSize: 1
                snapMode: QQC.Slider.SnapAlways
                onMoved: previewTimer.restart()
            }
            QQC.Label {
                objectName: "gpsFilterSmoothingDescription"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Track points closer than this distance to the last visible point are hidden. High thresholds may oversimplify the track.")
            }

            Repeater {
                id: filterRows
                model: dialog.fields
                delegate: ColumnLayout {
                    id: row
                    required property var modelData
                    readonly property var ranges: dialog.limits[modelData.key]
                    readonly property bool hasData: ranges !== undefined
                    readonly property bool singleValue: modelData.key === "hdop"
                    readonly property bool enabledFilter: hasData && toggle.checked
                    Layout.fillWidth: true

                    function reset() {
                        toggle.checked = false
                        minimum.text = ranges ? Number(ranges[0]).toLocaleString(Qt.locale(), "f", 2) : ""
                        maximum.text = ranges ? Number(ranges[1]).toLocaleString(Qt.locale(), "f", 2) : ""
                    }

                    function selection(): var {
                        if (!maximum.acceptableInput || (!singleValue && !minimum.acceptableInput))
                            return undefined
                        const upper = Number.fromLocaleString(Qt.locale(), maximum.text)
                        if (singleValue)
                            return upper
                        return [Number.fromLocaleString(Qt.locale(), minimum.text), upper]
                    }

                    QQC.CheckBox {
                        id: toggle
                        objectName: "gpsFilterEnable-" + row.modelData.key
                        Layout.fillWidth: true
                        visible: row.hasData
                        text: row.modelData.label
                        onToggled: previewTimer.restart()
                    }
                    QQC.Label {
                        objectName: "gpsFilterNoData-" + row.modelData.key
                        Layout.fillWidth: true
                        visible: !row.hasData
                        wrapMode: Text.Wrap
                        text: qsTr("%1: No data").arg(row.modelData.label)
                        Accessible.name: text
                    }
                    QQC.Label {
                        objectName: "gpsFilterDescription-" + row.modelData.key
                        Layout.fillWidth: true
                        visible: row.enabledFilter
                        wrapMode: Text.Wrap
                        text: row.singleValue
                            ? qsTr("Points above the maximum HDOP are hidden.")
                            : qsTr("Points outside the selected range are hidden.")
                    }
                    QQC.Label {
                        objectName: "gpsFilterAvailableRange-" + row.modelData.key
                        Layout.fillWidth: true
                        visible: row.singleValue && row.enabledFilter
                        wrapMode: Text.Wrap
                        text: visible ? qsTr("Available range: %1 to %2")
                            .arg(Number(row.ranges[0]).toLocaleString(Qt.locale(), "f", 2))
                            .arg(Number(row.ranges[1]).toLocaleString(Qt.locale(), "f", 2)) : ""
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        visible: row.enabledFilter
                        QQC.TextField {
                            id: minimum
                            objectName: "gpsFilterMinimum-" + row.modelData.key
                            Layout.fillWidth: true
                            visible: !row.singleValue
                            Accessible.name: qsTr("Minimum %1").arg(row.modelData.label)
                            inputMethodHints: Qt.ImhFormattedNumbersOnly
                            validator: DoubleValidator { notation: DoubleValidator.StandardNotation }
                            onTextEdited: previewTimer.restart()
                        }
                        QQC.Label {
                            visible: !row.singleValue
                            text: qsTr("to")
                        }
                        QQC.TextField {
                            id: maximum
                            objectName: "gpsFilterMaximum-" + row.modelData.key
                            Layout.fillWidth: true
                            Accessible.name: qsTr("Maximum %1").arg(row.modelData.label)
                            inputMethodHints: Qt.ImhFormattedNumbersOnly
                            validator: DoubleValidator { notation: DoubleValidator.StandardNotation }
                            onTextEdited: previewTimer.restart()
                        }
                    }
                }
            }

            QQC.Label {
                objectName: "gpsFilterSummary"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                visible: dialog.summary.retained !== undefined
                text: qsTr("%1 of %2 track points kept").arg(dialog.summary.retained ?? 0).arg(dialog.summary.input ?? 0)
            }
            QQC.TextField {
                id: copyName
                objectName: "gpsFilterCopyName"
                Layout.fillWidth: true
                Accessible.name: qsTr("New track name")
                placeholderText: Accessible.name
                readonly property string validationError: dialog.fileName === "" ? ""
                    : dialog.tracks.filteredTrackNameError(dialog.fileName, text, destination.currentValue)
                onTextChanged: dialog.saveError = ""
            }
            QQC.ComboBox {
                id: destination
                objectName: "gpsFilterCopyDestination"
                Layout.fillWidth: true
                Accessible.name: qsTr("Destination")
                textRole: "label"
                valueRole: "path"
                model: [{ path: "", label: qsTr("Tracks") }].concat(
                    (dialog.tracks.folders ?? []).map(path => ({ path: path, label: path })))
                delegate: QQC.ItemDelegate {
                    required property var modelData
                    required property int index
                    objectName: "gpsFilterDestination-" + modelData.path
                    width: destination.width
                    text: modelData.label
                    highlighted: destination.highlightedIndex === index
                }
                onActivated: dialog.saveError = ""
            }
            QQC.Button {
                objectName: "gpsFilterOpenNewFolder"
                Layout.alignment: Qt.AlignRight
                text: qsTr("New folder")
                onClicked: {
                    folderName.clear()
                    newFolderDialog.error = ""
                    newFolderDialog.open()
                }
            }
            QQC.Label {
                objectName: "gpsFilterError"
                Layout.fillWidth: true
                visible: text !== ""
                wrapMode: Text.Wrap
                text: copyName.validationError || dialog.error || dialog.saveError
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
                color: Kirigami.Theme.negativeTextColor
            }
            QQC.Button {
                objectName: "saveFilteredTrack"
                Layout.fillWidth: true
                text: qsTr("Save a copy")
                enabled: (dialog.summary.retained ?? 0) > 0 && copyName.validationError === ""
                onClicked: {
                    dialog.refresh()
                    const selected = dialog.options()
                    if (selected === undefined)
                        return
                    if (dialog.tracks.saveFilteredTrack(dialog.fileName, copyName.text, selected,
                                                        destination.currentValue))
                        dialog.close()
                    else
                        dialog.saveError = dialog.tracks.error
                }
            }
        }
    }
}
