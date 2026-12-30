pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "astronomyPage"
    title: qsTr("Sky map")

    required property point location
    required property Astronomy astronomy
    property date observationTime: new Date()
    property var sky: []
    property var visibleConstellationLines: []
    property bool showConstellations: false
    property var visibleEclipses: []
    property string selectedName: ""
    property bool selectedFromCatalog: false
    readonly property var objectDetails: selectedName === "" ? undefined : sky.find(
        body => body.name === selectedName && !!body.catalogObject === selectedFromCatalog)
    signal closeRequested
    function updateSky() {
        sky = astronomy.sky(location, observationTime)
        updateConstellationLines()
    }

    function updateConstellationLines() {
        visibleConstellationLines = showConstellations ? astronomy.constellationLines(location, observationTime) : []
    }

    Component.onCompleted: updateSky()
    onLocationChanged: updateSky()
    onObservationTimeChanged: updateSky()
    onShowConstellationsChanged: updateConstellationLines()

    Connections {
        target: page.astronomy
        function onCatalogChanged() {
            page.selectedName = ""
            page.updateSky()
        }
    }

    actions: [
        Kirigami.Action {
            text: qsTr("Back to map")
            icon.name: "go-previous"
            onTriggered: page.closeRequested()
        },
        Kirigami.Action {
            objectName: "openStarCatalog"
            text: qsTr("Open star catalog")
            icon.name: "document-open"
            onTriggered: catalogPicker.open()
        }
    ]

    FileDialog {
        id: catalogPicker
        objectName: "starCatalogPicker"
        title: qsTr("Open OsmAnd star catalog")
        nameFilters: [qsTr("Star catalogs (*.stardb *.db)")]
        onAccepted: {
            if (!page.astronomy.loadCatalog(selectedFile))
                catalogError.open()
        }
    }

    Kirigami.PromptDialog {
        id: catalogError
        title: qsTr("Could not open star catalog")
        subtitle: qsTr("Choose an OsmAnd SQLite star catalog containing named objects.")
        standardButtons: Kirigami.Dialog.Ok
    }

    ColumnLayout {
        width: page.availableWidth
        spacing: Kirigami.Units.smallSpacing

        QQC.Label {
            Layout.fillWidth: true
            text: qsTr("Sky above the map center · %1°, %2°")
                .arg(page.location.y.toFixed(3)).arg(page.location.x.toFixed(3))
            wrapMode: Text.Wrap
        }

        QQC.Button {
            objectName: "astronomyEditTime"
            text: Qt.formatDateTime(page.observationTime, Qt.DefaultLocaleShortDate)
            Accessible.name: qsTr("Choose observation date and time")
            onClicked: timeEditor.visible = !timeEditor.visible
        }

        RowLayout {
            id: timeEditor
            objectName: "astronomyTimeEditor"
            visible: false
            Layout.fillWidth: true
            spacing: 0
            Repeater {
                model: [
                    { field: "year", label: qsTr("Year"), format: "yyyy" },
                    { field: "month", label: qsTr("Month"), format: "MM" },
                    { field: "day", label: qsTr("Day"), format: "dd" },
                    { field: "hour", label: qsTr("Hour"), format: "hh" },
                    { field: "minute", label: qsTr("Minute"), format: "mm" }
                ]
                delegate: ColumnLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 0
                    QQC.ToolButton {
                        objectName: "astronomyTimeUp-" + modelData.field
                        Layout.fillWidth: true
                        text: "▲"
                        Accessible.name: qsTr("Increase %1").arg(modelData.label)
                        onClicked: page.observationTime = page.astronomy.adjustObservationTime(
                                       page.observationTime, modelData.field, 1)
                    }
                    QQC.Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: Qt.formatDateTime(page.observationTime, modelData.format)
                        Accessible.name: modelData.label + " " + text
                    }
                    QQC.ToolButton {
                        objectName: "astronomyTimeDown-" + modelData.field
                        Layout.fillWidth: true
                        text: "▼"
                        Accessible.name: qsTr("Decrease %1").arg(modelData.label)
                        onClicked: page.observationTime = page.astronomy.adjustObservationTime(
                                       page.observationTime, modelData.field, -1)
                    }
                }
            }
        }

        QQC.Label {
            objectName: "starCatalogName"
            Layout.fillWidth: true
            visible: page.astronomy.catalogName !== ""
            text: qsTr("Star catalog: %1").arg(page.astronomy.catalogName)
            wrapMode: Text.Wrap
        }

        RowLayout {
            QQC.Button {
                text: qsTr("−1 hour")
                onClicked: page.observationTime = page.astronomy.adjustObservationTime(page.observationTime, "hour", -1)
            }
            QQC.Button {
                text: qsTr("Now")
                onClicked: page.observationTime = new Date()
            }
            QQC.Button {
                objectName: "astronomyNextHour"
                text: qsTr("+1 hour")
                onClicked: page.observationTime = page.astronomy.adjustObservationTime(page.observationTime, "hour", 1)
            }
        }

        QQC.Button {
            objectName: "astronomyEclipses"
            text: qsTr("Upcoming eclipses")
            onClicked: {
                page.visibleEclipses = page.astronomy.eclipses(page.location, page.observationTime)
                eclipseDialog.open()
            }
        }

        QQC.Button {
            objectName: "astronomyFindObject"
            text: qsTr("Find a sky object")
            onClicked: objectSearch.open()
        }

        QQC.CheckBox {
            objectName: "astronomyShowConstellations"
            visible: page.astronomy.hasConstellations
            text: qsTr("Constellation lines")
            checked: page.showConstellations
            onToggled: page.showConstellations = checked
        }

        QQC.Label {
            objectName: "astronomySelectedObject"
            visible: !!page.objectDetails
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: page.objectDetails
                  ? page.describeObject(page.objectDetails)
                    + (page.objectDetails.altitude < 0 ? qsTr(" · Below horizon") : "")
                  : ""
        }

        Item {
            id: chart
            objectName: "astronomyChart"
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Math.min(page.availableWidth, Kirigami.Units.gridUnit * 16)
            Layout.preferredHeight: width
            readonly property real horizonRadius: width / 2 - Kirigami.Units.gridUnit

            function project(azimuth, altitude) {
                const angle = azimuth * Math.PI / 180
                const distance = (90 - altitude) / 90 * horizonRadius
                return Qt.point(width / 2 + Math.sin(angle) * distance,
                                height / 2 - Math.cos(angle) * distance)
            }

            function selected(body) {
                return body.name === page.selectedName && !!body.catalogObject === page.selectedFromCatalog
            }

            function arrangeLabels() {
                // Reserve all named markers before placing any text, including the selected star.
                const occupied = []
                const gap = Kirigami.Units.smallSpacing
                for (let i = 0; i < labels.count; ++i) {
                    const p = labels.itemAt(i).projected
                    occupied.push(Qt.rect(p.x - gap, p.y - gap, 2 * gap, 2 * gap))
                }
                for (let i = 0; i < labels.count; ++i) {
                    const label = labels.itemAt(i)
                    const p = label.projected
                    const w = label.width
                    const h = label.height
                    label.visible = false
                    // Keep the text inside the horizon and next to its marker. If
                    // crowded out, the name and coordinates remain in the list.
                    for (const [dx, dy] of [[1, 0], [-1, 0], [0, -1], [0, 1],
                                            [1, -1], [-1, -1], [1, 1], [-1, 1]]) {
                        const cx = p.x + dx * (w / 2 + gap * 1.5)
                        const cy = p.y + dy * (h / 2 + gap * 1.5)
                        const farX = Math.abs(cx - width / 2) + w / 2
                        const farY = Math.abs(cy - height / 2) + h / 2
                        if (Math.hypot(farX, farY) > horizonRadius - gap)
                            continue
                        const x = cx - w / 2
                        const y = cy - h / 2
                        if (occupied.some(r => x < r.x + r.width && x + w > r.x
                                           && y < r.y + r.height && y + h > r.y))
                            continue
                        label.x = x
                        label.y = y
                        label.visible = true
                        occupied.push(Qt.rect(x - gap, y - gap, w + 2 * gap, h + 2 * gap))
                        break
                    }
                }
            }

            onHorizonRadiusChanged: Qt.callLater(chart.arrangeLabels)
            onHeightChanged: Qt.callLater(chart.arrangeLabels)

            Rectangle {
                anchors.centerIn: parent
                width: parent.width - Kirigami.Units.gridUnit * 2
                height: width
                radius: width / 2
                color: Kirigami.Theme.alternateBackgroundColor
                border.color: Kirigami.Theme.textColor
            }

            QQC.Label { anchors.top: parent.top; anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("N") }
            QQC.Label { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: qsTr("E") }
            QQC.Label { anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("S") }
            QQC.Label { anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter; text: qsTr("W") }

            Canvas {
                id: constellationChart
                anchors.fill: parent
                property var lines: page.visibleConstellationLines
                onLinesChanged: requestPaint()
                onWidthChanged: requestPaint()
                onHeightChanged: requestPaint()
                onPaint: {
                    const context = getContext("2d")
                    context.clearRect(0, 0, width, height)
                    context.strokeStyle = Kirigami.Theme.highlightColor
                    context.beginPath()
                    for (const line of lines) {
                        const start = chart.project(line.start.x, line.start.y)
                        const end = chart.project(line.end.x, line.end.y)
                        context.moveTo(start.x, start.y)
                        context.lineTo(end.x, end.y)
                    }
                    context.stroke()
                }
            }

            Repeater {
                model: page.sky
                delegate: Rectangle {
                    required property var modelData
                    objectName: "astronomyMarker-" + modelData.name
                    readonly property point projected: chart.project(modelData.azimuth, modelData.altitude)
                    x: projected.x - width / 2
                    y: projected.y - height / 2
                    width: chart.selected(modelData) ? 5 : modelData.catalogObject ? 2 : 3
                    height: width
                    radius: width / 2
                    color: Kirigami.Theme.textColor
                    visible: modelData.altitude >= 0
                }
            }

            Repeater {
                id: labels
                model: page.sky.filter(body => body.altitude >= 0 && (!body.catalogObject || chart.selected(body)))
                               .sort((a, b) => Number(chart.selected(b)) - Number(chart.selected(a)))
                onItemAdded: Qt.callLater(chart.arrangeLabels)
                delegate: QQC.Label {
                    required property var modelData
                    objectName: "astronomyLabel-" + modelData.name
                    readonly property point projected: chart.project(modelData.azimuth, modelData.altitude)
                    visible: false
                    text: modelData.name
                    textFormat: Text.PlainText
                    font.bold: chart.selected(modelData)
                    background: Rectangle { color: Kirigami.Theme.alternateBackgroundColor }
                    onWidthChanged: Qt.callLater(chart.arrangeLabels)
                    onHeightChanged: Qt.callLater(chart.arrangeLabels)
                    Accessible.ignored: true
                }
            }
        }

        Repeater {
            model: page.sky
            delegate: QQC.Label {
                required property var modelData
                visible: !modelData.catalogObject
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: page.describeObject(modelData)
            }
        }
    }

    function describeObject(object) {
        return qsTr("%1 · Azimuth %2° · Altitude %3°").arg(object.name)
            .arg(object.azimuth.toFixed(1)).arg(object.altitude.toFixed(1))
    }

    QQC.Dialog {
        id: objectSearch
        objectName: "astronomyObjectSearch"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.gridUnit * 2, Kirigami.Units.gridUnit * 24)
        height: Math.min(parent.height - Kirigami.Units.gridUnit * 2, Kirigami.Units.gridUnit * 22)
        modal: true
        title: qsTr("Find a sky object")
        standardButtons: QQC.Dialog.Close
        onOpened: {
            objectQuery.clear()
            objectQuery.forceActiveFocus()
        }

        contentItem: ColumnLayout {
            QQC.TextField {
                id: objectQuery
                objectName: "astronomyObjectQuery"
                Layout.fillWidth: true
                placeholderText: qsTr("Object name")
                Accessible.name: placeholderText
                onTextChanged: {
                    objectResults.currentIndex = 0
                    objectResults.positionViewAtBeginning()
                }
                Keys.onDownPressed: event => {
                    if (objectResults.count > 0) {
                        objectResults.currentIndex = 0
                        objectResults.forceActiveFocus()
                        event.accepted = true
                    }
                }
            }

            QQC.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 0

                ListView {
                    id: objectResults
                    objectName: "astronomyObjectResults"
                    clip: true
                    activeFocusOnTab: count > 0
                    Keys.onUpPressed: event => {
                        if (currentIndex <= 0) {
                            objectQuery.forceActiveFocus()
                            event.accepted = true
                        } else {
                            event.accepted = false
                        }
                    }
                    Keys.onReturnPressed: selectCurrent()
                    Keys.onEnterPressed: selectCurrent()
                    function selectCurrent() {
                        if (currentIndex >= 0 && currentIndex < count) {
                            const body = model[currentIndex]
                            page.selectedFromCatalog = !!body.catalogObject
                            page.selectedName = body.name
                            objectSearch.close()
                        }
                    }
                    model: {
                        const query = objectQuery.text.trim().toLocaleLowerCase()
                        return page.sky.filter(body => body.name.toLocaleLowerCase().includes(query))
                    }

                    delegate: QQC.ItemDelegate {
                        required property var modelData
                        objectName: "astronomyObject-" + modelData.name
                        width: objectResults.width
                        text: modelData.name
                        highlighted: objectResults.activeFocus && ListView.isCurrentItem
                        onClicked: {
                            page.selectedFromCatalog = !!modelData.catalogObject
                            page.selectedName = modelData.name
                            objectSearch.close()
                        }
                    }
                }
            }

            QQC.Label {
                Layout.fillWidth: true
                visible: !objectResults.count
                text: qsTr("No matching sky objects")
                wrapMode: Text.Wrap
            }
        }
    }

    QQC.Dialog {
        id: eclipseDialog
        objectName: "astronomyEclipseDialog"
        parent: QQC.Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.gridUnit * 2, Kirigami.Units.gridUnit * 26)
        height: Math.min(implicitHeight, parent.height - Kirigami.Units.gridUnit * 2)
        modal: true
        title: qsTr("Upcoming eclipses")
        standardButtons: QQC.Dialog.Close

        contentItem: QQC.ScrollView {
            objectName: "astronomyEclipseScroll"
            implicitHeight: eclipseContent.implicitHeight
            clip: true

            ColumnLayout {
                id: eclipseContent
                width: parent.width

                Repeater {
                    model: page.visibleEclipses
                    delegate: QQC.Label {
                        required property int index
                        required property var modelData
                        objectName: "astronomyEclipse-" + index
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: qsTr("%1 — %2\nStarts: %3\nPeak: %4\nEnds: %5\nAltitude at peak: %6°")
                            .arg(modelData.name).arg(modelData.kind)
                            .arg(Qt.formatDateTime(modelData.start, Qt.DefaultLocaleShortDate))
                            .arg(Qt.formatDateTime(modelData.peak, Qt.DefaultLocaleShortDate))
                            .arg(Qt.formatDateTime(modelData.end, Qt.DefaultLocaleShortDate))
                            .arg(modelData.altitude.toFixed(1))
                    }
                }
            }
        }
    }
}
