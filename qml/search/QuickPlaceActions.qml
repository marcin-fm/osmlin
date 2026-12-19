import QtQuick

QtObject {
    id: actions

    required property var mapView
    required property var profiles
    required property var favorites
    required property var tracks
    required property var recorder
    required property var search
    required property var favoriteDialog
    required property var waypointDialog
    signal notificationRequested(string message)

    property QuickAddressDialog addressDialog: QuickAddressDialog {
        search: actions.search
        onCompleted: (pending, name, forceEditor) => actions.finishQuickAddress(pending, name, forceEditor)
    }

    function finishQuickAddress(pending, name, forceEditor) {
        if (pending.action === "add.favorite") {
            if (!forceEditor && pending.options.dialog === false && name) {
                if (!actions.favorites.addFavorite(name, pending.options.category ?? "", pending.location, "", "",
                                               pending.options.color ? { color: pending.options.color } : {}))
                    actions.notificationRequested(actions.favorites.error)
            } else {
                actions.favoriteDialog.showFor(pending.location, name, pending.options.category ?? "",
                                    pending.options.color ?? "")
            }
        } else {
            const options = pending.options
            const appearance = { category: options.category ?? "", color: options.color ?? "",
                                 icon: options.icon ?? "", background: options.background ?? "" }
            const file = options.track ?? ""
            if (!forceEditor && name && file === "@current-recording" && actions.waypointDialog.recordingAvailable) {
                if (!actions.recorder.addWaypoint(pending.location, name, options.category ?? "", options.description ?? "", appearance))
                    actions.notificationRequested(actions.recorder.error)
            } else if (!forceEditor && name && file && actions.tracks.rowForFile(file) >= 0) {
                if (!actions.tracks.addWaypoint(file, pending.location, name, options.category ?? "", options.description ?? "", appearance))
                    actions.notificationRequested(actions.tracks.error)
            } else if (!forceEditor && name) {
                actions.waypointDialog.showForPredefined(pending.location, name, options.description ?? "", appearance)
            } else {
                actions.waypointDialog.showFor(pending.location, name, options.description ?? "", file, appearance)
            }
        }
    }

    function create(action) {
        if (action === "add.favorite") {
            const options = actions.profiles?.savedQuickActionOptions(action) ?? {}
            if (!options.name) {
                actions.addressDialog.lookup(action, options, actions.mapView.center)
                return
            }
            if (options.name && options.dialog === false) {
                if (!actions.favorites.addFavorite(options.name, options.category ?? "", actions.mapView.center, "", "",
                                                options.color ? { color: options.color } : {}))
                    actions.notificationRequested(actions.favorites.error)
                return
            }
            actions.favoriteDialog.showFor(actions.mapView.center, options.name ?? "", options.category ?? "", options.color ?? "")
            return
        }
        if (action === "gpx.add") {
            if ((actions.tracks?.count ?? 0) === 0 && !actions.waypointDialog.recordingAvailable) {
                actions.notificationRequested(qsTranslate("Main", "No track or current recording is available."))
                return
            }
            const options = actions.profiles?.savedQuickActionOptions(action) ?? {}
            if (options.predefined && !options.name && !options.address) {
                actions.addressDialog.lookup(action, options, actions.mapView.center)
                return
            }
            const file = options.track ?? ""
            if (options.predefined && file === "@current-recording"
                    && actions.waypointDialog.recordingAvailable && (options.name || options.address)) {
                const appearance = { color: options.color ?? "", icon: options.icon ?? "",
                                     background: options.background ?? "",
                                     address: options.name ? (options.address ?? "") : "" }
                if (!actions.recorder.addWaypoint(actions.mapView.center, options.name || options.address,
                                               options.category ?? "", options.description ?? "", appearance))
                    actions.notificationRequested(actions.recorder.error)
                return
            }
            if (options.predefined && file && actions.tracks.rowForFile(file) >= 0
                    && (options.name || options.address)) {
                const appearance = { color: options.color ?? "", icon: options.icon ?? "",
                                     background: options.background ?? "",
                                     address: options.name ? (options.address ?? "") : "" }
                if (!actions.tracks.addWaypoint(file, actions.mapView.center, options.name || options.address,
                                             options.category ?? "", options.description ?? "", appearance))
                    actions.notificationRequested(actions.tracks.error)
                return
            }
            const waypoint = options.predefined
                ? { category: options.category ?? "", color: options.color ?? "",
                    icon: options.icon ?? "", background: options.background ?? "",
                    address: options.name ? (options.address ?? "") : "" }
                : {}
            if (options.predefined && (options.name || options.address))
                actions.waypointDialog.showForPredefined(actions.mapView.center, options.name || options.address,
                                                 options.description ?? "", waypoint)
            else
                actions.waypointDialog.showFor(actions.mapView.center, "", "", file, waypoint)
            return
        }
    }
}
