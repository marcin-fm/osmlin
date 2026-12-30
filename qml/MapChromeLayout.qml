pragma ComponentBehavior: Bound

import QtQuick

QtObject {
    objectName: "mapChromeLayout"

    required property bool compact
    required property int layerDepth
    required property bool measuring
    required property bool placeVisible
    required property bool placeDetailsExpanded
    required property bool routeActive
    required property bool resumePending
    required property real pageWidth
    required property real panelMaxWidth
    required property real pageHeight
    required property real placePanelY
    required property real routePanelY
    required property real measurementPanelY
    required property real zoomPanelHeight
    required property real edgeSpacing

    readonly property bool routeVisible: !measuring && !placeVisible && (routeActive || resumePending)
    readonly property bool routeSidePanel: compact && routeVisible && pageWidth > pageHeight
    readonly property real panelWidth: routeSidePanel ? Math.min(pageWidth * 0.48, panelMaxWidth)
        : compact ? pageWidth : Math.min(pageWidth, panelMaxWidth)
    readonly property bool compactActionsVisible: compact && layerDepth === 1
        && !placeVisible && !routeVisible && !measuring
    readonly property bool topActionsVisible: compact && layerDepth === 1
        && !placeDetailsExpanded && !routeSidePanel
    readonly property bool compassAvailable: layerDepth === 1 && !placeDetailsExpanded
    readonly property real unobstructedBottom: placeVisible ? placePanelY
        : routeVisible && !routeSidePanel ? routePanelY : compact && measuring ? measurementPanelY : pageHeight
    readonly property real zoomPanelY: Math.max(edgeSpacing,
        unobstructedBottom - zoomPanelHeight - edgeSpacing)

    function fitsAbovePlace(bottom: real): bool {
        return !compact || (!placeVisible && !measuring && !routeVisible)
            || routeSidePanel || bottom <= unobstructedBottom
    }
}
