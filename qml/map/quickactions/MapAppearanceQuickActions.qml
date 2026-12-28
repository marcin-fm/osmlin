import QtQuick
import Osmlin

QtObject {
    id: actions

    required property var mapView
    required property var profiles
    required property var onlineRasterSources
    required property var orientationModes
    required property bool nauticalEnabled
    required property var catalog
    property string pendingAction: ""
    signal chooserRequested()
    signal notificationRequested(string message)

    // The chooser is composed by the window, but its pending action and
    // selection lifecycle belong to this workflow.
    function dispatch(id, chosenOption) {
        if ((id === "mapoverlay.change" || id === "mapunderlay.change") && !mapView.rasterLayersEnabled) {
            notificationRequested(qsTranslate("Main", "Enable raster map layers first."))
            return true
        }
        if (chosenOption === undefined && profiles?.mapQuickActionShowsDialog(id)) {
            const choices = profiles.mapQuickActionChoices(id)
            if (!choices.length || (id === "mapstyle.change" && !availableChoices(id, choices).length))
                notificationRequested(qsTranslate("Main", "Add an available item to this action."))
            else {
                pendingAction = id
                chooserRequested()
            }
            return true
        }
        const error = run(catalog.canonicalize(id), id, chosenOption)
        if (error === undefined)
            return false
        if (error !== null)
            notificationRequested(error)
        return true
    }

    function choose(action, option) {
        dispatch(action, option)
    }

    function options(id) {
        if (id === "orientation")
            return actions.orientationModes.map(option => ({ id: String(option.mode), name: option.name, available: true }))
        if (id === "mapstyle.change") {
            return mapView.mapStyles.map(option => ({
                id: option.id, name: option.name, available: option.id !== "nautical" || actions.nauticalEnabled
            }))
        }
        if (id !== "mapsource.change" && id !== "mapoverlay.change" && id !== "mapunderlay.change")
            return []

        let choices
        if (id === "mapsource.change") {
            choices = [
                { id: String(MapView.OfflineVector), name: qsTranslate("Main", "Offline vector maps"), available: true },
                { id: String(MapView.OsmAndHd), name: qsTranslate("Main", "OsmAnd HD (online)"), available: true },
                { id: String(MapView.LocalRaster), name: qsTranslate("Main", "Local raster"), available: mapView.localBaseTitle.length > 0 },
                { id: String(MapView.OnlineRaster), name: qsTranslate("Main", "Online raster"), available: mapView.onlineBaseTitle.length > 0 }
            ]
        } else {
            const role = id === "mapoverlay.change" ? MapView.OverlayRaster : MapView.UnderlayRaster
            const local = mapView.localRasterSource(role).toString()
            choices = [{ id: "none", name: qsTranslate("Main", "None"), available: true }]
            if (local.length)
                choices.push({ id: "local:" + local, name: id === "mapoverlay.change" ? mapView.localOverlayTitle : mapView.localUnderlayTitle, available: true })
            for (const saved of profiles?.mapQuickActionChoices(id) ?? [])
                if (saved.startsWith("local:") && !choices.some(option => option.id === saved))
                    choices.push({ id: saved, name: saved.substring(6), available: true })
        }
        for (const source of onlineRasterSources?.installedSources() ?? [])
            choices.push({ id: "online:" + source.id, name: source.name, available: true })
        for (const saved of profiles?.mapQuickActionChoices(id) ?? [])
            if (!choices.some(option => option.id === saved))
                choices.push({ id: saved, name: saved, available: false })
        return choices
    }

    function availableChoices(id, selected) {
        const catalog = options(id)
        return (selected ?? profiles?.mapQuickActionChoices(id) ?? [])
                .map(value => catalog.find(option => option.id === value))
                .filter(option => option && option.available)
    }

    function nextOption(id, current) {
        const choices = availableChoices(id).map(option => option.id)
        if (!choices.length)
            return ""
        if (choices.length === 1 && choices[0] === String(current)) {
            if (id === "mapsource.change")
                return String(MapView.OfflineVector)
            if (id === "mapoverlay.change" || id === "mapunderlay.change")
                return "none"
        }
        return choices[(choices.indexOf(String(current)) + 1) % choices.length]
    }

    function run(action, id, chosenOption) {
        switch (action) {
        case "orientation": {
            const choices = profiles?.mapQuickActionChoices(id) ?? []
            if (!choices.length) mapView.cycleOrientation()
            else {
                const next = nextOption(id, mapView.orientation)
                if (next !== "") mapView.orientation = Number(next)
            }
            return null
        }
        case "mapoverlay.showhide":
        case "mapunderlay.showhide":
            return toggleLayer(action === "mapoverlay.showhide")
        case "mapstyle.change":
            return applyStyle(chosenOption)
        case "mapsource.change":
            return applySource(chosenOption)
        case "mapoverlay.change":
        case "mapunderlay.change":
            return applyLayer(id, chosenOption)
        }
    }

    function toggleLayer(overlay) {
        const configured = mapView.rasterLayersEnabled
                && (overlay ? mapView.localOverlayTitle.length || mapView.onlineOverlayTitle.length
                            : mapView.localUnderlayTitle.length || mapView.onlineUnderlayTitle.length)
        if (!configured)
            return overlay ? qsTranslate("Main", "Configure a map overlay first.")
                           : qsTranslate("Main", "Configure a map underlay first.")
        if (overlay) mapView.rasterOverlay = !mapView.rasterOverlay
        else mapView.rasterUnderlay = !mapView.rasterUnderlay
        return null
    }

    function applyStyle(chosenOption) {
        const id = "mapstyle.change"
        const next = chosenOption ?? nextOption(id, mapView.mapStyle)
        if (!options(id).some(option => option.id === next && option.available))
            return qsTranslate("Main", "Add an available map style to this action.")
        if (!mapView.setMapAppearance(next, mapView.mapMagnifier, mapView.mapTextScale))
            return mapView.mapStyleError
        return null
    }

    function applySource(chosenOption) {
        const id = "mapsource.change"
        const choices = profiles?.mapQuickActionChoices(id) ?? []
        const onlineId = "online:" + mapView.onlineRasterSource(MapView.BaseRaster)
        const current = mapView.mapSource === MapView.OnlineRaster && choices.includes(onlineId)
                ? onlineId : String(mapView.mapSource)
        const next = chosenOption ?? nextOption(id, current)
        if (next.startsWith("online:")) {
            if (mapView.setOnlineRasterSource(MapView.BaseRaster, onlineRasterSources, next.substring(7)))
                mapView.mapSource = MapView.OnlineRaster
            else
                return qsTranslate("Main", "Map source is unavailable.")
        } else if (next !== "") {
            mapView.mapSource = Number(next)
        } else {
            return qsTranslate("Main", "Add an available map source to this action.")
        }
        return null
    }

    function applyLayer(id, chosenOption) {
        const overlay = id === "mapoverlay.change"
        const role = overlay ? MapView.OverlayRaster : MapView.UnderlayRaster
        const enabled = overlay ? mapView.rasterOverlay : mapView.rasterUnderlay
        const local = mapView.localRasterSource(role).toString()
        const current = !enabled ? "none" : local.length ? "local:" + local : "online:" + mapView.onlineRasterSource(role)
        const next = chosenOption ?? nextOption(id, current)
        if (!next)
            return qsTranslate("Main", "Add an available map layer to this action.")
        let success = true
        if (next.startsWith("local:"))
            success = mapView.setLocalRasterSource(role, next.substring(6))
        else if (next.startsWith("online:"))
            success = mapView.setOnlineRasterSource(role, onlineRasterSources, next.substring(7))
        if (!success)
            return qsTranslate("Main", "Map layer is unavailable.")
        if (overlay) mapView.rasterOverlay = next !== "none"
        else mapView.rasterUnderlay = next !== "none"
        return null
    }
}
