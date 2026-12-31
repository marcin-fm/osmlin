pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC
import QtQuick.Layouts
import Osmlin

ColumnLayout {
    id: tabs
    required property ApplicationProfiles profiles
    required property real gutter
    readonly property var activeProfile: profiles?.profiles.find(profile => profile.id === profiles.active)
    signal profileRequested(string id)

    QQC.Label {
        objectName: "configureMapProfileScope"
        Layout.fillWidth: true
        Layout.leftMargin: tabs.gutter
        Layout.rightMargin: tabs.gutter
        text: qsTr("Active profile: %1").arg(tabs.activeProfile?.label ?? "")
        wrapMode: Text.Wrap
    }
    QQC.ScrollView {
        id: tabScroll
        Layout.fillWidth: true
        Layout.preferredHeight: profileTabs.implicitHeight
        contentWidth: profileTabs.implicitWidth
        contentHeight: profileTabs.implicitHeight
        QQC.ScrollBar.vertical.policy: QQC.ScrollBar.AlwaysOff
        Row {
            id: profileTabs
            Repeater {
                model: tabs.profiles ? tabs.profiles.profiles.filter(profile => profile.available) : []
                QQC.Button {
                    required property var modelData
                    objectName: "configureMapProfile-" + modelData.id
                    text: modelData.label
                    highlighted: tabs.profiles?.active === modelData.id
                    Accessible.checkable: true
                    Accessible.checked: highlighted
                    Accessible.description: highlighted ? qsTr("Active profile") : ""
                    onClicked: {
                        tabs.profileRequested(modelData.id)
                        const flick = tabScroll.contentItem
                        flick.contentX = Math.max(0, Math.min(profileTabs.width - flick.width,
                            Math.max(x + width - flick.width, Math.min(flick.contentX, x))))
                    }
                }
            }
        }
    }
}
