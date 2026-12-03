pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

ColumnLayout {
    id: panel

    required property ApplicationProfiles profiles
    required property point mapCenter
    readonly property var widgets: profiles?.widgets.filter(widget =>
        widget.enabled && widget.panel === "solar") ?? []

    SolarWidgets {
        id: solar
        active: panel.visible && panel.widgets.length > 0
        center: panel.mapCenter
    }

    Repeater {
        model: panel.widgets
        delegate: QQC.Button {
            id: button
            required property var modelData
            readonly property var event: solar.events[modelData.solarEvent || modelData.id]
            readonly property string valueText: (modelData.timeLeft ? event?.remaining : event?.clock) ?? "—"
            objectName: "mapWidget-" + modelData.id
            Layout.alignment: Qt.AlignRight
            text: qsTr("%1 · %2").arg(event?.label ?? modelData.label).arg(valueText)
            Accessible.name: text
            onClicked: panel.profiles.setSolarWidgetTimeLeft(modelData.id, !modelData.timeLeft)
        }
    }
}
