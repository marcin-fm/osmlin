import QtQuick
import Osmlin

QtObject {
    id: catalog
    objectName: "quickActionCatalog"

    required property var mapView
    required property var profiles
    required property var tracks
    required property var routeQuickActions
    required property var trackVisibility

    readonly property var choices: [
        { id: "orientation", name: qsTranslate("Main", "Change map orientation") },
        { id: "mapstyle.change", name: qsTranslate("Main", "Change map style") },
        { id: "mapsource.change", name: qsTranslate("Main", "Change map source") },
        { id: "mapoverlay.showhide", name: qsTranslate("Main", "Show / hide map overlay") },
        { id: "mapunderlay.showhide", name: qsTranslate("Main", "Show / hide map underlay") },
        { id: "mapoverlay.change", name: qsTranslate("Main", "Change map overlay") },
        { id: "mapunderlay.change", name: qsTranslate("Main", "Change map underlay") },
        { id: "daynight.switch", name: qsTranslate("Main", "Change map mode") },
        { id: "map.scroll.up", name: qsTranslate("Main", "Scroll map up") },
        { id: "map.scroll.down", name: qsTranslate("Main", "Scroll map down") },
        { id: "map.scroll.left", name: qsTranslate("Main", "Scroll map left") },
        { id: "map.scroll.right", name: qsTranslate("Main", "Scroll map right") },
        { id: "tilt", name: qsTranslate("Main", "Switch 2D / 3D") },
        { id: "zoomIn", name: qsTranslate("Main", "Zoom in") },
        { id: "zoomOut", name: qsTranslate("Main", "Zoom out") },
        { id: "myLocation", name: qsTranslate("Main", "To my location") },
        { id: "search", name: qsTranslate("Main", "Search") },
        { id: "configureMap", name: qsTranslate("Main", "Configure map") },
        { id: "navigation.view.showhide", name: qsTranslate("Main", "Open navigation view") },
        { id: "nav.startstop", name: qsTranslate("Main", "Start or stop navigation") },
        { id: "nav.resumepause", name: qsTranslate("Main", "Pause or resume navigation") },
        { id: "nav.directions", name: qsTranslate("Main", "Directions from") },
        { id: "nav.destination.replace", name: qsTranslate("Main", "Replace destination") },
        { id: "nav.destination.add", name: qsTranslate("Main", "Add destination") },
        { id: "nav.intermediate.add", name: qsTranslate("Main", "Add first intermediate") },
        { id: "nav.destination.remove", name: qsTranslate("Main", "Remove next destination") },
        { id: "nav.autozoom", name: qsTranslate("Main", "Auto zoom map") },
        { id: "change.profile.next", name: qsTranslate("Main", "Next profile") },
        { id: "change.profile.previous", name: qsTranslate("Main", "Previous profile") },
        { id: "favorites.showhide", name: qsTranslate("Main", "Show / hide favorites") },
        { id: "gpx.showhide", name: qsTranslate("Main", "Show / hide all tracks") },
        { id: "tracks.showhide", name: qsTranslate("Main", "Show / hide selected tracks") },
        { id: "nav.voice", name: qsTranslate("Main", "Mute / unmute voice guidance") },
        { id: "location.simulation", name: qsTranslate("Main", "Simulate location by GPX") },
        { id: "add.favorite", name: qsTranslate("Main", "Add favorite") },
        { id: "add.marker", name: qsTranslate("Main", "Add map marker") },
        { id: "gpx.add", name: qsTranslate("Main", "Add track waypoint") }
    ]

    readonly property var navigationAliases: ({
        navigationStartStop: "nav.startstop", navigationPauseResume: "nav.resumepause",
        navDirectionsFrom: "nav.directions", navReplaceDestination: "nav.destination.replace",
        navAddDestination: "nav.destination.add", navAddFirstIntermediate: "nav.intermediate.add"
    })

    function canonicalize(id) {
        return navigationAliases.hasOwnProperty(id) ? navigationAliases[id] : id
    }

    function name(id) {
        const action = canonicalize(id)
        return choices.find(item => item.id === action)?.name ?? action
    }

    function trackVisibilityAction() {
        return trackVisibility.quickAction(profiles?.trackQuickActionChoices ?? [],
                                           profiles?.trackQuickActionAsk ?? false)
    }

    function runName(id) {
        if (id === "mapoverlay.showhide")
            return mapView.rasterOverlay ? qsTranslate("Main", "Hide map overlay")
                                         : qsTranslate("Main", "Show map overlay")
        if (id === "mapunderlay.showhide")
            return mapView.rasterUnderlay ? qsTranslate("Main", "Hide map underlay")
                                          : qsTranslate("Main", "Show map underlay")
        if (id === "favorites.showhide")
            return profiles?.showFavorites ? qsTranslate("Main", "Hide favorites")
                                           : qsTranslate("Main", "Show favorites")
        if (id === "gpx.showhide")
            return (tracks?.shownFiles.length ?? 0) > 0 ? qsTranslate("Main", "Hide all tracks")
                                                         : qsTranslate("Main", "Show all tracks")
        if (id === "tracks.showhide") {
            const action = trackVisibilityAction()
            if (action.ask)
                return qsTranslate("Main", "Select tracks on map")
            return action.hide ? qsTranslate("Main", "Hide selected tracks")
                               : qsTranslate("Main", "Show selected tracks")
        }
        if (id === "nav.voice")
            return mapView.routePlanner.voiceMuted ? qsTranslate("Main", "Unmute voice guidance")
                                                   : qsTranslate("Main", "Mute voice guidance")
        if (id === "location.simulation")
            return mapView.gpxSimulationActive ? qsTranslate("Main", "Stop location simulation")
                                               : qsTranslate("Main", "Simulate location by GPX")
        const routeName = routeQuickActions.runName(canonicalize(id))
        return routeName !== undefined ? routeName : name(id)
    }

    function actionEnabled(id) {
        return routeQuickActions.actionEnabled(canonicalize(id))
    }
}
