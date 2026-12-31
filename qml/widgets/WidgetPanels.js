function panels() {
    return [
        {id: "left", title: qsTranslate("WidgetsPage", "Left panel")},
        {id: "right", title: qsTranslate("WidgetsPage", "Right panel")},
        {id: "top", title: qsTranslate("WidgetsPage", "Top panel")},
        {id: "bottom", title: qsTranslate("WidgetsPage", "Bottom panel")}
    ]
}

function available(panel, recording, vehicle, sensors, development) {
    if (panel === "recording") return recording
    if (panel === "obd") return vehicle
    if (panel === "sensors") return sensors
    if (panel === "development") return development
    return true
}
