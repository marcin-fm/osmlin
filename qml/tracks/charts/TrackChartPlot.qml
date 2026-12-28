pragma ComponentBehavior: Bound

import QtQuick
import org.kde.kirigami as Kirigami
import Osmlin

Canvas {
    id: plot
    objectName: "trackChartPlot"

    required property var sections
    required property var slopeSections
    required property string axis
    required property real axisStart
    required property real extent
    required property var valueRange
    required property var slopeRange
    required property bool pace
    required property bool combined
    required property string metric
    required property var selected
    required property bool selectedSlope

    signal sampleSelected(var sample, bool slope)

    readonly property real inset: Kirigami.Units.smallSpacing
    readonly property color ink: Kirigami.Theme.textColor
    readonly property color highlight: Kirigami.Theme.highlightColor

    function plotX(value: real): real {
        return extent > 0 ? inset + (value - axisStart) / extent * (width - 2 * inset) : width / 2
    }

    function plotY(value: real): real {
        const range = valueRange.high - valueRange.low
        const plotted = pace ? (value >= 1 / 9 ? 1 / value : 0) : value
        return range > 0
            ? height - inset - (plotted - valueRange.low) / range * (height - 2 * inset)
            : height / 2
    }

    function slopeY(value: real): real {
        const range = slopeRange.high - slopeRange.low
        return range > 0
            ? height - inset - (value - slopeRange.low) / range * (height - 2 * inset)
            : height / 2
    }

    function lowerBound(section: var, value: real): int {
        let left = 0
        let right = section.length
        while (left < right) {
            const mid = Math.floor((left + right) / 2)
            if (plotX(section[mid][axis]) < value)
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
        if (combined) {
            const covered = sections.some(section => section.length
                && position.x >= plotX(section[0][axis])
                && position.x <= plotX(section[section.length - 1][axis]))
            useSlope = !covered && slopeSections.some(section => section.length
                && position.x >= plotX(section[0][axis])
                && position.x <= plotX(section[section.length - 1][axis]))
        }
        for (const section of useSlope ? slopeSections : sections) {
            // Find adjacent x positions and distinguish coincident samples by height.
            const right = lowerBound(section, position.x)
            const start = right > 0 ? lowerBound(section, plotX(section[right - 1][axis])) : 0
            for (let index = start; index < section.length; ++index) {
                const sample = section[index]
                const dx = Math.abs(plotX(sample[axis]) - position.x)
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
        sampleSelected(closest, useSlope && closest !== null)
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
        for (const section of sections) {
            ctx.beginPath()
            for (let index = 0; index < section.length; ++index) {
                const sample = section[index]
                const px = plotX(sample[axis])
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
                if (metric === "elevation") {
                    const baseline = height - inset
                    ctx.lineTo(plotX(section[section.length - 1][axis]), baseline)
                    ctx.lineTo(plotX(section[0][axis]), baseline)
                    ctx.closePath()
                    ctx.globalAlpha = 0.5
                    ctx.fill()
                    ctx.globalAlpha = 1
                }
            }
        }
        if (combined) {
            ctx.strokeStyle = ink
            for (const section of slopeSections) {
                ctx.beginPath()
                for (let index = 0; index < section.length; ++index) {
                    const sample = section[index]
                    const px = plotX(sample[axis])
                    const py = slopeY(sample.value)
                    if (index === 0)
                        ctx.moveTo(px, py)
                    else
                        ctx.lineTo(px, py)
                }
                ctx.stroke()
            }
        }
        if (selected) {
            const px = plotX(selected[axis])
            ctx.strokeStyle = ink
            ctx.beginPath()
            ctx.moveTo(px, inset)
            ctx.lineTo(px, height - inset)
            ctx.stroke()
            ctx.beginPath()
            ctx.arc(px, selectedSlope && combined ? slopeY(selected.value) : plotY(selected.value),
                    4, 0, 2 * Math.PI)
            ctx.fill()
        }
    }

    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    onAxisStartChanged: requestPaint()
    onExtentChanged: requestPaint()
    onInkChanged: requestPaint()
    onHighlightChanged: requestPaint()
    onAxisChanged: requestPaint()
    onPaceChanged: requestPaint()
    onMetricChanged: requestPaint()
    onSectionsChanged: requestPaint()
    onSelectedChanged: requestPaint()
    onSelectedSlopeChanged: requestPaint()
    onValueRangeChanged: requestPaint()
    onSlopeRangeChanged: requestPaint()
    onCombinedChanged: requestPaint()
    onSlopeSectionsChanged: requestPaint()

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
