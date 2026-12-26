import QtQuick

QtObject {
    id: actions

    required property var mapView
    required property var profiles
    required property var favorites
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
            actions.waypointDialog.finishQuickAddress(pending, name, forceEditor)
        }
    }

    property Connections waypointRequests: Connections {
        target: actions.waypointDialog
        function onAddressRequested(options) {
            actions.addressDialog.lookup("gpx.add", options, actions.mapView.center)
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
            actions.waypointDialog.createQuickWaypoint(actions.profiles, actions.mapView)
            return
        }
    }
}
