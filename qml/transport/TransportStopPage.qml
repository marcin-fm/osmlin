pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "transportStopPage"

    required property MapView mapView
    required property point location
    required property string stopId
    required property string stopName
    property var lines: []
    property int selectedLine: -1
    property int selectedStop: -1
    property bool movedBetweenStops: false
    property bool loading: true

    signal closeRequested

    readonly property var line: selectedLine >= 0 ? lines[selectedLine] : null
    function showSelectedLineOnMap(location) {
        mapView.showTransitLine(selectedLine)
        if (location)
            mapView.showPlace(location)
        closeRequested()
    }
    function selectLine(index) {
        selectedLine = index
        selectedStop = -1
        movedBetweenStops = false
        const stops = line.stops
        for (let i = 0; i < stops.length; ++i) {
            if (Math.abs(stops[i].location.x - location.x) < 0.00001
                    && Math.abs(stops[i].location.y - location.y) < 0.00001) {
                selectedStop = i
                break
            }
        }
        if (selectedStop < 0) {
            for (let i = 0; i < stops.length; ++i) {
                if (stops[i].name === line.stopName) {
                    selectedStop = i
                    break
                }
            }
        }
    }

    function moveStop(delta) {
        const next = selectedStop + delta
        if (!line || selectedStop < 0 || next < 0 || next >= line.stops.length)
            return
        selectedStop = next
        movedBetweenStops = true
        mapView.showTransitLine(selectedLine)
        mapView.showPlace(line.stops[selectedStop].location)
    }
    title: line ? (line.reference || line.name) : (stopName || qsTr("Transport stop"))
    actions: [
        Kirigami.Action {
            text: page.line ? qsTr("All lines") : qsTr("Back to map")
            icon.name: "go-previous"
            onTriggered: {
                if (page.line) {
                    page.selectedLine = -1
                    page.selectedStop = -1
                } else
                    page.closeRequested()
            }
        },
        Kirigami.Action {
            objectName: "showTransportLine"
            text: qsTr("Show on map")
            icon.name: "map-globe"
            visible: page.line !== null
            onTriggered: {
                page.showSelectedLineOnMap(page.movedBetweenStops && page.selectedStop >= 0
                                           ? page.line.stops[page.selectedStop].location : null)
            }
        }
    ]

    Component.onCompleted: mapView.lookupTransitStop(location, stopId)
    Connections {
        target: page.mapView
        function onTransitStopLoaded(name, lines) {
            if (name.length)
                page.stopName = name
            page.lines = lines
            page.loading = false
        }
    }

    ListView {
        objectName: "transportStopLines"
        model: page.line ? page.line.stops : page.lines
        header: Column {
            width: ListView.view.width
            QQC.Label {
                width: parent.width
                padding: Kirigami.Units.largeSpacing
                wrapMode: Text.Wrap
                visible: text.length > 0
                text: {
                    if (page.line)
                        return page.line.name
                    if (page.loading)
                        return qsTr("Loading lines…")
                    return page.lines.length ? "" : qsTr("No lines found for this stop.")
                }
            }
            QQC.Label {
                objectName: "transportLineGeometryWarning"
                width: parent.width
                padding: Kirigami.Units.smallSpacing
                wrapMode: Text.Wrap
                visible: page.line !== null && page.line.estimated === true
                text: qsTr("Route geometry unavailable; map line is approximate")
            }
            Row {
                visible: page.line !== null
                QQC.Button {
                    objectName: "previousTransportStop"
                    text: qsTr("Previous")
                    enabled: page.selectedStop > 0
                    onClicked: page.moveStop(-1)
                }
                QQC.Button {
                    objectName: "nextTransportStop"
                    text: qsTr("Next")
                    enabled: page.line !== null && page.selectedStop >= 0
                             && page.selectedStop + 1 < page.line.stops.length
                    onClicked: page.moveStop(1)
                }
            }
        }

        delegate: QQC.ItemDelegate {
            id: row
            required property var modelData
            required property int index
            objectName: page.line ? "transportLineStop-" + index : "transportLine-" + modelData.reference
            width: ListView.view.width
            text: page.line ? modelData.name
                            : [modelData.reference, modelData.name].filter(value => value).join(" · ")
            onClicked: {
                if (page.line)
                    page.stopRequested(modelData.location)
                else
                    page.selectLine(index)
            }

            contentItem: Column {
                spacing: Kirigami.Units.smallSpacing
                QQC.Label {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: page.line && row.index === page.selectedStop ? "● " + row.text : row.text
                }
                QQC.Label {
                    width: parent.width
                    wrapMode: Text.Wrap
                    opacity: 0.7
                    visible: !page.line && row.modelData.nearby === true
                    text: visible ? qsTr("Nearby · %1").arg(row.modelData.stopName) : ""
                }
            }
        }
    }
}
