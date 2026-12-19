import QtQuick
import QtQuick.Controls as QQC
import org.kde.kirigami as Kirigami
import Osmlin

Item {
    id: owner

    required property var navigationInfo
    required property var location
    required property bool accessibilityActive
    required property bool compactLayout
    required property Item overlay

    readonly property alias navigationInfoAction: navigationInfoAction
    signal announcementRequested(string message)

    function openAccessibleLocation() {
        accessibleLocationDialog.open()
    }

    Binding {
        target: owner.navigationInfo
        property: "pluginEnabled"
        value: owner.accessibilityActive
        when: owner.navigationInfo !== null
        restoreMode: Binding.RestoreNone
    }

    Connections {
        target: owner.navigationInfo
        function onAnnounce(message) {
            if (message && !navigationInfoDialog.visible)
                owner.announcementRequested(message)
        }
    }

    onAccessibilityActiveChanged: {
        if (!accessibilityActive) {
            accessibleLocationDialog.close()
            navigationInfoDialog.close()
        }
    }

    Kirigami.Action {
        id: navigationInfoAction
        objectName: "navigationInfoAction"
        text: qsTranslate("Main", "Navigation information")
        icon.name: "preferences-desktop-accessibility"
        visible: owner.accessibilityActive
        onTriggered: {
            owner.location?.startUpdates()
            navigationInfoDialog.open()
        }
    }

    NavigationInfoDialog {
        id: navigationInfoDialog
        parent: owner.overlay
        info: owner.navigationInfo
        compactLayout: owner.compactLayout
    }

    AccessibleLocationDialog {
        id: accessibleLocationDialog
        parent: owner.overlay
        onShowPositionRequested: owner.location?.recenter()
        onShowDetailsRequested: navigationInfoAction.trigger()
    }
}
