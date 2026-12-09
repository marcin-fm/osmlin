pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import QtQml
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "trackAnalysisPage"

    required property var analysis
    property ApplicationProfiles profiles
    required property bool mapAvailable
    property bool routeMode: false
    signal closeRequested
    signal showPointOnMap(point location, string detail)

    property string metric: analysis.elevation?.length ? "elevation" : "speed"
    property bool combined: false
    property string axis: "distance"
    readonly property bool compactLayout: width < Kirigami.Units.gridUnit * 36
    readonly property var chartMetrics: [
        { key: "elevation", label: qsTr("Altitude"), icon: "office-chart-area" },
        { key: "slope", label: qsTr("Slope"), icon: "office-chart-line" },
        { key: "speed", label: qsTr("Speed"), icon: "speedometer" }
    ].filter(option => (analysis[option.key]?.length ?? 0) > 0)
    readonly property var chartAxes: [
        { key: "distance", label: qsTr("Distance"), icon: "add-placemark", available: true },
        { key: "elapsed", label: qsTr("Time"), icon: "chronometer", available: (analysis.elapsed ?? 0) > 0 },
        { key: "timestamp", label: qsTr("Time of day"), icon: "clock", available: (analysis.startTimestamp ?? 0) > 0 }
    ].filter(option => option.available)
    property var selected: null
    property bool selectedSlope: false
    onAnalysisChanged: {
        selected = null
        selectedSlope = false
    }
    readonly property var sections: {
        const source = analysis[metric] ?? []
        if (axis !== "timestamp")
            return source
        const result = []
        for (const section of source) {
            let part = []
            for (const sample of section) {
                // Do not invent times or connect across a clock correction.
                // Each retained run is monotonic for the selection search.
                if (!sample.timestamp || (part.length && sample.timestamp < part[part.length - 1].timestamp)) {
                    if (part.length)
                        result.push(part)
                    part = []
                }
                if (sample.timestamp)
                    part.push(sample)
            }
            if (part.length)
                result.push(part)
        }
        return result
    }
    readonly property int sectionCount: sections.length
    readonly property var slopeSections: {
        const source = analysis.slope ?? []
        if (axis !== "timestamp")
            return source
        const result = []
        for (const section of source) {
            let part = []
            for (const sample of section) {
                if (!sample.timestamp || (part.length && sample.timestamp < part[part.length - 1].timestamp)) {
                    if (part.length)
                        result.push(part)
                    part = []
                }
                if (sample.timestamp)
                    part.push(sample)
            }
            if (part.length)
                result.push(part)
        }
        return result
    }
    readonly property var slopeRange: {
        let low = Infinity
        let high = -Infinity
        for (const section of slopeSections)
            for (const sample of section) {
                low = Math.min(low, sample.value)
                high = Math.max(high, sample.value)
            }
        return isFinite(low) ? { low, high } : { low: 0, high: 0 }
    }
    readonly property real axisStart: axis === "timestamp" ? (analysis.startTimestamp ?? 0) : 0
    readonly property real extent: combined && axis !== "distance"
                                   ? Math.max(axis === "timestamp"
                                              ? Math.max(0, (analysis.endTimestamp ?? 0) - axisStart)
                                              : (analysis.elapsed ?? 0),
                                              (analysis.slopeTimeSpan ?? 0) * (axis === "timestamp" ? 1000 : 1))
                                   : metric === "slope" && axis !== "distance"
                                   ? (analysis.slopeTimeSpan ?? 0) * (axis === "timestamp" ? 1000 : 1)
                                   : axis === "timestamp"
                                     ? Math.max(0, (analysis.endTimestamp ?? 0) - axisStart)
                                     : (analysis[axis] ?? 0)
    readonly property int speedUnit: profiles?.speedUnit ?? UnitFormatter.KilometersPerHour
    readonly property var valueRange: {
        let low = Infinity
        let high = -Infinity
        for (const section of sections) {
            for (const sample of section) {
                const value = plotValue(sample.value)
                low = Math.min(low, value)
                high = Math.max(high, value)
            }
        }
        return isFinite(low) ? { low, high } : { low: 0, high: 0 }
    }

    title: routeMode ? qsTr("Route elevation") : qsTr("Track analysis")
    actions: Kirigami.Action {
        text: page.routeMode ? qsTr("Back to directions") : qsTr("Back to track")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }

    function plotValue(value: real): real {
        const pace = metric === "speed" && (speedUnit === UnitFormatter.MinutesPerKilometer
            || speedUnit === UnitFormatter.MinutesPerMile)
        return pace ? (value >= 1 / 9 ? 1 / value : 0) : value
    }

    function formatPlotValue(value: real): string {
        if (metric === "slope")
            return qsTr("%1%").arg(value.toLocaleString(Qt.locale(), "f", 1))
        if (metric === "speed" && (speedUnit === UnitFormatter.MinutesPerKilometer
            || speedUnit === UnitFormatter.MinutesPerMile))
            return UnitFormatter.speed(value > 0 ? 1 / value : 0, speedUnit, false)
        return metric === "elevation"
            ? UnitFormatter.altitude(value, profiles?.altitudeUnit ?? UnitFormatter.Meters)
            : UnitFormatter.speed(value, speedUnit, false)
    }

    function formatAxis(value: real): string {
        if (axis === "distance")
            return UnitFormatter.distance(value, profiles?.distanceUnit ?? UnitFormatter.KilometersMeters)
        if (axis === "timestamp")
            return new Date(value).toLocaleTimeString(Qt.locale(), Locale.LongFormat)
        const total = Math.round(value)
        return qsTr("%1:%2:%3")
            .arg(Math.floor(total / 3600))
            .arg(String(Math.floor(total % 3600 / 60)).padStart(2, "0"))
            .arg(String(total % 60).padStart(2, "0"))
    }

    function slopeAt(value: real): var {
        for (const section of slopeSections) {
            if (!section.length || value < section[0][axis] || value > section[section.length - 1][axis])
                continue
            for (let i = 0; i < section.length; ++i) {
                const right = section[i]
                if (right[axis] === value)
                    return right.value
                if (right[axis] > value && i > 0) {
                    const left = section[i - 1]
                    const span = right[axis] - left[axis]
                    return span > 0 ? left.value + (right.value - left.value) * (value - left[axis]) / span : right.value
                }
            }
        }
        return null
    }

    function selectMetric(next: string, showSlope: bool) {
        const previous = selected
        combined = showSlope
        metric = next
        if (previous && previous[axis] !== undefined)
            plot.selectValue(previous[axis])
        else
            selected = null
    }

    function selectAxis(next: string) {
        const previous = selected
        axis = next
        if (previous && previous[axis] !== undefined)
            plot.selectValue(previous[axis])
        else
            selected = null
    }

    component AxisSelector: QQC.ItemDelegate {
        id: selector
        Layout.fillWidth: true
        Layout.preferredWidth: 0
        implicitHeight: Kirigami.Units.gridUnit * 3
        leftPadding: Kirigami.Units.largeSpacing
        rightPadding: leftPadding
        contentItem: RowLayout {
            Kirigami.Icon {
                source: selector.icon.name
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Layout.preferredWidth
            }
            QQC.Label {
                Layout.fillWidth: true
                text: selector.text
                elide: Text.ElideRight
            }
            Kirigami.Icon {
                visible: selector.enabled
                source: "go-down"
                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                Layout.preferredHeight: Layout.preferredWidth
            }
        }
    }

    QQC.Dialog {
        id: axisSheet
        objectName: "trackChartAxisSheet"
        parent: QQC.Overlay.overlay
        width: parent.width
        height: Math.min(implicitHeight, parent.height - Kirigami.Units.gridUnit)
        y: parent.height - height
        margins: 0
        padding: 0
        modal: true
        focus: true

        property string draftAxis
        property var draftMetrics: []

        function openFor(tab: int) {
            draftAxis = page.axis
            draftMetrics = page.combined ? ["elevation", "slope"] : [page.metric]
            tabs.currentIndex = tab
            open()
        }

        function toggleMetric(key: string) {
            draftMetrics = draftMetrics.includes(key)
                ? draftMetrics.filter(metric => metric !== key)
                : draftMetrics.concat(key)
        }

        header: ColumnLayout {
            spacing: 0
            Kirigami.Heading {
                Layout.fillWidth: true
                level: 2
                padding: Kirigami.Units.largeSpacing * 2
                text: qsTr("Graph axis")
            }
            QQC.TabBar {
                id: tabs
                Layout.fillWidth: true
                QQC.TabButton {
                    objectName: "trackChartYAxisTab"
                    text: qsTr("Y axis")
                }
                QQC.TabButton {
                    objectName: "trackChartXAxisTab"
                    text: qsTr("X axis")
                    enabled: page.chartAxes.length > 1
                }
            }
        }

        contentItem: Flickable {
            id: options
            implicitHeight: rows.implicitHeight
            contentWidth: width
            contentHeight: rows.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            interactive: contentHeight > height
            clip: true
            QQC.ScrollBar.vertical: QQC.ScrollBar {}

            Connections {
                target: tabs
                function onCurrentIndexChanged() { options.contentY = 0 }
            }

            ColumnLayout {
                id: rows
                width: options.width
                spacing: 0

                QQC.Label {
                    visible: tabs.currentIndex === 0
                    Layout.fillWidth: true
                    padding: Kirigami.Units.largeSpacing * 2
                    wrapMode: Text.Wrap
                    text: qsTr("Select one or two data types to show on the chart.")
                }

                Repeater {
                    model: tabs.currentIndex === 0 ? page.chartMetrics : []
                    QQC.CheckDelegate {
                        id: metricRow
                        required property var modelData
                        objectName: "trackChartMetric-" + modelData.key
                        Layout.fillWidth: true
                        implicitHeight: Kirigami.Units.gridUnit * 3
                        leftPadding: Kirigami.Units.largeSpacing * 2
                        rightPadding: leftPadding
                        spacing: Kirigami.Units.gridUnit
                        text: modelData.label
                        icon.name: modelData.icon
                        icon.color: checked ? Kirigami.Theme.highlightColor : Kirigami.Theme.textColor
                        checked: axisSheet.draftMetrics.includes(modelData.key)
                        enabled: checked || axisSheet.draftMetrics.length === 0
                                 || (axisSheet.draftMetrics.length === 1 && modelData.key !== "speed"
                                     && axisSheet.draftMetrics[0] !== "speed")
                        Rectangle {
                            parent: metricRow.indicator
                            anchors.fill: parent
                            radius: 3
                            color: "transparent"
                            border.color: metricRow.palette.buttonText
                            visible: metricRow.enabled && !metricRow.checked
                            Accessible.ignored: true
                        }
                        onToggled: axisSheet.toggleMetric(modelData.key)
                    }
                }

                Repeater {
                    model: tabs.currentIndex === 1 ? page.chartAxes : []
                    QQC.RadioDelegate {
                        id: axisRow
                        required property var modelData
                        objectName: "trackChartAxis-" + modelData.key
                        Layout.fillWidth: true
                        implicitHeight: Kirigami.Units.gridUnit * 3
                        leftPadding: Kirigami.Units.largeSpacing * 2
                        rightPadding: leftPadding
                        spacing: Kirigami.Units.gridUnit
                        text: modelData.label
                        icon.name: modelData.icon
                        icon.color: checked ? Kirigami.Theme.highlightColor : Kirigami.Theme.textColor
                        checked: axisSheet.draftAxis === modelData.key
                        Rectangle {
                            parent: axisRow.indicator
                            anchors.fill: parent
                            radius: width / 2
                            color: "transparent"
                            border.color: axisRow.palette.buttonText
                            visible: axisRow.enabled && !axisRow.checked
                            Accessible.ignored: true
                        }
                        onClicked: axisSheet.draftAxis = modelData.key
                    }
                }
            }
        }

        footer: QQC.DialogButtonBox {
            padding: Kirigami.Units.largeSpacing * 2
            QQC.Button {
                objectName: "cancelTrackChartAxes"
                text: qsTr("Cancel")
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.RejectRole
            }
            QQC.Button {
                objectName: "applyTrackChartAxes"
                text: qsTr("Apply")
                enabled: axisSheet.draftMetrics.length > 0
                QQC.DialogButtonBox.buttonRole: QQC.DialogButtonBox.AcceptRole
            }
        }

        onOpened: options.contentY = 0
        onAccepted: {
            const combined = draftMetrics.length === 2
            const metric = combined ? "elevation" : draftMetrics[0]
            if (page.metric !== metric || page.combined !== combined)
                page.selectMetric(metric, combined)
            if (page.axis !== draftAxis)
                page.selectAxis(draftAxis)
        }
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        RowLayout {
            visible: page.compactLayout
            Layout.fillWidth: true
            spacing: 0

            AxisSelector {
                objectName: "chooseTrackChartMetrics"
                readonly property var option: page.chartMetrics.find(metric => metric.key === page.metric)
                text: page.combined ? qsTr("Altitude/Slope") : option?.label ?? qsTr("Y axis")
                icon.name: option?.icon ?? "office-chart-line"
                enabled: page.chartMetrics.length > 0
                onClicked: axisSheet.openFor(0)
            }
            Kirigami.Separator { Layout.fillHeight: true }
            AxisSelector {
                objectName: "chooseTrackChartAxis"
                readonly property var option: page.chartAxes.find(axis => axis.key === page.axis)
                text: option?.label ?? qsTr("Distance")
                icon.name: option?.icon ?? "add-placemark"
                enabled: page.chartAxes.length > 1
                onClicked: axisSheet.openFor(1)
            }
        }

        RowLayout {
            visible: !page.compactLayout
            Layout.fillWidth: true
            QQC.ButtonGroup { id: metrics }
            QQC.Button {
                objectName: "trackChartElevation"
                Layout.fillWidth: true
                visible: (page.analysis.elevation?.length ?? 0) > 0
                text: qsTr("Elevation")
                checkable: true
                checked: page.metric === "elevation"
                QQC.ButtonGroup.group: metrics
                onClicked: page.selectMetric("elevation", false)
            }
            QQC.Button {
                objectName: "trackChartSlope"
                Layout.fillWidth: true
                visible: (page.analysis.slope?.length ?? 0) > 0
                text: qsTr("Slope")
                checkable: true
                checked: page.metric === "slope"
                QQC.ButtonGroup.group: metrics
                onClicked: page.selectMetric("slope", false)
            }
            QQC.Button {
                objectName: "trackChartSpeed"
                Layout.fillWidth: true
                visible: (page.analysis.speed?.length ?? 0) > 0
                text: qsTr("Speed")
                checkable: true
                checked: page.metric === "speed"
                QQC.ButtonGroup.group: metrics
                onClicked: page.selectMetric("speed", false)
            }
        }

        QQC.Button {
            objectName: "trackChartCombined"
            Layout.fillWidth: true
            visible: !page.compactLayout && (page.analysis.elevation?.length ?? 0) > 0
                     && (page.analysis.slope?.length ?? 0) > 0
            text: qsTr("Elevation and slope")
            checkable: true
            checked: page.combined
            onClicked: page.selectMetric("elevation", true)
        }

        RowLayout {
            Layout.fillWidth: true
            visible: !page.compactLayout && page.chartAxes.length > 1
            QQC.ButtonGroup { id: axes }
            QQC.Button {
                objectName: "trackChartDistance"
                Layout.fillWidth: true
                text: qsTr("Distance")
                checkable: true
                checked: page.axis === "distance"
                QQC.ButtonGroup.group: axes
                onClicked: page.selectAxis("distance")
            }
            QQC.Button {
                objectName: "trackChartTime"
                Layout.fillWidth: true
                visible: (page.analysis.elapsed ?? 0) > 0
                text: qsTr("Time")
                checkable: true
                checked: page.axis === "elapsed"
                QQC.ButtonGroup.group: axes
                onClicked: page.selectAxis("elapsed")
            }
            QQC.Button {
                objectName: "trackChartTimeOfDay"
                Layout.fillWidth: true
                visible: (page.analysis.startTimestamp ?? 0) > 0
                text: qsTr("Time of day")
                checkable: true
                checked: page.axis === "timestamp"
                QQC.ButtonGroup.group: axes
                onClicked: page.selectAxis("timestamp")
            }
        }

        QQC.Label {
            text: page.formatPlotValue(page.valueRange.high)
        }

        Canvas {
            id: plot
            objectName: "trackChartPlot"
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 9

            readonly property real inset: Kirigami.Units.smallSpacing
            readonly property color ink: Kirigami.Theme.textColor
            readonly property color highlight: Kirigami.Theme.highlightColor

            function plotX(value: real): real {
                return page.extent > 0 ? inset + (value - page.axisStart) / page.extent * (width - 2 * inset) : width / 2
            }

            function plotY(value: real): real {
                const range = page.valueRange.high - page.valueRange.low
                return range > 0
                    ? height - inset - (page.plotValue(value) - page.valueRange.low) / range * (height - 2 * inset)
                    : height / 2
            }

            function slopeY(value: real): real {
                const range = page.slopeRange.high - page.slopeRange.low
                return range > 0
                    ? height - inset - (value - page.slopeRange.low) / range * (height - 2 * inset)
                    : height / 2
            }

            function lowerBound(section: var, value: real): int {
                let left = 0
                let right = section.length
                while (left < right) {
                    const mid = Math.floor((left + right) / 2)
                    if (plotX(section[mid][page.axis]) < value)
                        left = mid + 1
                    else
                        right = mid
                }
                return left
            }

            function select(position: point) {
                let closest = null
                let distanceX = Infinity
                let distanceY = Infinity
                let useSlope = false
                if (page.combined) {
                    const covered = page.sections.some(section => section.length
                        && position.x >= plotX(section[0][page.axis])
                        && position.x <= plotX(section[section.length - 1][page.axis]))
                    useSlope = !covered && page.slopeSections.some(section => section.length
                        && position.x >= plotX(section[0][page.axis])
                        && position.x <= plotX(section[section.length - 1][page.axis]))
                }
                for (const section of useSlope ? page.slopeSections : page.sections) {
                    // Find the adjacent x positions and distinguish coincident samples by height.
                    const right = lowerBound(section, position.x)
                    const start = right > 0 ? lowerBound(section, plotX(section[right - 1][page.axis])) : 0
                    for (let index = start; index < section.length; ++index) {
                        const sample = section[index]
                        const dx = Math.abs(plotX(sample[page.axis]) - position.x)
                        if (dx > distanceX && index >= right)
                            break
                        const dy = Math.abs((useSlope ? slopeY(sample.value) : plotY(sample.value)) - position.y)
                        if (dx < distanceX || (dx === distanceX && dy < distanceY)) {
                            closest = sample
                            distanceX = dx
                            distanceY = dy
                        }
                    }
                }
                page.selectedSlope = useSlope && closest !== null
                page.selected = closest
            }

            function selectValue(value: real) {
                select(Qt.point(plotX(value), height / 2))
            }

            onPaint: {
                const ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                ctx.strokeStyle = ink
                ctx.globalAlpha = 0.25
                ctx.strokeRect(inset, inset, width - 2 * inset, height - 2 * inset)
                ctx.globalAlpha = 1
                ctx.lineWidth = 2
                ctx.lineJoin = "round"
                ctx.strokeStyle = highlight
                ctx.fillStyle = highlight
                for (const section of page.sections) {
                    ctx.beginPath()
                    for (let index = 0; index < section.length; ++index) {
                        const sample = section[index]
                        const px = plotX(sample[page.axis])
                        const py = plotY(sample.value)
                        if (section.length === 1)
                            ctx.arc(px, py, 3, 0, 2 * Math.PI)
                        else if (index === 0)
                            ctx.moveTo(px, py)
                        else
                            ctx.lineTo(px, py)
                    }
                    if (section.length === 1) {
                        ctx.fill()
                    } else {
                        ctx.stroke()
                        if (page.metric === "elevation") {
                            const baseline = height - inset
                            ctx.lineTo(plotX(section[section.length - 1][page.axis]), baseline)
                            ctx.lineTo(plotX(section[0][page.axis]), baseline)
                            ctx.closePath()
                            ctx.globalAlpha = 0.5
                            ctx.fill()
                            ctx.globalAlpha = 1
                        }
                    }
                }
                if (page.combined) {
                    ctx.strokeStyle = ink
                    for (const section of page.slopeSections) {
                        ctx.beginPath()
                        for (let index = 0; index < section.length; ++index) {
                            const sample = section[index]
                            const px = plotX(sample[page.axis])
                            const py = slopeY(sample.value)
                            if (index === 0)
                                ctx.moveTo(px, py)
                            else
                                ctx.lineTo(px, py)
                        }
                        ctx.stroke()
                    }
                }
                if (page.selected) {
                    const px = plotX(page.selected[page.axis])
                    ctx.strokeStyle = ink
                    ctx.beginPath()
                    ctx.moveTo(px, inset)
                    ctx.lineTo(px, height - inset)
                    ctx.stroke()
                    ctx.beginPath()
                    ctx.arc(px, page.selectedSlope && page.combined ? slopeY(page.selected.value) : plotY(page.selected.value), 4, 0, 2 * Math.PI)
                    ctx.fill()
                }
            }

            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onInkChanged: requestPaint()
            onHighlightChanged: requestPaint()
            Connections {
                target: page
                function onAxisChanged() { plot.requestPaint() }
                function onSectionsChanged() { plot.requestPaint() }
                function onSelectedChanged() { plot.requestPaint() }
                function onValueRangeChanged() { plot.requestPaint() }
                function onCombinedChanged() { plot.requestPaint() }
                function onSlopeSectionsChanged() { plot.requestPaint() }
            }

            TapHandler {
                onTapped: point => plot.select(point.position)
            }
            DragHandler {
                target: null
                yAxis.enabled: false
                onCentroidChanged: {
                    if (active)
                        plot.select(centroid.position)
                }
            }
        }

        QQC.Label {
            text: page.formatPlotValue(page.valueRange.low)
        }

        QQC.Label {
            objectName: "trackChartSlopeRange"
            visible: page.combined
            text: qsTr("Slope: %1% to %2%")
                .arg(page.slopeRange.low.toLocaleString(Qt.locale(), "f", 1))
                .arg(page.slopeRange.high.toLocaleString(Qt.locale(), "f", 1))
        }

        RowLayout {
            Layout.fillWidth: true
            QQC.Label {
                Layout.fillWidth: true
                text: page.formatAxis(page.axisStart)
            }
            QQC.Label {
                text: page.formatAxis(page.axisStart + page.extent)
            }
        }

        QQC.Label {
            id: selection
            objectName: "trackChartSelection"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: page.selected && page.combined && page.selectedSlope
                ? qsTr("%1 · Elevation unavailable · Slope %2%")
                    .arg(page.formatAxis(page.selected[page.axis]))
                    .arg(page.selected.value.toLocaleString(Qt.locale(), "f", 1))
                : page.selected ? qsTr("%1 · %2")
                .arg(page.formatAxis(page.selected[page.axis]))
                .arg(page.formatPlotValue(page.plotValue(page.selected.value)))
                + (page.combined
                   ? (page.slopeAt(page.selected[page.axis]) === null
                      ? qsTr(" · Slope unavailable")
                      : qsTr(" · Slope %1%").arg(page.slopeAt(page.selected[page.axis]).toLocaleString(Qt.locale(), "f", 1)))
                   : "")
                : page.routeMode ? qsTr("Touch the chart to select a route point.")
                                 : qsTr("Touch the chart to select a track point.")
        }

        QQC.Button {
            objectName: "showTrackChartPoint"
            Layout.fillWidth: true
            enabled: page.mapAvailable && page.selected !== null
            text: qsTr("Show point on map")
            icon.name: "map-globe"
            onClicked: page.showPointOnMap(page.selected.location, selection.text)
        }
    }
}
