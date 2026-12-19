import QtQuick
import QtQuick.Dialogs
import QtQuick.Window

Item {
    id: simulationAction
    objectName: "gpxSimulationQuickAction"

    required property var mapView
    required property var profiles
    required property bool developmentActive
    required property Window fileDialogWindow
    signal notificationRequested(string message)

    function runName() {
        return mapView.gpxSimulationActive
                ? qsTranslate("Main", "Stop location simulation")
                : qsTranslate("Main", "Simulate location by GPX")
    }

    function run(options) {
        if (!developmentActive) {
            simulationAction.notificationRequested(qsTranslate("Main", "Enable the development plugin first."))
            return
        }
        if (mapView.gpxSimulationActive) {
            mapView.stopGpxSimulation()
            return
        }
        const settings = options ?? profiles?.gpxSimulationQuickAction()
        if (!settings)
            return
        if (settings.selected) {
            const path = settings.file ?? ""
            if (!mapView.startGpxSimulation(path.startsWith("file:") ? path : "file://" + path,
                                            Number(settings.speedup), Number(settings.cutoff),
                                            settings.current === true || path === ""))
                simulationAction.notifyInvalidTrack()
        } else {
            simulationPicker.simulationOptions = settings
            simulationPicker.open()
        }
    }

    function openSettingsPicker() {
        settingsPicker.open()
    }

    function notifyInvalidTrack() {
        simulationAction.notificationRequested(qsTranslate("Main", "The selected GPX has no usable track points."))
    }

    FileDialog {
        id: simulationPicker
        objectName: "gpxSimulationPicker"
        parentWindow: simulationAction.fileDialogWindow
        title: qsTranslate("Main", "Select a track for location simulation")
        nameFilters: [qsTranslate("Main", "GPX tracks (*.gpx)")]
        property var simulationOptions: ({})
        onAccepted: {
            if (!simulationAction.mapView.startGpxSimulation(selectedFile, Number(simulationOptions.speedup),
                                                            Number(simulationOptions.cutoff), false))
                simulationAction.notifyInvalidTrack()
        }
    }

    FileDialog {
        id: settingsPicker
        objectName: "gpxSimulationSettingsPicker"
        parentWindow: simulationAction.fileDialogWindow
        title: qsTranslate("Main", "Select a track for location simulation")
        nameFilters: [qsTranslate("Main", "GPX tracks (*.gpx)")]
        onAccepted: {
            const options = simulationAction.profiles.gpxSimulationQuickAction()
            options.file = selectedFile.toString()
            options.current = false
            simulationAction.profiles.setGpxSimulationQuickAction(options)
        }
    }
}
