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
    function sectionsForTimestampAxis(source) {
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
    readonly property var sections: sectionsForTimestampAxis(analysis[metric] ?? [])
    readonly property int sectionCount: sections.length
    readonly property var slopeSections: sectionsForTimestampAxis(analysis.slope ?? [])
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
        Layout.minimumHeight: Kirigami.Units.gridUnit * 3
        leftPadding: Kirigami.Units.largeSpacing
        rightPadding: leftPadding
        contentItem: RowLayout {
            Kirigami.Icon {
                source: selector.icon.name
                Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                Layout.preferredHeight: Layout.preferredWidth
            }
            QQC.Label {
                objectName: selector.objectName + "Label"
                Layout.fillWidth: true
                text: selector.text
                wrapMode: Text.Wrap
            }
            Kirigami.Icon {
                visible: selector.enabled
                source: "go-down"
                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                Layout.preferredHeight: Layout.preferredWidth
            }
        }
    }

    TrackChartOptionsSheet {
        id: chartOptionsSheet
        page: page
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        GridLayout {
            id: selectors
            visible: page.compactLayout
            Layout.fillWidth: true
            columns: width >= Math.ceil(metricSelector.implicitWidth) + divider.implicitWidth
                              + Math.ceil(axisSelector.implicitWidth) ? 3 : 1
            columnSpacing: 0
            rowSpacing: 0

            AxisSelector {
                id: metricSelector
                objectName: "chooseTrackChartMetrics"
                readonly property var option: page.chartMetrics.find(metric => metric.key === page.metric)
                text: page.combined ? qsTr("Altitude/Slope") : option?.label ?? qsTr("Y axis")
                icon.name: option?.icon ?? "office-chart-line"
                enabled: page.chartMetrics.length > 0
                onClicked: chartOptionsSheet.openFor(0)
            }
            Kirigami.Separator {
                id: divider
                Layout.fillHeight: selectors.columns === 3
                Layout.fillWidth: selectors.columns === 1
            }
            AxisSelector {
                id: axisSelector
                objectName: "chooseTrackChartAxis"
                readonly property var option: page.chartAxes.find(axis => axis.key === page.axis)
                text: option?.label ?? qsTr("Distance")
                icon.name: option?.icon ?? "add-placemark"
                enabled: page.chartAxes.length > 1
                onClicked: chartOptionsSheet.openFor(1)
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

        TrackChartPlot {
            id: plot
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 9
            sections: page.sections
            slopeSections: page.slopeSections
            axis: page.axis
            axisStart: page.axisStart
            extent: page.extent
            valueRange: page.valueRange
            slopeRange: page.slopeRange
            pace: page.metric === "speed" && (page.speedUnit === UnitFormatter.MinutesPerKilometer
                || page.speedUnit === UnitFormatter.MinutesPerMile)
            combined: page.combined
            metric: page.metric
            selected: page.selected
            selectedSlope: page.selectedSlope
            onSampleSelected: (sample, slope) => {
                page.selectedSlope = slope
                page.selected = sample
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
                objectName: "trackChartAxisStart"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.minimumWidth: 0
                wrapMode: Text.Wrap
                text: page.formatAxis(page.axisStart)
            }
            QQC.Label {
                objectName: "trackChartAxisEnd"
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.minimumWidth: 0
                horizontalAlignment: Text.AlignRight
                wrapMode: Text.Wrap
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
