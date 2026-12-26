import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Window
import Osmlin

// Coordinates the shared quick-action executors for keyboard, overlay and API calls.
Item {
    id: workflow

    required property var mapView
    required property var profiles
    required property var tracks
    required property var recorder
    required property var onlineRasterSources
    required property var orientationModes
    required property bool nauticalEnabled
    required property bool developmentActive
    required property Window fileDialogWindow
    required property Item dialogParent
    required property real windowWidth
    required property var pointPicker
    required property var profileWorkflow

    readonly property alias catalog: catalog
    readonly property alias simulationPicker: simulation
    readonly property alias appearance: appearance

    signal searchRequested()
    signal configureMapRequested()
    signal navigationRequested()
    signal dismissPlaceRequested()
    signal notificationRequested(string message)

    function keyboardAction(action) {
        if (controls.keyboardPan(action))
            return
        if (action === "navigation")
            navigationRequested()
        else if (action)
            run(action, true)
    }

    function run(id, confirmStop, manualLocation, simulationOptions, chosenOption) {
        if (appearance.dispatch(id, chosenOption))
            return
        const action = catalog.canonicalize(id)
        if (routeActions.run(action, confirmStop))
            return
        if (controls.dispatch(action, id))
            return
        if (trackVisibility.dispatchQuickAction(action))
            return
        switch (action) {
        case "search": searchRequested(); break
        case "configureMap": configureMapRequested(); break
        case "navigation.view.showhide":
            dismissPlaceRequested()
            if (mapView.routePlanner.state === RoutePlanner.Idle && !mapView.routePlanner.resumePending)
                navigationRequested()
            break
        case "favorites.showhide": if (profiles) profiles.showFavorites = !profiles.showFavorites; break
        case "nav.voice": mapView.routePlanner.voiceMuted = !mapView.routePlanner.voiceMuted; break
        case "location.simulation": simulation.run(simulationOptions); break
        case "change.profile.next": profileWorkflow.cycle(1); break
        case "change.profile.previous": profileWorkflow.cycle(-1); break
        default: pointPicker.dispatchQuickAction(action, id, manualLocation); break
        }
    }

    QuickActionCatalog {
        id: catalog
        mapView: workflow.mapView
        profiles: workflow.profiles
        tracks: workflow.tracks
        routeQuickActions: routeActions
        trackVisibility: trackVisibility
        gpxSimulationQuickAction: simulation
    }
    MapAppearanceQuickActions {
        id: appearance
        mapView: workflow.mapView
        profiles: workflow.profiles
        onlineRasterSources: workflow.onlineRasterSources
        orientationModes: workflow.orientationModes
        nauticalEnabled: workflow.nauticalEnabled
        catalog: catalog
        onChooserRequested: chooser.open()
        onNotificationRequested: message => workflow.notificationRequested(message)
    }
    MapQuickActionChooser {
        id: chooser
        parent: workflow.dialogParent
        windowWidth: workflow.windowWidth
        actionId: appearance.pendingAction
        title: catalog.name(chooser.actionId)
        choices: {
            workflow.profiles?.quickActions
            return appearance.availableChoices(chooser.actionId)
        }
        onOptionChosen: (action, option) => appearance.choose(action, option)
    }
    MapControlQuickActions {
        id: controls
        mapView: workflow.mapView
    }
    TrackVisibilityDialog {
        id: trackVisibility
        objectName: "quickTrackVisibilityDialog"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        tracks: workflow.tracks
        recorder: workflow.recorder
        profiles: workflow.profiles
        onNotificationRequested: message => workflow.notificationRequested(message)
    }
    GpxSimulationQuickAction {
        id: simulation
        mapView: workflow.mapView
        profiles: workflow.profiles
        developmentActive: workflow.developmentActive
        fileDialogWindow: workflow.fileDialogWindow
        onNotificationRequested: message => workflow.notificationRequested(message)
    }
    RouteQuickActions {
        id: routeActions
        planner: workflow.mapView.routePlanner
        profiles: workflow.profiles
        onRoutePlannerRequested: workflow.navigationRequested()
        onNotificationRequested: message => workflow.notificationRequested(message)
    }
}
