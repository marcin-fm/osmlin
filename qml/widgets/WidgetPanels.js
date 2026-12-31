function panels() {
    return [
        {id: "left", title: qsTranslate("WidgetsPage", "Left panel")},
        {id: "right", title: qsTranslate("WidgetsPage", "Right panel")},
        {id: "top", title: qsTranslate("WidgetsPage", "Top panel")},
        {id: "bottom", title: qsTranslate("WidgetsPage", "Bottom panel")}
    ]
}

// Android WidgetType groups; other catalog items remain directly selectable.
function catalogGroups() {
    return [
        {key: "bearing", title: qsTr("Bearing"),
         ids: ["trueBearing", "magnetic_bearing", "relative_bearing"]},
        {key: "recording", title: qsTranslate("WidgetsPage", "Trip recording"),
         ids: ["trip_recording_max_speed", "trip_recording_avg_speed", "trip_recording_moving_time",
               "trip_recording_uphill", "trip_recording_downhill", "trip_recording_slope"]},
        {key: "development", title: qsTr("Developer widgets"),
         ids: ["fps", "memory", "dev_camera_tilt", "dev_camera_distance", "dev_zoom_level", "dev_target_distance"]}
    ]
}

function categories() {
    return [
        {key: "maneuvers", title: qsTranslate("WidgetsPage", "Maneuvers")},
        {key: "trip", title: qsTranslate("WidgetsPage", "Trip information")},
        {key: "location", title: qsTranslate("WidgetsPage", "Location")},
        {key: "coordinates", title: qsTranslate("WidgetsPage", "Coordinates")},
        {key: "markers", title: qsTranslate("WidgetsPage", "Map markers")},
        {key: "solar", title: qsTranslate("WidgetsPage", "Sunrise and sunset")},
        {key: "device", title: qsTranslate("WidgetsPage", "Device information")},
        {key: "recording", title: qsTranslate("WidgetsPage", "Trip recording")},
        {key: "obd", title: qsTranslate("WidgetsPage", "Vehicle metrics")},
        {key: "sensors", title: qsTranslate("WidgetsPage", "External sensors")},
        {key: "development", title: qsTranslate("WidgetsPage", "Development")}
    ]
}

function available(panel, recording, vehicle, sensors, development) {
    if (panel === "recording") return recording
    if (panel === "obd") return vehicle
    if (panel === "sensors") return sensors
    if (panel === "development") return development
    return true
}
