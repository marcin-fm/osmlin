pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin

Kirigami.ScrollablePage {
    id: page
    objectName: "configureScreenPage"

    required property ApplicationProfiles profiles
    required property MapView mapView
    signal closeRequested
    signal widgetsRequested
    signal panelRequested(string panel)
    signal quickActionsRequested

    readonly property var activeProfile: profiles.profiles.find(profile => profile.id === profiles.active)
    readonly property var currentWidgets: {
        const revision = profiles.widgets
        return profiles.widgetsForLayout(mapView.width > mapView.height ? "landscape" : "portrait")
    }
    title: qsTr("Configure screen")
    actions: Kirigami.Action {
        text: qsTr("Back")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }

    DistanceByTapDialog {
        id: distanceByTap
        mapView: page.mapView
        dialogWidth: Math.min(page.width - 2 * Kirigami.Units.largeSpacing,
                              Kirigami.Units.gridUnit * 22)
    }

    ColumnLayout {
        width: page.availableWidth

        QQC.Label {
            objectName: "configureScreenProfile"
            Layout.fillWidth: true
            text: qsTr("Profile: %1").arg(page.activeProfile?.label ?? "")
            wrapMode: Text.Wrap
        }
        Kirigami.Heading {
            level: 2
            text: qsTr("Widgets")
        }
        QQC.ItemDelegate {
            objectName: "configureScreenWidgets"
            Layout.fillWidth: true
            text: qsTr("Configure widgets")
            onClicked: page.widgetsRequested()
        }
        Repeater {
            model: [
                {id: "left", title: qsTr("Left panel")},
                {id: "right", title: qsTr("Right panel")},
                {id: "top", title: qsTr("Top panel")},
                {id: "bottom", title: qsTr("Bottom panel")}
            ]
            delegate: QQC.ItemDelegate {
                required property var modelData
                objectName: "configureScreenPanel-" + modelData.id
                Layout.fillWidth: true
                text: qsTr("%1: %2").arg(modelData.title).arg(page.currentWidgets.filter(
                    widget => widget.placement === modelData.id && widget.enabled).length)
                onClicked: page.panelRequested(modelData.id)
            }
        }
        Kirigami.Heading {
            level: 2
            text: qsTr("Buttons")
        }
        QQC.ItemDelegate {
            objectName: "configureScreenQuickActions"
            Layout.fillWidth: true
            text: qsTr("Quick actions")
            onClicked: page.quickActionsRequested()
        }
        Kirigami.Heading {
            level: 2
            text: qsTr("Other")
        }
        QQC.ItemDelegate {
            objectName: "configureScreenDistanceByTap"
            Layout.fillWidth: true
            text: qsTr("Distance by tap")
            onClicked: distanceByTap.open()
        }
    }
}
