pragma Translator: "TrackAnalysisPage"

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC.Dialog {
    id: sheet
    objectName: "trackChartAxisSheet"
    parent: QQC.Overlay.overlay
    width: parent.width
    height: Math.min(implicitHeight, parent.height - Kirigami.Units.gridUnit)
    y: parent.height - height
    margins: 0
    padding: 0
    modal: true
    focus: true

    required property Item page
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
                enabled: sheet.page.chartAxes.length > 1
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
                model: tabs.currentIndex === 0 ? sheet.page.chartMetrics : []
                QQC.CheckDelegate {
                    id: metricRow
                    required property var modelData
                    objectName: "trackChartMetric-" + modelData.key
                    activeFocusOnTab: true
                    Layout.fillWidth: true
                    implicitHeight: Kirigami.Units.gridUnit * 3
                    leftPadding: Kirigami.Units.largeSpacing * 2
                    rightPadding: leftPadding
                    spacing: Kirigami.Units.gridUnit
                    text: modelData.label
                    icon.name: modelData.icon
                    icon.color: checked ? Kirigami.Theme.highlightColor : Kirigami.Theme.textColor
                    checked: sheet.draftMetrics.includes(modelData.key)
                    enabled: checked || sheet.draftMetrics.length === 0
                             || (sheet.draftMetrics.length === 1 && modelData.key !== "speed"
                                 && sheet.draftMetrics[0] !== "speed")
                    Rectangle {
                        parent: metricRow.indicator
                        anchors.fill: parent
                        radius: 3
                        color: "transparent"
                        border.color: metricRow.palette.buttonText
                        visible: metricRow.enabled && !metricRow.checked
                        Accessible.ignored: true
                    }
                    onToggled: sheet.toggleMetric(modelData.key)
                }
            }

            Repeater {
                model: tabs.currentIndex === 1 ? sheet.page.chartAxes : []
                QQC.RadioDelegate {
                    id: axisRow
                    required property var modelData
                    objectName: "trackChartAxis-" + modelData.key
                    activeFocusOnTab: true
                    Layout.fillWidth: true
                    implicitHeight: Kirigami.Units.gridUnit * 3
                    leftPadding: Kirigami.Units.largeSpacing * 2
                    rightPadding: leftPadding
                    spacing: Kirigami.Units.gridUnit
                    text: modelData.label
                    icon.name: modelData.icon
                    icon.color: checked ? Kirigami.Theme.highlightColor : Kirigami.Theme.textColor
                    checked: sheet.draftAxis === modelData.key
                    Rectangle {
                        parent: axisRow.indicator
                        anchors.fill: parent
                        radius: width / 2
                        color: "transparent"
                        border.color: axisRow.palette.buttonText
                        visible: axisRow.enabled && !axisRow.checked
                        Accessible.ignored: true
                    }
                    onClicked: sheet.draftAxis = modelData.key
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
            enabled: sheet.draftMetrics.length > 0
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
