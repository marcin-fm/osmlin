pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import Osmlin
import "FocusVisibility.js" as FocusVisibility

Kirigami.ScrollablePage {
    id: page
    objectName: "pluginDetailsPage"

    required property BundledPlugins plugins
    required property var plugin
    signal closeRequested

    Shortcut {
        sequence: Qt.Key_Back
        enabled: page.visible
        onActivated: page.closeRequested()
    }

    title: plugin.name
    actions: Kirigami.Action {
        objectName: "closePluginDetails"
        text: qsTr("Back")
        icon.name: "go-previous"
        onTriggered: page.closeRequested()
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            Layout.fillWidth: true
            Layout.maximumWidth: 360
            Layout.preferredHeight: 164
            color: Qt.alpha(Kirigami.Theme.textColor, 0.10)

            Kirigami.Icon {
                anchors.centerIn: parent
                width: Kirigami.Units.iconSizes.huge
                height: width
                source: page.plugin.listIcon ? Qt.resolvedUrl(page.plugin.listIcon) : page.plugin.icon
                isMask: !!page.plugin.listIcon
                color: Kirigami.Theme.textColor
            }
        }

        QQC.Switch {
            id: pluginToggle
            objectName: "pluginDetailsToggle"
            Layout.alignment: Qt.AlignRight
            Layout.preferredWidth: 140
            Layout.minimumHeight: 40
            checked: page.plugins.activeIds.includes(page.plugin.id)
            text: checked ? qsTr("On") : qsTr("Off")
            Accessible.name: page.plugin.name
            onToggled: page.plugins.setEnabled(page.plugin.id, checked)
            onActiveFocusChanged: FocusVisibility.reveal(page.flickable, pluginToggle)
        }

        Kirigami.Heading {
            Layout.fillWidth: true
            Layout.topMargin: Kirigami.Units.largeSpacing
            level: 4
            text: qsTr("Description")
        }
        QQC.Label {
            objectName: "pluginDetailsDescription"
            Layout.fillWidth: true
            text: page.plugin.description
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
        }
    }
}
